#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "download.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bcrypt.h>
#include <chrono>
#include <cwctype>
#include <memory>
#include <mutex>
#include <optional>
#include <shlwapi.h>
#include <stdexcept>
#include <thread>
#include <vector>
#include <winhttp.h>

namespace downloader {
namespace fs = std::filesystem;
namespace {
struct InternetDelete {
  void operator()(void *handle) const {
    if (handle)
      WinHttpCloseHandle(handle);
  }
};
using Internet = std::unique_ptr<void, InternetDelete>;
struct File {
  HANDLE handle = INVALID_HANDLE_VALUE;
  ~File() {
    if (handle != INVALID_HANDLE_VALUE)
      CloseHandle(handle);
  }
};
struct NetworkError : std::runtime_error {
  explicit NetworkError(const std::string &message)
      : std::runtime_error(message) {}
};
struct Interrupted {
  Action action;
};
std::wstring widen(const std::string &text) {
  return {text.begin(), text.end()};
}
std::wstring upper(std::wstring text) {
  std::transform(text.begin(), text.end(), text.begin(), towupper);
  return text;
}
void checkNetwork(BOOL ok, const char *operation) {
  if (!ok) {
    DWORD code = GetLastError();
    throw NetworkError(std::string(operation) + " (WinHTTP error " +
                       std::to_string(code) + ").");
  }
}
void checkAction(const Callback &callback, const Progress &progress) {
  if (callback) {
    auto action = callback(progress);
    if (action != Action::Continue)
      throw Interrupted{action};
  }
}
std::optional<uint64_t> number(std::wstring_view value) {
  if (value.empty())
    return {};
  uint64_t output = 0;
  for (wchar_t c : value) {
    if (c < L'0' || c > L'9' ||
        output > (UINT64_MAX - static_cast<uint64_t>(c - L'0')) / 10)
      return {};
    output = output * 10 + static_cast<uint64_t>(c - L'0');
  }
  return output;
}
struct Range {
  uint64_t start, end, total;
};
std::optional<Range> parseRange(std::wstring_view text) {
  if (!text.starts_with(L"bytes "))
    return {};
  text.remove_prefix(6);
  auto dash = text.find(L'-'), slash = text.find(L'/');
  if (dash == text.npos || slash == text.npos || dash >= slash)
    return {};
  auto start = number(text.substr(0, dash)),
       end = number(text.substr(dash + 1, slash - dash - 1)),
       total = number(text.substr(slash + 1));
  if (!start || !end || !total || *start > *end || *end >= *total)
    return {};
  return Range{*start, *end, *total};
}
std::wstring header(HINTERNET request, DWORD headerId) {
  DWORD bytes = 0;
  WinHttpQueryHeaders(request, headerId, WINHTTP_HEADER_NAME_BY_INDEX, nullptr,
                      &bytes, WINHTTP_NO_HEADER_INDEX);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes > 65536)
    return {};
  std::wstring result(bytes / sizeof(wchar_t), L'\0');
  if (!WinHttpQueryHeaders(request, headerId, WINHTTP_HEADER_NAME_BY_INDEX,
                           result.data(), &bytes, WINHTTP_NO_HEADER_INDEX))
    return {};
  result.resize(wcslen(result.c_str()));
  return result;
}
std::wstring effectiveUrl(HINTERNET request) {
  DWORD bytes = 0;
  WinHttpQueryOption(request, WINHTTP_OPTION_URL, nullptr, &bytes);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes > 65536)
    throw std::runtime_error("Unable to verify the response URL.");
  std::wstring result(bytes / sizeof(wchar_t), L'\0');
  checkNetwork(
      WinHttpQueryOption(request, WINHTTP_OPTION_URL, result.data(), &bytes),
      "Unable to obtain the response URL");
  result.resize(wcslen(result.c_str()));
  return result;
}
bool strongTag(const std::wstring &tag) {
  return tag.size() >= 2 && tag.front() == L'"' && tag.back() == L'"' &&
         tag.find_first_of(L"\r\n") == std::wstring::npos;
}
std::wstring filename(std::wstring path) {
  auto position = path.find_last_of(L'/');
  std::wstring value = position == path.npos ? path : path.substr(position + 1);
  if (value.empty())
    value = L"download";
  std::wstring decoded(value.size() + 1, L'\0');
  DWORD count = static_cast<DWORD>(decoded.size());
  if (SUCCEEDED(UrlUnescapeW(value.data(), decoded.data(), &count,
                             URL_UNESCAPE_AS_UTF8))) {
    decoded.resize(count);
    value = std::move(decoded);
  }
  for (auto &c : value)
    if (c < 32 ||
        std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos ||
        (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069))
      c = L'_';
  while (!value.empty() && (value.back() == L'.' || value.back() == L' '))
    value.pop_back();
  if (value.empty())
    value = L"download";
  auto stem = upper(value.substr(0, value.find(L'.')));
  if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
      stem == L"CONIN$" || stem == L"CONOUT$" ||
      (stem.size() == 4 &&
       (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
       (iswdigit(stem[3]) || stem[3] == L'¹' || stem[3] == L'²' ||
        stem[3] == L'³')))
    value = L"_" + value;
  if (value.size() > 200)
    value.resize(200);
  while (!value.empty() && (value.back() == L'.' || value.back() == L' '))
    value.pop_back();
  return value;
}
void startFile(Task &task, File &file, bool append) {
  if (!task.ownsPartial) {
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
      auto path =
          task.destination.parent_path() /
          (L".phoneway-download-" + std::to_wstring(GetCurrentProcessId()) +
           L"-" + std::to_wstring(GetTickCount64()) + L"-" +
           std::to_wstring(attempt) + L".part");
      file.handle =
          CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                      CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (file.handle != INVALID_HANDLE_VALUE) {
        task.partial = std::move(path);
        task.ownsPartial = true;
        break;
      }
      if (GetLastError() != ERROR_FILE_EXISTS &&
          GetLastError() != ERROR_ALREADY_EXISTS)
        break;
    }
    if (file.handle == INVALID_HANDLE_VALUE)
      throw std::runtime_error("Unable to create a download file.");
  } else {
    file.handle = CreateFileW(
        task.partial.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file.handle == INVALID_HANDLE_VALUE)
      throw std::runtime_error("Partial download is unavailable.");
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.handle, &info) ||
        (info.dwFileAttributes &
         (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
      throw std::runtime_error("Invalid partial download file.");
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file.handle, &size) || size.QuadPart < 0 ||
      static_cast<uint64_t>(size.QuadPart) != task.received)
    throw std::runtime_error("Partial file size changed unexpectedly.");
  LARGE_INTEGER offset{};
  offset.QuadPart = append ? static_cast<LONGLONG>(task.received) : 0;
  if (!SetFilePointerEx(file.handle, offset, nullptr, FILE_BEGIN) ||
      (!append && !SetEndOfFile(file.handle)))
    throw std::runtime_error("Unable to position the download file.");
  if (!append)
    task.received = 0;
}
void configureRequest(HINTERNET request) {
  DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
  checkNetwork(WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY,
                                &redirect, sizeof(redirect)),
               "Unable to configure redirect policy");
  DWORD disable = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
  checkNetwork(WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE,
                                &disable, sizeof(disable)),
               "Unable to configure request privacy");
  DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
  checkNetwork(WinHttpSetOption(request, WINHTTP_OPTION_AUTOLOGON_POLICY,
                                &logon, sizeof(logon)),
               "Unable to configure authentication policy");
}
void attempt(Task &task, const Callback &callback) {
  const auto url = parseUrl(task.url);
  Progress progress{task.received, 0, false, 0, L"Connecting…"};
  checkAction(callback, progress);
  Internet session(WinHttpOpen(
      L"Phoneway Download Manager/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session)
    checkNetwork(FALSE, "Unable to create HTTP session");
  checkNetwork(WinHttpSetTimeouts(session.get(), 10000, 10000, 10000, 10000),
               "Unable to configure HTTP timeouts");
  Internet connection(
      WinHttpConnect(session.get(), url.host.c_str(), url.port, 0));
  if (!connection)
    checkNetwork(FALSE, "Unable to connect");
  bool resume =
      task.received > 0 && strongTag(task.etag) && !task.effectiveUrl.empty();
  for (int requestNumber = 0; requestNumber < 2; ++requestNumber) {
    Internet request(WinHttpOpenRequest(
        connection.get(), L"GET", url.target.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        url.secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request)
      checkNetwork(FALSE, "Unable to create HTTP request");
    configureRequest(request.get());
    std::wstring headers = L"Accept-Encoding: identity\r\n";
    if (resume)
      headers += L"Range: bytes=" + std::to_wstring(task.received) +
                 L"-\r\nIf-Range: " + task.etag + L"\r\n";
    checkNetwork(WinHttpSendRequest(request.get(), headers.c_str(),
                                    static_cast<DWORD>(headers.size()),
                                    WINHTTP_NO_REQUEST_DATA, 0, 0, 0),
                 "Request failed");
    checkNetwork(WinHttpReceiveResponse(request.get(), nullptr),
                 "Response failed");
    DWORD status = 0, size = sizeof(status);
    checkNetwork(WinHttpQueryHeaders(request.get(),
                                     WINHTTP_QUERY_STATUS_CODE |
                                         WINHTTP_QUERY_FLAG_NUMBER,
                                     WINHTTP_HEADER_NAME_BY_INDEX, &status,
                                     &size, WINHTTP_NO_HEADER_INDEX),
                 "Unable to read HTTP status");
    auto contentType = header(request.get(), WINHTTP_QUERY_CONTENT_TYPE);
    std::transform(contentType.begin(), contentType.end(), contentType.begin(),
                   towlower);
    if (contentType.starts_with(L"text/html"))
      throw std::runtime_error(
          "This link opens a web page. Use a direct file URL.");
    auto encoding = header(request.get(), WINHTTP_QUERY_CONTENT_ENCODING);
    std::transform(encoding.begin(), encoding.end(), encoding.begin(),
                   towlower);
    if (!encoding.empty() && encoding != L"identity")
      throw std::runtime_error(
          "The server returned an unsupported content encoding.");
    const auto lengthText = header(request.get(), WINHTTP_QUERY_CONTENT_LENGTH);
    auto length = number(lengthText);
    if (!lengthText.empty() && !length)
      throw std::runtime_error("Invalid Content-Length.");
    auto tag = header(request.get(), WINHTTP_QUERY_ETAG);
    auto effective = effectiveUrl(request.get());
    bool append = false;
    std::optional<uint64_t> total, expectedEnd;
    if (resume && status == 206) {
      auto range =
          parseRange(header(request.get(), WINHTTP_QUERY_CONTENT_RANGE));
      if (!range || range->start != task.received ||
          range->end != range->total - 1 || tag != task.etag ||
          effective != task.effectiveUrl ||
          (length && *length != range->end - range->start + 1)) {
        resume = false;
        continue;
      }
      append = true;
      total = range->total;
      expectedEnd = range->end + 1;
    } else if (status == 200) {
      total = length;
      expectedEnd = length;
    } else if (resume && status == 416) {
      resume = false;
      continue;
    } else
      throw std::runtime_error("HTTP status " + std::to_string(status) +
                               ". Download unavailable.");
    File file;
    startFile(task, file, append);
    task.etag = strongTag(tag) ? tag : L"";
    task.effectiveUrl = effective;
    progress = {task.received, total.value_or(0), total.has_value(), 0,
                append ? L"Resuming…" : L"Downloading…"};
    if (total) {
      ULARGE_INTEGER space{};
      if (GetDiskFreeSpaceExW(task.destination.parent_path().c_str(), &space,
                              nullptr, nullptr) &&
          *total - task.received > space.QuadPart)
        throw std::runtime_error("Insufficient disk space.");
    }
    auto began = std::chrono::steady_clock::now();
    const uint64_t initial = task.received;
    std::array<unsigned char, 65536> buffer{};
    while (true) {
      checkAction(callback, progress);
      DWORD read = 0;
      const DWORD chunk = static_cast<DWORD>(
          task.limitBytesPerSecond
              ? std::min<uint64_t>(
                    buffer.size(),
                    std::max<uint64_t>(1024, task.limitBytesPerSecond / 4))
              : buffer.size());
      checkNetwork(WinHttpReadData(request.get(), buffer.data(), chunk, &read),
                   "Download interrupted");
      if (!read)
        break;
      if (expectedEnd &&
          (task.received > *expectedEnd || read > *expectedEnd - task.received))
        throw std::runtime_error("Server sent more bytes than declared.");
      DWORD written = 0;
      if (!WriteFile(file.handle, buffer.data(), read, &written, nullptr) ||
          written != read) {
        task.received += written;
        throw std::runtime_error(
            "Disk write failed. Check available space and permissions.");
      }
      task.received += written;
      progress.message = L"Downloading…";
      if (task.limitBytesPerSecond) {
        const double target = static_cast<double>(task.received - initial) /
                              static_cast<double>(task.limitBytesPerSecond);
        while (std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                             began)
                   .count() < target) {
          progress.received = task.received;
          checkAction(callback, progress);
          std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
      }
      double elapsed = std::chrono::duration<double>(
                           std::chrono::steady_clock::now() - began)
                           .count();
      progress.received = task.received;
      progress.bytesPerSecond =
          elapsed > 0 ? (task.received - initial) / elapsed : 0;
      progress.message = L"Downloading…";
    }
    if (expectedEnd && task.received != *expectedEnd)
      throw NetworkError(
          "Connection ended before the declared file size was received.");
    if (!FlushFileBuffers(file.handle))
      throw std::runtime_error("Unable to flush the download file.");
    checkAction(callback, progress);
    return;
  }
  throw std::runtime_error("The server returned an invalid range response.");
}
struct RangeRequest {
  Internet session, connection, request;
  DWORD status = 0;
  std::optional<Range> range;
  std::wstring tag, effective;
};
RangeRequest requestRange(const std::wstring &address, uint64_t first,
                          uint64_t last, const std::wstring &validator) {
  auto url = parseUrl(address);
  RangeRequest response;
  response.session.reset(WinHttpOpen(
      L"Phoneway Download Manager/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!response.session)
    checkNetwork(FALSE, "Unable to create HTTP session");
  checkNetwork(
      WinHttpSetTimeouts(response.session.get(), 10000, 10000, 10000, 10000),
      "Unable to configure timeouts");
  response.connection.reset(
      WinHttpConnect(response.session.get(), url.host.c_str(), url.port, 0));
  if (!response.connection)
    checkNetwork(FALSE, "Unable to create range connection");
  response.request.reset(WinHttpOpenRequest(
      response.connection.get(), L"GET", url.target.c_str(), nullptr,
      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
      url.secure ? WINHTTP_FLAG_SECURE : 0));
  if (!response.request)
    checkNetwork(FALSE, "Unable to create range request");
  configureRequest(response.request.get());
  std::wstring headers = L"Accept-Encoding: identity\r\nRange: bytes=" +
                         std::to_wstring(first) + L"-" + std::to_wstring(last) +
                         L"\r\n";
  if (!validator.empty())
    headers += L"If-Range: " + validator + L"\r\n";
  checkNetwork(WinHttpSendRequest(response.request.get(), headers.c_str(),
                                  static_cast<DWORD>(headers.size()),
                                  WINHTTP_NO_REQUEST_DATA, 0, 0, 0),
               "Range request failed");
  checkNetwork(WinHttpReceiveResponse(response.request.get(), nullptr),
               "Range response failed");
  DWORD size = sizeof(response.status);
  checkNetwork(
      WinHttpQueryHeaders(response.request.get(),
                          WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &response.status, &size,
                          WINHTTP_NO_HEADER_INDEX),
      "Unable to read range status");
  if (response.status == 206) {
    response.range =
        parseRange(header(response.request.get(), WINHTTP_QUERY_CONTENT_RANGE));
    response.tag = header(response.request.get(), WINHTTP_QUERY_ETAG);
    response.effective = effectiveUrl(response.request.get());
    auto type = header(response.request.get(), WINHTTP_QUERY_CONTENT_TYPE);
    std::transform(type.begin(), type.end(), type.begin(), towlower);
    auto encoding =
        header(response.request.get(), WINHTTP_QUERY_CONTENT_ENCODING);
    std::transform(encoding.begin(), encoding.end(), encoding.begin(),
                   towlower);
    auto length = header(response.request.get(), WINHTTP_QUERY_CONTENT_LENGTH);
    if (type.starts_with(L"text/html") ||
        (!encoding.empty() && encoding != L"identity") ||
        (!length.empty() &&
         (!response.range || number(length) != std::optional<uint64_t>{
                                                   response.range->end -
                                                   response.range->start + 1})))
      response.range.reset();
  }
  return response;
}
bool segmented(Task &task, const Callback &callback) {
  if (task.connections < 2 || task.limitBytesPerSecond || task.ownsPartial)
    return false;
  if (task.connections > 4)
    throw std::runtime_error("Select between one and four connections.");
  checkAction(callback, {0, 0, false, 0, L"Checking server Range support…"});
  try {
    uint64_t total = 0;
    std::wstring tag, effective;
    {
      auto probe = requestRange(task.url, 0, 0, L"");
      if (probe.status != 206 || !probe.range || probe.range->start != 0 ||
          probe.range->end != 0 || probe.range->total < 262144 ||
          probe.range->total > INT64_MAX || !strongTag(probe.tag))
        return false;
      total = probe.range->total;
      tag = probe.tag;
      effective = probe.effective;
    }
    ULARGE_INTEGER free{};
    if (!GetDiskFreeSpaceExW(task.destination.parent_path().c_str(), &free,
                             nullptr, nullptr) ||
        total > free.QuadPart)
      throw std::runtime_error(
          "Insufficient disk space for segmented download.");
    bool completed = false;
    Action action = Action::Continue;
    {
      File file;
      startFile(task, file, false);
      std::atomic_bool stop = false, failed = false;
      std::atomic<uint64_t> received = 0;
      std::atomic<unsigned> finished = 0;
      std::mutex disk;
      std::vector<std::jthread> workers;
      struct StopWorkers {
        std::atomic_bool &stop;
        ~StopWorkers() { stop = true; }
      } stopOnExit{stop};
      const unsigned count = task.connections;
      auto began = std::chrono::steady_clock::now();
      for (unsigned part = 0; part < count; ++part) {
        uint64_t first = (total / count) * part,
                 last = part + 1 == count ? total - 1
                                          : (total / count) * (part + 1) - 1;
        workers.emplace_back([&, first, last]() {
          try {
            auto response = requestRange(task.url, first, last, tag);
            if (response.status != 206 || !response.range ||
                response.range->start != first || response.range->end != last ||
                response.range->total != total || response.tag != tag ||
                response.effective != effective)
              throw std::runtime_error(
                  "Server returned an inconsistent segment.");
            uint64_t offset = first;
            std::array<unsigned char, 65536> buffer{};
            while (!stop.load()) {
              DWORD bytes = 0;
              checkNetwork(
                  WinHttpReadData(response.request.get(), buffer.data(),
                                  static_cast<DWORD>(buffer.size()), &bytes),
                  "Segment interrupted");
              if (!bytes)
                break;
              if (offset > last || bytes > last - offset + 1)
                throw std::runtime_error("Segment exceeds its declared range.");
              {
                std::lock_guard lock(disk);
                LARGE_INTEGER position{};
                position.QuadPart = static_cast<LONGLONG>(offset);
                DWORD written = 0;
                if (!SetFilePointerEx(file.handle, position, nullptr,
                                      FILE_BEGIN) ||
                    !WriteFile(file.handle, buffer.data(), bytes, &written,
                               nullptr) ||
                    written != bytes)
                  throw std::runtime_error("Segment disk write failed.");
              }
              offset += bytes;
              received += bytes;
            }
            if (!stop.load() && offset != last + 1)
              throw std::runtime_error("Segment ended early.");
          } catch (...) {
            failed = true;
            stop = true;
          }
          ++finished;
        });
      }
      while (finished.load() != count) {
        auto bytes = received.load();
        double elapsed = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - began)
                             .count();
        if (callback && action == Action::Continue)
          action =
              callback({bytes, total, true, elapsed > 0 ? bytes / elapsed : 0,
                        L"Downloading segments…"});
        if (action != Action::Continue)
          stop = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      workers.clear();
      completed = !failed && action == Action::Continue && received == total &&
                  FlushFileBuffers(file.handle);
    }
    if (!completed) {
      discardPartial(task);
      if (action != Action::Continue)
        throw Interrupted{action};
      return false;
    }
    task.received = total;
    task.etag = tag;
    task.effectiveUrl = effective;
    checkAction(callback, {total, total, true, 0, L"Segments completed."});
    return true;
  } catch (const Interrupted &) {
    throw;
  } catch (const std::exception &) {
    if (task.ownsPartial)
      discardPartial(task);
    return false;
  }
}
} // namespace

Url parseUrl(const std::wstring &address) {
  if (address.empty() || address.size() > 8192 ||
      address.find_first_of(L"\r\n\t ") != address.npos ||
      address.find(L'\0') != address.npos)
    throw std::runtime_error("Enter a valid HTTP or HTTPS direct file URL.");
  URL_COMPONENTSW parts{sizeof(parts)};
  parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUserNameLength =
      parts.dwPasswordLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
          static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(address.c_str(), static_cast<DWORD>(address.size()), 0,
                       &parts) ||
      !(parts.nScheme == INTERNET_SCHEME_HTTP ||
        parts.nScheme == INTERNET_SCHEME_HTTPS) ||
      !parts.dwHostNameLength || parts.dwUserNameLength ||
      parts.dwPasswordLength)
    throw std::runtime_error(
        "Enter an HTTP or HTTPS URL without login credentials.");
  std::wstring path;
  if (parts.dwUrlPathLength)
    path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
  std::wstring target = path.empty() ? L"/" : path;
  if (parts.dwExtraInfoLength)
    target.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  if (auto hash = target.find(L'#'); hash != target.npos)
    target.resize(hash);
  return {std::wstring(parts.lpszHostName, parts.dwHostNameLength), target,
          filename(path), parts.nPort, parts.nScheme == INTERNET_SCHEME_HTTPS};
}
bool validHash(const std::wstring &hash) {
  return hash.empty() || (hash.size() == 64 &&
                          std::all_of(hash.begin(), hash.end(), [](wchar_t c) {
                            return (c >= L'0' && c <= L'9') ||
                                   (c >= L'a' && c <= L'f') ||
                                   (c >= L'A' && c <= L'F');
                          }));
}
std::wstring sha256(const fs::path &path) {
  struct Crypto {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<unsigned char> object;
    ~Crypto() {
      if (hash)
        BCryptDestroyHash(hash);
      if (algorithm)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
  } crypto;
  auto verify = [](NTSTATUS result) {
    if (result < 0)
      throw std::runtime_error("SHA-256 calculation failed.");
  };
  verify(BCryptOpenAlgorithmProvider(&crypto.algorithm, BCRYPT_SHA256_ALGORITHM,
                                     nullptr, 0));
  DWORD objectSize = 0, received = 0;
  verify(BCryptGetProperty(crypto.algorithm, BCRYPT_OBJECT_LENGTH,
                           reinterpret_cast<PUCHAR>(&objectSize),
                           sizeof(objectSize), &received, 0));
  crypto.object.resize(objectSize);
  verify(BCryptCreateHash(crypto.algorithm, &crypto.hash, crypto.object.data(),
                          objectSize, nullptr, 0, 0));
  File file;
  file.handle =
      CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file.handle == INVALID_HANDLE_VALUE)
    throw std::runtime_error("Unable to read the downloaded file for SHA-256.");
  std::array<unsigned char, 65536> buffer{};
  while (true) {
    DWORD read = 0;
    if (!ReadFile(file.handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                  &read, nullptr))
      throw std::runtime_error("Unable to read the downloaded file.");
    if (!read)
      break;
    verify(BCryptHashData(crypto.hash, buffer.data(), read, 0));
  }
  std::array<unsigned char, 32> digest{};
  verify(BCryptFinishHash(crypto.hash, digest.data(),
                          static_cast<ULONG>(digest.size()), 0));
  const wchar_t *digits = L"0123456789ABCDEF";
  std::wstring result;
  for (auto byte : digest) {
    result.push_back(digits[byte >> 4]);
    result.push_back(digits[byte & 15]);
  }
  return result;
}
void discardPartial(Task &task) {
  if (task.ownsPartial && !DeleteFileW(task.partial.c_str()) &&
      GetLastError() != ERROR_FILE_NOT_FOUND)
    throw std::runtime_error("Unable to remove the partial download.");
  task.ownsPartial = false;
  task.partial.clear();
  task.received = 0;
  task.etag.clear();
  task.effectiveUrl.clear();
}
Result run(Task &task, const Callback &callback) {
  try {
    if (!validHash(task.expectedHash))
      throw std::runtime_error("Enter a 64-character SHA-256 checksum.");
    parseUrl(task.url);
    if (task.destination.empty())
      throw std::runtime_error("Choose a destination file.");
    if (GetFileAttributesW(task.destination.c_str()) != INVALID_FILE_ATTRIBUTES)
      throw std::runtime_error("A destination file already exists.");
    const bool downloaded = segmented(task, callback);
    if (!downloaded && task.connections > 1)
      checkAction(callback, {task.received, 0, false, 0,
                             L"Using a single validated connection."});
    if (!downloaded)
      for (int retry = 0;; ++retry) {
        try {
          attempt(task, callback);
          break;
        } catch (const NetworkError &) {
          if (retry >= 2)
            throw;
          checkAction(callback, {task.received, 0, false, 0,
                                 L"Connection interrupted. Retrying…"});
          std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
      }
    checkAction(callback,
                {task.received, task.received, true, 0, L"Verifying SHA-256…"});
    task.actualHash = sha256(task.partial);
    checkAction(callback,
                {task.received, task.received, true, 0, L"Verifying SHA-256…"});
    if (!task.expectedHash.empty() &&
        upper(task.expectedHash) != task.actualHash) {
      discardPartial(task);
      throw std::runtime_error(
          "SHA-256 checksum mismatch. The incomplete file was removed.");
    }
    if (!MoveFileExW(task.partial.c_str(), task.destination.c_str(),
                     MOVEFILE_WRITE_THROUGH))
      throw std::runtime_error(
          "Unable to finalize the download. Check destination permissions.");
    task.ownsPartial = false;
    task.partial.clear();
    return {State::Completed,
            L"Download completed. SHA-256: " + task.actualHash};
  } catch (const Interrupted &interrupted) {
    if (interrupted.action == Action::Cancel) {
      try {
        discardPartial(task);
      } catch (const std::exception &error) {
        return {State::Failed, widen(error.what())};
      }
      return {State::Cancelled, L"Download cancelled."};
    }
    return {State::Paused, L"Download paused."};
  } catch (const std::exception &error) {
    return {State::Failed, widen(error.what())};
  }
}
} // namespace downloader
