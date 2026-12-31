#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace dessamp
{
// Apple editor thread. An empty path and message mean that the player cancelled.
std::function<void()> OpenTone3000Picker(void* editorView, const std::filesystem::path& library, const std::string& toneID,
  std::function<void(std::filesystem::path, std::string)> completion);
}
