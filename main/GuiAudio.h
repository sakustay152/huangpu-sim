// 功能导读  循环配乐按地点切换，短音效按文件名触发。查看同曲目早退和缺失时的备用曲目。
// 配套文件  main/GuiAudio.cpp
//
// E03  天  把声音资源与画面状态关联
// 窗口只告诉音频模块地点和操作。曲目、音量和设备状态由模块自己保存。
// 自测  从宿舍去图书馆，再返回宿舍。检查两次切歌和静音开关。
#pragma once

#include <filesystem>
#include <string>

namespace audio {
// 开始和退出游戏时各调用一次。
void init(const std::filesystem::path& dir);
void shutdown();

// 按钮触发短音效。切换地点只改循环配乐，同一首歌不会从头重播。
void play(const std::string& name);
std::string trackForLocation(const std::string& location);
void switchTrack(const std::string& name);

// 窗口可以查询状态，但修改时要通过函数，避免显示和实际声音不同。
const std::string& currentTrack();
bool muted();
int volume();
void setVolume(int level);
void setMuted(bool muted);
} // namespace audio
