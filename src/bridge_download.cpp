#include "bridge_download.hpp"
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <array>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace vape {
namespace {
constexpr std::uint64_t MaximumBridgeBytes = 256ull * 1024 * 1024;
struct InternetHandle {
  HINTERNET value;
  explicit InternetHandle(HINTERNET handle) : value(handle) {
    if (!value)
      throw std::runtime_error("HTTPS operation failed (Windows error " +
                               std::to_string(GetLastError()) + ").");
  }
  ~InternetHandle() { WinHttpCloseHandle(value); }
  InternetHandle(const InternetHandle &) = delete;
};
void Require(BOOL success, const char *operation) {
  if (!success)
    throw std::runtime_error(std::string(operation) +
                             " failed (Windows error " +
                             std::to_string(GetLastError()) + ").");
}
std::string RandomToken() {
  std::array<unsigned char, 16> random{};
  if (BCryptGenRandom(nullptr, random.data(), ULONG(random.size()),
                      BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
    throw std::runtime_error("Temporary cache name generation failed.");
  std::ostringstream name;
  name << std::hex << std::setfill('0');
  for (auto value : random)
    name << std::setw(2) << unsigned(value);
  return name.str();
}
bool CacheName(const std::filesystem::path &path) {
  const auto name = path.filename().wstring();
  if (name.size() != 39 || name.compare(0, 3, L"tmp") != 0 ||
      name.compare(35, 4, L".tmp") != 0)
    return false;
  return name.find_first_not_of(L"0123456789abcdef", 3) == 35;
}
void CheckImage(const std::filesystem::path &path, std::uint64_t size) {
  std::ifstream file(path, std::ios::binary);
  IMAGE_DOS_HEADER dos{};
  file.read(reinterpret_cast<char *>(&dos), sizeof(dos));
  if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE ||
      dos.e_lfanew < LONG(sizeof(dos)) ||
      std::uint64_t(dos.e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > size)
    throw std::runtime_error(
        "The server response is not a valid native bridge.");
  file.seekg(dos.e_lfanew);
  IMAGE_NT_HEADERS64 image{};
  file.read(reinterpret_cast<char *>(&image), sizeof(image));
  if (!file || image.Signature != IMAGE_NT_SIGNATURE ||
      image.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
      !(image.FileHeader.Characteristics & IMAGE_FILE_DLL) ||
      image.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
      image.FileHeader.NumberOfSections == 0 ||
      image.FileHeader.NumberOfSections > 96 ||
      image.FileHeader.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER64))
    throw std::runtime_error("The downloaded bridge is not an x64 DLL.");
  const auto sectionOffset = std::uint64_t(dos.e_lfanew) + sizeof(DWORD) +
                             sizeof(IMAGE_FILE_HEADER) +
                             image.FileHeader.SizeOfOptionalHeader;
  if (sectionOffset +
          image.FileHeader.NumberOfSections * sizeof(IMAGE_SECTION_HEADER) >
      size)
    throw std::runtime_error(
        "The downloaded bridge has a truncated section table.");
  file.seekg(std::streamoff(sectionOffset));
  for (unsigned index = 0; index < image.FileHeader.NumberOfSections; ++index) {
    IMAGE_SECTION_HEADER section{};
    file.read(reinterpret_cast<char *>(&section), sizeof(section));
    if (!file ||
        std::uint64_t(section.PointerToRawData) + section.SizeOfRawData > size)
      throw std::runtime_error(
          "The downloaded bridge has a truncated section.");
  }
}
class Sha256 {
public:
  Sha256() {
    if (BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM,
                                    nullptr, 0) < 0)
      throw std::runtime_error("SHA-256 initialization failed.");
    if (BCryptCreateHash(algorithm_, &hash_, nullptr, 0, nullptr, 0, 0) < 0) {
      BCryptCloseAlgorithmProvider(algorithm_, 0);
      throw std::runtime_error("SHA-256 state creation failed.");
    }
  }
  ~Sha256() {
    BCryptDestroyHash(hash_);
    BCryptCloseAlgorithmProvider(algorithm_, 0);
  }
  void Update(unsigned char *data, ULONG size) {
    if (BCryptHashData(hash_, data, size, 0) < 0)
      throw std::runtime_error("SHA-256 update failed.");
  }
  std::string Finish() {
    std::array<unsigned char, 32> digest{};
    if (BCryptFinishHash(hash_, digest.data(), ULONG(digest.size()), 0) < 0)
      throw std::runtime_error("SHA-256 finalization failed.");
    std::ostringstream text;
    text << std::hex << std::setfill('0');
    for (auto value : digest)
      text << std::setw(2) << unsigned(value);
    return text.str();
  }

private:
  BCRYPT_ALG_HANDLE algorithm_ = nullptr;
  BCRYPT_HASH_HANDLE hash_ = nullptr;
};
} // namespace

std::filesystem::path BridgeCacheDirectory() {
  std::wstring temporary(32768, L'\0');
  const DWORD length = GetTempPathW(DWORD(temporary.size()), temporary.data());
  if (!length || length >= temporary.size())
    throw std::runtime_error("Windows temporary directory is unavailable.");
  temporary.resize(length);
  return std::filesystem::path(temporary) / L"OpenVape";
}

void CleanBridgeCache(const std::filesystem::path &directory) {
  std::error_code error;
  const auto expiry =
      std::filesystem::file_time_type::clock::now() - std::chrono::hours(24);
  for (std::filesystem::directory_iterator iterator(directory, error), end;
       !error && iterator != end; iterator.increment(error)) {
    const auto &entry = *iterator;
    if (!CacheName(entry.path()) || !entry.is_regular_file(error) ||
        entry.is_symlink(error))
      continue;
    const auto modified = entry.last_write_time(error);
    if (!error && modified < expiry)
      std::filesystem::remove(entry.path(), error);
    // An active mapped DLL may remain locked until its JVM exits.
    error.clear();
  }
}

DownloadedBridge DownloadBridge(const std::wstring &url,
                                const std::filesystem::path &directory,
                                const DownloadProgress &progress,
                                const std::function<bool()> &cancelled,
                                bool allowLoopbackHttpForTests) {
  auto checkCancelled = [&] {
    if (cancelled && cancelled())
      throw std::runtime_error("Download cancelled.");
  };
  checkCancelled();
  URL_COMPONENTS components{};
  components.dwStructSize = sizeof(components);
  components.dwHostNameLength = components.dwUrlPathLength =
      components.dwExtraInfoLength = DWORD(-1);
  Require(WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &components),
          "Parse download URL");
  const std::wstring host(components.lpszHostName, components.dwHostNameLength);
  const bool secure = components.nScheme == INTERNET_SCHEME_HTTPS;
  const bool loopback =
      allowLoopbackHttpForTests && components.nScheme == INTERNET_SCHEME_HTTP &&
      (host == L"127.0.0.1" || host == L"localhost" || host == L"[::1]");
  if (!secure && !loopback)
    throw std::runtime_error("The bridge download requires HTTPS.");
  std::wstring resource(components.lpszUrlPath, components.dwUrlPathLength);
  if (components.dwExtraInfoLength)
    resource.append(components.lpszExtraInfo, components.dwExtraInfoLength);
  if (resource.empty())
    resource = L"/";
  InternetHandle session(
      WinHttpOpen(L"OpenVapeLauncher/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  Require(WinHttpSetTimeouts(session.value, 5000, 10000, 10000, 10000),
          "Set download timeout");
  InternetHandle connection(
      WinHttpConnect(session.value, host.c_str(), components.nPort, 0));
  InternetHandle request(WinHttpOpenRequest(
      connection.value, L"GET", resource.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
  DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  Require(WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY,
                           &redirects, sizeof(redirects)),
          "Set redirect policy");
  Require(WinHttpSendRequest(request.value, L"Cache-Control: no-cache\r\n",
                             DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0),
          "Send bridge request");
  Require(WinHttpReceiveResponse(request.value, nullptr),
          "Receive bridge response");
  DWORD status = 0, size = sizeof(status);
  Require(
      WinHttpQueryHeaders(request.value,
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                          WINHTTP_NO_HEADER_INDEX),
      "Read HTTP status");
  if (status != 200)
    throw std::runtime_error("Bridge download returned HTTP " +
                             std::to_string(status) + ".");
  wchar_t lengthHeader[32]{};
  size = sizeof(lengthHeader);
  std::uint64_t total = 0;
  if (WinHttpQueryHeaders(request.value, WINHTTP_QUERY_CONTENT_LENGTH,
                          WINHTTP_HEADER_NAME_BY_INDEX, lengthHeader, &size,
                          WINHTTP_NO_HEADER_INDEX)) {
    wchar_t *end = nullptr;
    total = _wcstoui64(lengthHeader, &end, 10);
    if (end == lengthHeader || *end || total == 0 || total > MaximumBridgeBytes)
      throw std::runtime_error("The bridge download size is invalid.");
  }
  checkCancelled();
  std::filesystem::create_directories(directory);
  const std::filesystem::path path =
      directory /
      (L"tmp" + std::filesystem::path(RandomToken()).wstring() + L".tmp");
  HANDLE file = CreateFileW(
      path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
      FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    throw std::runtime_error("Temporary download file creation failed.");
  std::uint64_t received = 0;
  try {
    Sha256 hash;
    std::array<unsigned char, 64 * 1024> buffer{};
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::minutes(3);
    if (progress)
      progress(0, total);
    while (true) {
      checkCancelled();
      if (std::chrono::steady_clock::now() >= deadline)
        throw std::runtime_error("Bridge download exceeded three minutes.");
      DWORD count = 0;
      Require(WinHttpReadData(request.value, buffer.data(),
                              DWORD(buffer.size()), &count),
              "Read bridge bytes");
      if (!count)
        break;
      if (received + count > MaximumBridgeBytes ||
          (total && received + count > total))
        throw std::runtime_error("Bridge download exceeded its expected size.");
      DWORD written = 0;
      Require(WriteFile(file, buffer.data(), count, &written, nullptr),
              "Save bridge bytes");
      if (written != count)
        throw std::runtime_error("Temporary download write was incomplete.");
      hash.Update(buffer.data(), count);
      received += count;
      if (progress)
        progress(received, total);
    }
    if (!received || (total && received != total))
      throw std::runtime_error(
          "Bridge download was interrupted before completion.");
    checkCancelled();
    Require(FlushFileBuffers(file), "Flush bridge download");
    CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
    CheckImage(path, received);
    return {path, hash.Finish(), received};
  } catch (...) {
    if (file != INVALID_HANDLE_VALUE)
      CloseHandle(file);
    DeleteFileW(path.c_str());
    throw;
  }
}
} // namespace vape
