// 功能导读  循环配乐按地点切换，短音效按文件名触发。查看同曲目早退和缺失时的备用曲目。
// 跨文件追踪  F24。按编号在工程内搜索，或打开根目录的「从功能读源码.html」。
// 配套文件  main/GuiAudio.h
//
// E03  天  把声音资源与画面状态关联
// 窗口只告诉音频模块地点和操作。曲目、音量和设备状态由模块自己保存。
// 自测  从宿舍去图书馆，再返回宿舍。检查两次切歌和静音开关。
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
constexpr int kHeader = 44; // 项目配乐使用固定的 PCM WAV 文件头

// 配乐只保存采样数据，短音效由系统按文件名播放。
std::map<std::string, Bytes> music;
std::filesystem::path effects;
std::string track = "campus";
int level = 2;
bool silent = false;
HWAVEOUT device = nullptr;
WAVEHDR buffer{};

// 只接受项目约定的单声道、16 位、22050 Hz 的 WAV。文件不完整时也能继续玩。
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

// 启动和换歌都走这里，先交还旧缓冲，再交付新曲目。曲目数据在 music 中一直有效。
void playLoop() {
    if (!device) return;
    // 在已读入的配乐中找这首曲子。
    auto found = music.find(track);
    // 没找到先试宿舍配乐，仍然没有就跳过。
    // F24.07  没找到目标曲目就尝试校园主题。都找不到则不提交新音频缓冲区。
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
} // namespace

void init(const std::filesystem::path& dir) {
    if (!effects.empty()) return;
    // 短音效已经保存为 WAV。启动时只预读七首循环配乐。
    effects = dir.parent_path() / "sfx";
    for (const std::string name : {"dorm", "canteen", "store", "library", "westgate", "club", "stock"}) {
        auto samples = loadLoop(dir / (name + ".wav"));
        // 文件缺失时跳过该曲目。playLoop 会优先退回宿舍配乐。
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
    // 点击声只播一次，从独立音效目录找到文件。
    // F24.08  点击等短音效按名称单独寻找 WAV 文件。背景循环和一次性提示音使用不同入口。
    const auto path = effects / (name + ".wav");
    PlaySoundW(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}

// 先把图书馆这样的地点编号换成曲名。
// F24.05  将多个地点映射到相应曲目。对照函数的默认返回值可以找到其他地点共用的音乐。
std::string trackForLocation(const std::string& location) {
    if (location == "canteen" || location == "store" || location == "library" ||
        location == "westgate" || location == "club") return location;
    return "campus";
}

void switchTrack(const std::string& name) {
    // 同一首曲子正在播放，直接返回。
    // F24.06  记录上次播放的曲名，相同就提前返回，避免每次执行行动时音乐都从开头重新响起。
    if (track == name) return;
    // 曲目变了才记住新曲名。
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
} // namespace audio
