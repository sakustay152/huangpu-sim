#include "GuiAudio.h"
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <vector>

#pragma comment(lib, "winmm.lib")

namespace audio {
namespace {
using Bytes = std::vector<BYTE>;
constexpr int kRate = 22050;
constexpr int kHeader = 44;

std::map<std::string, Bytes> music;
std::filesystem::path effects;
std::string track = "campus";
int level = 2;
bool silent = false;
HWAVEOUT device = nullptr;
WAVEHDR buffer{};

bool validHeader(const std::array<BYTE, kHeader>& h, size_t length) {
    auto word = [&](int i) { return h[i] | (h[i+1] << 8); };
    auto dword = [&](int i) { return unsigned(word(i)) | (unsigned(word(i+2)) << 16); };
    return !memcmp(h.data(), "RIFF", 4) && !memcmp(h.data()+8, "WAVEfmt ", 8) &&
           dword(16) == 16 && word(20) == 1 && word(22) == 1 && dword(24) == kRate &&
           word(32) == 2 && word(34) == 16 && !memcmp(h.data()+36, "data", 4) &&
           dword(40) == length-kHeader && length%2 == 0;
}

Bytes loadLoop(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() <= kHeader || file.tellg() > 16*1024*1024) return {};
    const auto length = static_cast<size_t>(file.tellg());
    file.seekg(0);
    std::array<BYTE, kHeader> header{};
    file.read(reinterpret_cast<char*>(header.data()), header.size());
    if (!file || !validHeader(header, length)) return {};
    Bytes pcm(length-kHeader);
    if (!file.read(reinterpret_cast<char*>(pcm.data()), pcm.size())) return {};
    return pcm;
}

DWORD volumeWord() {
    const DWORD table[] = {0x00000000, 0x40004000, 0x66666666, 0x99999999, 0xcccccccc};
    return table[level];
}

void stopLoop() {
    if (!device || !(buffer.dwFlags & WHDR_PREPARED)) return;
    waveOutReset(device);
    waveOutUnprepareHeader(device, &buffer, sizeof(buffer));
}

void playLoop() {
    if (!device) return;
    auto found = music.find(track);
    if (found == music.end()) found = music.find("campus");
    if (found == music.end()) return;
    stopLoop();
    auto& pcm = found->second;
    buffer = {};
    buffer.lpData = reinterpret_cast<LPSTR>(pcm.data());
    buffer.dwBufferLength = static_cast<DWORD>(pcm.size());
    buffer.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    buffer.dwLoops = 0xFFFFFFFF;
    if (waveOutPrepareHeader(device, &buffer, sizeof(buffer)) != MMSYSERR_NOERROR) return;
    if (silent) waveOutPause(device);
    waveOutWrite(device, &buffer, sizeof(buffer));
}
}

void init(const std::filesystem::path& dir) {
    if (!effects.empty()) return;
    effects = dir.parent_path() / "sfx";
    for (const std::string name : {"dorm", "canteen", "store", "library", "westgate", "club", "stock"}) {
        auto samples = loadLoop(dir / (name + ".wav"));
        if (!samples.empty()) music[name == "dorm" ? "campus" : name] = std::move(samples);
    }

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = kRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = kRate * 2;
    if (waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        waveOutSetVolume(device, volumeWord());
        playLoop();
    } else {
        device = nullptr;
    }
}

void shutdown() {
    if (device) {
        stopLoop();
        waveOutClose(device);
        device = nullptr;
    }
    PlaySoundW(nullptr, nullptr, 0);
    music.clear();
    effects.clear();
}

void play(const std::string& name) {
    if (silent || effects.empty()) return;
    const auto path = effects / (name + ".wav");
    PlaySoundW(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}

std::string trackForLocation(const std::string& location) {
    if (location == "canteen" || location == "store" || location == "library" ||
        location == "westgate" || location == "club") return location;
    return "campus";
}

void switchTrack(const std::string& name) {
    if (track == name) return;
    track = name;
    playLoop();
}

const std::string& currentTrack() { return track; }
bool muted() { return silent; }
int volume() { return level; }

void setVolume(int value) {
    level = std::clamp(value, 0, 4);
    if (device && !silent) waveOutSetVolume(device, volumeWord());
}

void setMuted(bool value) {
    silent = value;
    if (!device) return;
    if (silent) {
        waveOutPause(device);
    } else {
        waveOutSetVolume(device, volumeWord());
        waveOutRestart(device);
    }
}
}
