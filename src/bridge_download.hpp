#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace vape {
inline constexpr wchar_t BridgeDownloadUrl[] =
    L"https://example.com/download/VapeLauncherAgent.dll";
struct DownloadedBridge {
  std::filesystem::path path;
  std::string sha256;
  std::uint64_t bytes = 0;
};
using DownloadProgress =
    std::function<void(std::uint64_t received, std::uint64_t total)>;
std::filesystem::path BridgeCacheDirectory();
void CleanBridgeCache(const std::filesystem::path &directory);
DownloadedBridge DownloadBridge(const std::wstring &url,
                                const std::filesystem::path &directory,
                                const DownloadProgress &progress = {},
                                const std::function<bool()> &cancelled = {},
                                bool allowLoopbackHttpForTests = false);
} // namespace vape
