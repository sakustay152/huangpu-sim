#pragma once

#include <filesystem>
#include <string>

namespace audio {
void init(const std::filesystem::path& dir);
void shutdown();

void play(const std::string& name);
std::string trackForLocation(const std::string& location);
void switchTrack(const std::string& name);

const std::string& currentTrack();
bool muted();
int volume();
void setVolume(int level);
void setMuted(bool muted);
}
