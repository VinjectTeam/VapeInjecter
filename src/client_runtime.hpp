#pragma once
#include "client_discovery.hpp"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace vape {
enum class LoadPhase { Idle, Loading, Succeeded, Failed };
struct RuntimeSnapshot {
  std::vector<ClientProcess> clients;
  DiscoveryStats discovery;
  LoadPhase phase = LoadPhase::Idle;
  std::uint32_t selectedPid = 0;
  int stage = 1;
  std::string message;
  std::filesystem::path logDirectory;
  std::uint64_t operation = 0;
  bool downloading = false;
  float downloadProgress = 0;
  std::uint64_t downloadedBytes = 0, downloadBytes = 0;
  std::filesystem::path bridgePath;
  std::string bridgeSha256;
};
class ClientRuntime {
public:
  explicit ClientRuntime(std::filesystem::path bridgeOverride = {});
  ~ClientRuntime();
  RuntimeSnapshot Snapshot() const;
  bool Load(std::uint32_t pid, std::string &error);
  void Refresh();

private:
  void Run();
  void LoadClient(const ClientProcess &client);
  void Fail(const std::string &message);
  std::filesystem::path bridge_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  RuntimeSnapshot snapshot_;
  std::optional<ClientProcess> request_;
  bool stopping_ = false, refresh_ = true;
  std::thread worker_;
};
// Snapshot scanner used by both the GUI and command-line verification.
std::string ClientsJson(const RuntimeSnapshot &snapshot);
} // namespace vape
