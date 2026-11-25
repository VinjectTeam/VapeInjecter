#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vape {

struct ClientProcess {
  std::uint32_t pid = 0;
  std::uint64_t creationTime = 0;
  std::string title;
  std::filesystem::path javaExecutable;
  bool architecture64 = false;
  bool architectureKnown = false;
  std::string version;
  bool loaded = false;
  bool jvmConfirmed = false;
  std::string runtimeLabel;
  std::string windowClass;
};

struct DiscoveryStats {
  std::uint32_t javaProcesses = 0;
  std::uint32_t candidateWindows = 0;
  std::uint32_t inaccessibleProcesses = 0;
  std::uint32_t unavailableModuleLists = 0;
};

// Snapshot only: no Attach operation, remote writes, or privilege changes.
// Call on a worker thread, ordinarily once per second.
std::vector<ClientProcess> DiscoverClients(DiscoveryStats *stats = nullptr);

// Recheck the complete identity immediately before asking the JVM to attach.
// A PID by itself is not sufficient because Windows can reuse it after exit.
bool ValidateClientIdentity(std::uint32_t pid, std::uint64_t creationTime,
                            const std::filesystem::path &javaExecutable,
                            std::string &error);

} // namespace vape
