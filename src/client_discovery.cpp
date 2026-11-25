#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "client_discovery.hpp"
#include <windows.h>
#include "../native/load_status.h"
#include <tlhelp32.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <regex>
#include <utility>

namespace vape {
namespace {

class Handle {
public:
  explicit Handle(HANDLE value = nullptr) : value_(value) {}
  ~Handle() {
    if (value_ && value_ != INVALID_HANDLE_VALUE)
      CloseHandle(value_);
  }
  Handle(const Handle &) = delete;
  Handle &operator=(const Handle &) = delete;
  HANDLE get() const { return value_; }
  explicit operator bool() const {
    return value_ && value_ != INVALID_HANDLE_VALUE;
  }

private:
  HANDLE value_;
};

std::wstring Lower(std::wstring value) {
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](wchar_t character) { return wchar_t(std::towlower(character)); });
  return value;
}

std::string Utf8(const std::wstring &value) {
  if (value.empty())
    return {};
  const int size =
      WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), nullptr,
                          0, nullptr, nullptr);
  std::string output(size, '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()),
                      output.data(), size, nullptr, nullptr);
  return output;
}

bool IsJavaExecutable(const std::filesystem::path &path) {
  const std::wstring name = Lower(path.filename().native());
  return name == L"java.exe" || name == L"javaw.exe";
}

std::wstring NormalizedPath(const std::filesystem::path &path) {
  std::wstring value = path.lexically_normal().native();
  if (value.compare(0, 4, L"\\\\?\\") == 0)
    value.erase(0, 4);
  std::replace(value.begin(), value.end(), L'/', L'\\');
  return Lower(std::move(value));
}

bool ReadIdentity(HANDLE process, std::uint64_t &creationTime,
                  std::filesystem::path &executable) {
  DWORD exitCode = 0;
  if (!GetExitCodeProcess(process, &exitCode) || exitCode != STILL_ACTIVE)
    return false;
  FILETIME creation, exit, kernel, user;
  if (!GetProcessTimes(process, &creation, &exit, &kernel, &user))
    return false;
  std::wstring path(32768, L'\0');
  DWORD length = DWORD(path.size());
  if (!QueryFullProcessImageNameW(process, 0, path.data(), &length))
    return false;
  path.resize(length);
  creationTime =
      (std::uint64_t(creation.dwHighDateTime) << 32) | creation.dwLowDateTime;
  executable = path;
  return true;
}

void ReadArchitecture(HANDLE process, ClientProcess &client) {
  using IsWow64Process2Function = BOOL(WINAPI *)(HANDLE, USHORT *, USHORT *);
  static auto isWow64Process2 = reinterpret_cast<IsWow64Process2Function>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
  if (isWow64Process2) {
    USHORT processMachine = 0, nativeMachine = 0;
    if (isWow64Process2(process, &processMachine, &nativeMachine)) {
      const USHORT machine = processMachine ? processMachine : nativeMachine;
      client.architecture64 = machine == IMAGE_FILE_MACHINE_AMD64 ||
                              machine == IMAGE_FILE_MACHINE_ARM64 ||
                              machine == IMAGE_FILE_MACHINE_IA64;
      client.architectureKnown = true;
      return;
    }
  }
  BOOL isWow64 = FALSE;
  if (IsWow64Process(process, &isWow64)) {
    SYSTEM_INFO system = {};
    GetNativeSystemInfo(&system);
    const bool system64 =
        system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
        system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ||
        system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64;
    client.architecture64 = system64 && !isWow64;
    client.architectureKnown = true;
  }
}

bool ReadModules(ClientProcess &client) {
  // A downloaded bridge has a random .tmp filename. Its existing status
  // mapping is retained by the native bridge for the lifetime of the JVM.
  const std::wstring markerName =
      L"Local\\VapeUI.Load." + std::to_wstring(client.pid);
  Handle marker(OpenFileMappingW(FILE_MAP_READ, FALSE, markerName.c_str()));
  if (marker) {
    const auto *status = static_cast<const VapeUiLoadStatus *>(MapViewOfFile(
        marker.get(), FILE_MAP_READ, 0, 0, sizeof(VapeUiLoadStatus)));
    if (status) {
      client.loaded = status->magic == VAPE_UI_STATUS_MAGIC &&
                      status->size == sizeof(*status) &&
                      status->pid == client.pid &&
                      status->creation_time == client.creationTime;
      UnmapViewOfFile(status);
    }
  }
  HANDLE snapshot = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 3; ++attempt) {
    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32,
                                        client.pid);
    if (snapshot != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH)
      break;
  }
  Handle modules(snapshot);
  if (!modules)
    return false;
  MODULEENTRY32W module = {};
  module.dwSize = sizeof(module);
  if (!Module32FirstW(modules.get(), &module))
    return false;
  do {
    const std::wstring name = Lower(module.szModule);
    if (name == L"jvm.dll")
      client.jvmConfirmed = true;
    if (name == L"vapelauncheragent.dll" || name == L"vape421native.dll" ||
        name == L"vape-v4.21native.dll")
      client.loaded = true;
  } while (Module32NextW(modules.get(), &module));
  return true;
}

struct CandidateWindow {
  DWORD pid;
  std::wstring title;
  std::wstring windowClass;
  std::string runtimeLabel;
};

std::string RuntimeLabel(const std::wstring &title) {
  const std::pair<const wchar_t *, const char *> labels[] = {
      {L"minecraft", "Minecraft"},    {L"lunar client", "Lunar Client"},
      {L"badlion", "Badlion Client"}, {L"feather", "Feather Client"},
      {L"labymod", "LabyMod"},        {L"salwyrr", "Salwyrr"}};
  // Prefer the branded name when it also contains the word Minecraft.
  for (size_t index = 1; index < std::size(labels); ++index)
    if (title.find(labels[index].first) != std::wstring::npos)
      return labels[index].second;
  return title.find(labels[0].first) != std::wstring::npos ? labels[0].second
                                                           : "";
}

BOOL CALLBACK CollectWindow(HWND window, LPARAM parameter) {
  if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER))
    return TRUE;
  wchar_t className[256] = {};
  if (!GetClassNameW(window, className, int(std::size(className))))
    return TRUE;
  const std::wstring lowerClass = Lower(className);
  if (lowerClass != L"lwjgl" && lowerClass != L"glfw30")
    return TRUE;
  const int length = GetWindowTextLengthW(window);
  if (length <= 0 || length > 32767)
    return TRUE;
  std::wstring title(size_t(length) + 1, L'\0');
  const int copied = GetWindowTextW(window, title.data(), int(title.size()));
  if (copied <= 0)
    return TRUE;
  title.resize(copied);
  const std::string runtimeLabel = RuntimeLabel(Lower(title));
  if (runtimeLabel.empty())
    return TRUE;
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  if (!pid)
    return TRUE;
  auto &windows = *reinterpret_cast<std::vector<CandidateWindow> *>(parameter);
  windows.push_back({pid, std::move(title), className, runtimeLabel});
  return TRUE;
}

std::string VersionFromTitle(const std::wstring &title) {
  static const std::wregex version(
      LR"((?:^|[^0-9])((?:1|2[0-9])\.[0-9]{1,2}(?:\.[0-9]{1,2})?)(?:[^0-9]|$))");
  std::wsmatch match;
  return std::regex_search(title, match, version) ? Utf8(match[1].str()) : "";
}

} // namespace

std::vector<ClientProcess> DiscoverClients(DiscoveryStats *stats) {
  DiscoveryStats summary;
  std::map<DWORD, bool> javaPids;
  Handle processes(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
  if (processes) {
    PROCESSENTRY32W process = {};
    process.dwSize = sizeof(process);
    if (Process32FirstW(processes.get(), &process)) {
      do {
        if (IsJavaExecutable(process.szExeFile))
          javaPids.emplace(process.th32ProcessID, true);
      } while (Process32NextW(processes.get(), &process));
    }
  }
  summary.javaProcesses = std::uint32_t(javaPids.size());
  std::vector<CandidateWindow> windows;
  EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&windows));
  std::vector<ClientProcess> clients;
  std::map<DWORD, bool> visited;
  for (const auto &window : windows) {
    if (!javaPids.count(window.pid) || visited.count(window.pid))
      continue;
    visited.emplace(window.pid, true);
    ++summary.candidateWindows;
    Handle process(
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, window.pid));
    ClientProcess client;
    client.pid = window.pid;
    if (!process ||
        !ReadIdentity(process.get(), client.creationTime,
                      client.javaExecutable) ||
        !IsJavaExecutable(client.javaExecutable)) {
      ++summary.inaccessibleProcesses;
      continue;
    }
    ReadArchitecture(process.get(), client);
    const bool modulesAvailable = ReadModules(client);
    if (!modulesAvailable)
      ++summary.unavailableModuleLists;
    // A successful module inventory without a JVM contradicts the window
    // evidence. A denied inventory remains explicitly unconfirmed instead.
    if (modulesAvailable && !client.jvmConfirmed)
      continue;
    client.title = Utf8(window.title);
    client.version = VersionFromTitle(window.title);
    client.runtimeLabel = window.runtimeLabel;
    client.windowClass = Utf8(window.windowClass);
    clients.push_back(std::move(client));
  }
  std::sort(clients.begin(), clients.end(),
            [](const ClientProcess &left, const ClientProcess &right) {
              if (left.version != right.version)
                return left.version < right.version;
              return left.pid < right.pid;
            });
  if (stats)
    *stats = summary;
  return clients;
}

bool ValidateClientIdentity(std::uint32_t pid, std::uint64_t creationTime,
                            const std::filesystem::path &javaExecutable,
                            std::string &error) {
  error.clear();
  if (!pid || !creationTime || javaExecutable.empty()) {
    error = "The selected client has no complete process identity. Refresh the "
            "client list.";
    return false;
  }
  Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
  if (!process) {
    error = "The selected client exited or cannot be queried. Refresh the "
            "client list.";
    return false;
  }
  std::uint64_t currentCreation = 0;
  std::filesystem::path currentExecutable;
  if (!ReadIdentity(process.get(), currentCreation, currentExecutable)) {
    error = "The selected client is no longer running.";
    return false;
  }
  if (currentCreation != creationTime ||
      NormalizedPath(currentExecutable) != NormalizedPath(javaExecutable) ||
      !IsJavaExecutable(currentExecutable)) {
    error = "The selected process identity changed. Refresh the client list "
            "before loading.";
    return false;
  }
  return true;
}

} // namespace vape
