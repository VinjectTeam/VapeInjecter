#include "bridge_download.hpp"
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>

int wmain(int argc, wchar_t **argv) {
  try {
    if (argc == 3 && std::wstring(argv[1]) == L"--clean") {
      vape::CleanBridgeCache(argv[2]);
      return 0;
    }
    if (argc < 3)
      return 2;
    bool loopback = false;
    std::uint64_t cancelAfter = UINT64_MAX, received = 0, total = 0;
    unsigned calls = 0;
    for (int index = 3; index < argc; ++index) {
      if (std::wstring(argv[index]) == L"--loopback")
        loopback = true;
      else if (std::wstring(argv[index]) == L"--cancel-after" &&
               index + 1 < argc)
        cancelAfter = std::stoull(argv[++index]);
    }
    const auto result = vape::DownloadBridge(
        argv[1], argv[2],
        [&](std::uint64_t current, std::uint64_t expected) {
          if (current < received || (expected && current > expected))
            throw std::runtime_error("Non-monotonic download progress.");
          received = current;
          total = expected;
          ++calls;
        },
        [&] { return received >= cancelAfter; }, loopback);
    std::cout << "{\"path\":" << std::quoted(result.path.u8string())
              << ",\"sha256\":" << std::quoted(result.sha256)
              << ",\"bytes\":" << result.bytes << ",\"total\":" << total
              << ",\"progress_calls\":" << calls << "}" << std::endl;
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << std::endl;
    return 3;
  }
}
