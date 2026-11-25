#include "client_runtime.hpp"
#include "bridge_download.hpp"
#include "../native/load_status.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwctype>
#include <iomanip>
#include <sstream>
#include <tlhelp32.h>

namespace vape {
namespace {
struct Handle {
  HANDLE value;
  explicit Handle(HANDLE h = nullptr) : value(h) {}
  ~Handle() {
    if (value && value != INVALID_HANDLE_VALUE)
      CloseHandle(value);
  }
  Handle(const Handle &) = delete;
};
std::string WinError(const char *operation) {
  return std::string(operation) + " failed (Windows error " +
         std::to_string(GetLastError()) + ").";
}
std::wstring Fold(std::wstring name) {
  std::transform(name.begin(), name.end(), name.begin(), towlower);
  return name;
}
std::uintptr_t RemoteLibrary(HANDLE process, DWORD pid,
                             const std::filesystem::path &module) {
  (void)process;
  Handle snapshot(
      CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
  if (snapshot.value == INVALID_HANDLE_VALUE)
    return 0;
  MODULEENTRY32W entry = {};
  entry.dwSize = sizeof(entry);
  if (!Module32FirstW(snapshot.value, &entry))
    return 0;
  do {
    if (Fold(entry.szModule) == Fold(module.filename().native()))
      return reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
  } while (Module32NextW(snapshot.value, &entry));
  return 0;
}
bool LoadLibraryIntoClient(const ClientProcess &client,
                           const std::filesystem::path &path,
                           std::string &error) {
  if (!ValidateClientIdentity(client.pid, client.creationTime,
                              client.javaExecutable, error))
    return false;
  Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                 PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                                 PROCESS_VM_READ,
                             FALSE, client.pid));
  if (!process.value) {
    error = WinError("OpenProcess");
    return false;
  }
  const FARPROC localEntry =
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
  HMODULE owner = nullptr;
  if (!localEntry ||
      !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(localEntry), &owner)) {
    error = WinError("Resolve LoadLibraryW");
    return false;
  }
  wchar_t ownerPath[32768] = {};
  GetModuleFileNameW(owner, ownerPath, 32768);
  const auto remoteBase = RemoteLibrary(process.value, client.pid, ownerPath);
  if (!remoteBase) {
    error = "The target loader module is unavailable.";
    return false;
  }
  const auto entryOffset = reinterpret_cast<std::uintptr_t>(localEntry) -
                           reinterpret_cast<std::uintptr_t>(owner);
  const std::wstring absolute = std::filesystem::absolute(path).native();
  const size_t bytes = (absolute.size() + 1) * sizeof(wchar_t);
  void *remotePath = VirtualAllocEx(process.value, nullptr, bytes,
                                    MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!remotePath) {
    error = WinError("Allocate DLL path");
    return false;
  }
  SIZE_T written = 0;
  if (!WriteProcessMemory(process.value, remotePath, absolute.c_str(), bytes,
                          &written) ||
      written != bytes) {
    error = WinError("Write DLL path");
    VirtualFreeEx(process.value, remotePath, 0, MEM_RELEASE);
    return false;
  }
  Handle thread(CreateRemoteThread(
      process.value, nullptr, 0,
      reinterpret_cast<LPTHREAD_START_ROUTINE>(remoteBase + entryOffset),
      remotePath, 0, nullptr));
  if (!thread.value) {
    error = WinError("Start LoadLibraryW");
    VirtualFreeEx(process.value, remotePath, 0, MEM_RELEASE);
    return false;
  }
  const DWORD waited = WaitForSingleObject(thread.value, 30000);
  if (waited != WAIT_OBJECT_0) {
    // The loader may still read the argument. Do not free a live thread's path,
    // terminate the target thread, or report success for an unobserved result.
    error = "LoadLibraryW has not returned after 30 seconds; its path "
            "allocation was retained.";
    return false;
  }
  VirtualFreeEx(process.value, remotePath, 0, MEM_RELEASE);
  // A thread exit code is 32-bit and cannot carry an x64 HMODULE reliably.
  if (!RemoteLibrary(process.value, client.pid, path)) {
    error =
        "LoadLibraryW returned but the selected native bridge is not mapped.";
    return false;
  }
  return true;
}
} // namespace
ClientRuntime::ClientRuntime(std::filesystem::path bridge)
    : bridge_(std::move(bridge)) {
  snapshot_.logDirectory =
      (bridge_.empty() ? BridgeCacheDirectory() : bridge_.parent_path()) /
      ".vapeclient" / "log";
  worker_ = std::thread(&ClientRuntime::Run, this);
}
ClientRuntime::~ClientRuntime() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  wake_.notify_all();
  worker_.join();
}
RuntimeSnapshot ClientRuntime::Snapshot() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return snapshot_;
}
void ClientRuntime::Refresh() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    refresh_ = true;
  }
  wake_.notify_one();
}
bool ClientRuntime::Load(std::uint32_t pid, std::string &error) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (snapshot_.phase == LoadPhase::Loading || request_) {
    error = "A client is already loading.";
    return false;
  }
  auto client =
      std::find_if(snapshot_.clients.begin(), snapshot_.clients.end(),
                   [&](const auto &candidate) { return candidate.pid == pid; });
  if (client == snapshot_.clients.end()) {
    error = "The selected client exited. Refresh the list.";
    return false;
  }
  if (client->loaded) {
    error = "The client already has the native bridge loaded.";
    return false;
  }
  if (!client->architectureKnown || !client->architecture64) {
    error = "This bridge requires a 64-bit JVM.";
    return false;
  }
  request_ = *client;
  snapshot_.phase = LoadPhase::Loading;
  snapshot_.selectedPid = pid;
  snapshot_.message =
      bridge_.empty() ? "Downloading native bridge" : "Preparing native bridge";
  snapshot_.downloading = bridge_.empty();
  snapshot_.downloadProgress = 0;
  snapshot_.downloadedBytes = snapshot_.downloadBytes = 0;
  snapshot_.bridgePath.clear();
  snapshot_.bridgeSha256.clear();
  snapshot_.stage = 1;
  ++snapshot_.operation;
  wake_.notify_one();
  return true;
}
void ClientRuntime::Fail(const std::string &message) {
  std::lock_guard<std::mutex> lock(mutex_);
  snapshot_.phase = LoadPhase::Failed;
  snapshot_.downloading = false;
  snapshot_.message = message;
}
void ClientRuntime::LoadClient(const ClientProcess &client) {
  std::string error;
  if (!ValidateClientIdentity(client.pid, client.creationTime,
                              client.javaExecutable, error)) {
    Fail(error);
    return;
  }
  std::filesystem::path bridge = bridge_;
  if (bridge.empty()) {
    const auto cache = BridgeCacheDirectory();
    CleanBridgeCache(cache);
    const auto downloaded = DownloadBridge(
        BridgeDownloadUrl, cache,
        [&](std::uint64_t received, std::uint64_t total) {
          std::lock_guard<std::mutex> lock(mutex_);
          snapshot_.downloadedBytes = received;
          snapshot_.downloadBytes = total;
          snapshot_.downloadProgress =
              total ? float(double(received) / double(total)) : 0;
          snapshot_.message =
              "Downloading native bridge (" + std::to_string(received / 1024) +
              " KB" +
              (total ? " / " + std::to_string(total / 1024) + " KB)" : ")");
        },
        [&] {
          std::lock_guard<std::mutex> lock(mutex_);
          return stopping_;
        });
    bridge = downloaded.path;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      snapshot_.bridgeSha256 = downloaded.sha256;
      snapshot_.downloadProgress = 1;
      snapshot_.downloading = false;
      snapshot_.message = "Preparing native bridge";
    }
  }
  if (!std::filesystem::is_regular_file(bridge)) {
    Fail("Native bridge file is missing: " + bridge.u8string());
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.bridgePath = bridge;
  }
  const std::wstring name =
      L"Local\\VapeUI.Load." + std::to_wstring(client.pid);
  Handle mapping(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr,
                                    PAGE_READWRITE, 0, sizeof(VapeUiLoadStatus),
                                    name.c_str()));
  if (!mapping.value || GetLastError() == ERROR_ALREADY_EXISTS) {
    Fail("The client has another active load operation.");
    return;
  }
  auto *status = static_cast<VapeUiLoadStatus *>(MapViewOfFile(
      mapping.value, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(VapeUiLoadStatus)));
  if (!status) {
    Fail(WinError("Map load status"));
    return;
  }
  *status = {};
  status->magic = VAPE_UI_STATUS_MAGIC;
  status->size = sizeof(*status);
  status->pid = client.pid;
  status->creation_time = client.creationTime;
  status->stage = 1;
  status->state = VapeUiRunning;
  if (!LoadLibraryIntoClient(client, bridge, error)) {
    UnmapViewOfFile(status);
    Fail(error);
    return;
  }
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(180);
  Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                             FALSE, client.pid));
  bool observed = false;
  while (std::chrono::steady_clock::now() < deadline) {
    {
      std::unique_lock<std::mutex> lock(mutex_);
      if (wake_.wait_for(lock, std::chrono::milliseconds(50),
                         [&] { return stopping_; }))
        break;
      snapshot_.stage = std::clamp(int(status->stage), 1, 30);
      const LONG revision = status->diagnostic_revision;
      if (!(revision & 1)) {
        char text[sizeof(status->diagnostic)] = {};
        memcpy(text, status->diagnostic, sizeof(text) - 1);
        MemoryBarrier();
        if (revision == status->diagnostic_revision && text[0])
          snapshot_.message = text;
      }
      if (status->state == VapeUiSucceeded || status->state == VapeUiFailed) {
        snapshot_.phase = status->state == VapeUiSucceeded
                              ? LoadPhase::Succeeded
                              : LoadPhase::Failed;
        observed = true;
        break;
      }
    }
    if (process.value &&
        WaitForSingleObject(process.value, 0) == WAIT_OBJECT_0) {
      Fail("The selected Minecraft process exited during initialization.");
      observed = true;
      break;
    }
  }
  UnmapViewOfFile(status);
  if (!observed)
    Fail("Native bridge initialization did not finish within the observation "
         "window. Inspect the native log before retrying.");
}
void ClientRuntime::Run() {
  auto nextScan = std::chrono::steady_clock::now();
  while (true) {
    std::optional<ClientProcess> load;
    bool scan;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      wake_.wait_until(lock, nextScan, [&] {
        return stopping_ || refresh_ || request_.has_value();
      });
      if (stopping_)
        return;
      load = std::move(request_);
      request_.reset();
      scan = refresh_ || std::chrono::steady_clock::now() >= nextScan;
      refresh_ = false;
    }
    try {
      if (load)
        LoadClient(*load);
      if (scan || load) {
        DiscoveryStats stats;
        auto clients = DiscoverClients(&stats);
        {
          std::lock_guard<std::mutex> lock(mutex_);
          snapshot_.clients = std::move(clients);
          snapshot_.discovery = stats;
        }
        nextScan = std::chrono::steady_clock::now() + std::chrono::seconds(1);
      }
    } catch (const std::exception &error) {
      Fail(std::string("Client operation failed: ") + error.what());
      nextScan = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    }
  }
}
std::string ClientsJson(const RuntimeSnapshot &snapshot) {
  std::ostringstream out;
  out << "{\"clients\":[";
  bool first = true;
  for (const auto &client : snapshot.clients) {
    if (!first)
      out << ',';
    first = false;
    out << "{\"pid\":" << client.pid
        << ",\"title\":" << std::quoted(client.title)
        << ",\"version\":" << std::quoted(client.version)
        << ",\"architecture64\":" << (client.architecture64 ? "true" : "false")
        << ",\"loaded\":" << (client.loaded ? "true" : "false") << '}';
  }
  out << "]}";
  return out.str();
}
} // namespace vape
