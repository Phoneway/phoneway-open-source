#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "archive_engine.h"
#include "sparse_image.h"
#include "super_image.h"
#include "payload_image.h"
#include "ofp_image.h"
#include <optional>
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cwctype>
#include <memory>
#include <stdexcept>
#include <unordered_set>

namespace unpacker {
namespace fs = std::filesystem;
namespace {
struct ArchiveDelete {
  void operator()(archive *value) const { archive_read_free(value); }
};
using Archive = std::unique_ptr<archive, ArchiveDelete>;

void verify(archive *ar, int result) {
  if (result != ARCHIVE_OK)
    throw std::runtime_error(archive_error_string(ar)
                                 ? archive_error_string(ar)
                                 : "Archive operation failed.");
}

bool proprietaryContainer(const fs::path& source){
  auto extension=source.extension().wstring();
  std::transform(extension.begin(),extension.end(),extension.begin(),towlower);
  return extension==L".pac"||
    extension==L".ozip"||extension==L".cpb"||extension==L".mbn";
}
void rejectProprietary(const fs::path& source){
  if(proprietaryContainer(source))
    throw std::runtime_error("This proprietary firmware container requires a dedicated parser. PAC, OZIP, CPB and MBN are unsupported.");
}

Archive open(const fs::path &source, const std::string &password) {
  Archive handle(archive_read_new());
  if (!handle)
    throw std::runtime_error("Unable to allocate the archive reader.");
  auto ar = handle.get();
  if(isZipWrappedOfp(source)){
    // OFP can contain a genuine ZIP wrapper. Only ZIP decoding is enabled for this case.
    verify(ar,archive_read_support_format_zip(ar));
  }else{
    verify(ar, archive_read_support_filter_gzip(ar));
    verify(ar, archive_read_support_filter_bzip2(ar));
    verify(ar, archive_read_support_filter_xz(ar));
    verify(ar, archive_read_support_filter_zstd(ar));
    verify(ar, archive_read_support_format_zip(ar));
    verify(ar, archive_read_support_format_tar(ar));
    verify(ar, archive_read_support_format_7zip(ar));
    verify(ar, archive_read_support_format_rar(ar));
    verify(ar, archive_read_support_format_rar5(ar));
  }
  auto extension = source.extension().wstring();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 towlower);
  rejectProprietary(source);
  if(isOps(source)||(isOfp(source)&&!isZipWrappedOfp(source)))throw std::runtime_error("Native OFP requires its dedicated Qualcomm reader.");
  if (extension == L".img" || source.filename() == L"payload.bin")
    throw std::runtime_error(
        "This firmware container requires a dedicated parser. Supported IMG "
        "inputs are Android "
        "sparse images and single-device raw super metadata images.");
  if (extension == L".gz" || extension == L".gzip" || extension == L".bz2" ||
      extension == L".xz" || extension == L".zst" || extension == L".zstd")
    verify(ar, archive_read_support_format_raw(ar));
  if (!password.empty())
    verify(ar, archive_read_add_passphrase(ar, password.c_str()));
  verify(ar, archive_read_open_filename_w(ar, source.c_str(), 65536));
  return handle;
}

Entry describe(archive *ar, archive_entry *entry, const fs::path &source,
               size_t index) {
  std::wstring name;
  if (archive_format(ar) == ARCHIVE_FORMAT_RAW) {
    const int filter = archive_filter_code(ar, 0);
    if (filter != ARCHIVE_FILTER_GZIP && filter != ARCHIVE_FILTER_BZIP2 &&
        filter != ARCHIVE_FILTER_XZ && filter != ARCHIVE_FILTER_ZSTD)
      throw std::runtime_error("File is not a supported compressed stream.");
    name = source.stem().wstring();
  } else {
    const wchar_t *wide = archive_entry_pathname_w(entry);
    if (!wide)
      throw std::runtime_error("Archive entry name cannot be decoded.");
    name = wide;
  }
  bool regular = archive_entry_filetype(entry) == AE_IFREG &&
                 !archive_entry_hardlink(entry) &&
                 !archive_entry_symlink(entry);
  return {index,
          name,
          archive_entry_size_is_set(entry) ? archive_entry_size(entry) : -1,
          regular,
          archive_entry_is_encrypted(entry) != 0,
          archive_entry_filetype(entry) == AE_IFDIR &&
              !archive_entry_symlink(entry) && !archive_entry_hardlink(entry)};
}

struct File {
  HANDLE handle = INVALID_HANDLE_VALUE;
  fs::path path;
  bool committed = false;
  ~File() {
    if (handle != INVALID_HANDLE_VALUE)
      CloseHandle(handle);
    if (!committed && !path.empty())
      DeleteFileW(path.c_str());
  }
};

std::filesystem::path safeRelative(std::wstring_view name);

void ensureDirectories(const fs::path &destination, const fs::path &relative) {
  fs::path current = destination;
  for (const auto &part : relative) {
    if (part.empty())
      continue;
    current /= part;
    if (!CreateDirectoryW(current.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS)
      throw std::runtime_error("Unable to create an archive directory.");
    auto attributes = GetFileAttributesW(current.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
      throw std::runtime_error("Unsafe or unavailable extraction directory.");
  }
}

void createStage(File &staging, const fs::path &destination) {
  for (unsigned attempt = 0; attempt < 32; ++attempt) {
    auto path = destination / (L".phoneway-extract-" +
                               std::to_wstring(GetCurrentProcessId()) + L"-" +
                               std::to_wstring(GetTickCount64()) + L"-" +
                               std::to_wstring(attempt) + L".part");
    staging.handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (staging.handle != INVALID_HANDLE_VALUE) {
      staging.path = std::move(path);
      return;
    }
    if (GetLastError() != ERROR_FILE_EXISTS &&
        GetLastError() != ERROR_ALREADY_EXISTS)
      break;
  }
  throw std::runtime_error("Unable to create a destination file.");
}
void finalize(File &staging, const fs::path &output) {
  if (!FlushFileBuffers(staging.handle))
    throw std::runtime_error("Unable to flush the destination file.");
  CloseHandle(staging.handle);
  staging.handle = INVALID_HANDLE_VALUE;
  if (!MoveFileExW(staging.path.c_str(), output.c_str(),
                   MOVEFILE_WRITE_THROUGH))
    throw std::runtime_error(
        "Unable to finalize extraction. The destination may already exist.");
  staging.committed = true;
}
std::wstring sparseName(const fs::path &source) {
  return source.stem().wstring() + L".raw.img";
}
size_t expandSparse(const fs::path &source, const fs::path &destination,
                    const Progress &progress, ExtractOptions options) {
  auto info = inspectSparse(source);
  auto output = destination / safeRelative(sparseName(source));
  if (GetFileAttributesW(output.c_str()) != INVALID_FILE_ATTRIBUTES)
    throw std::runtime_error("A destination file already exists.");
  ULARGE_INTEGER available{};
  if (!GetDiskFreeSpaceExW(destination.c_str(), &available, nullptr, nullptr) ||
      info.expandedSize > available.QuadPart)
    throw std::runtime_error("Insufficient destination disk space.");
  if (info.expandedSize > options.maximumOutput)
    throw std::runtime_error(
        "Sparse image exceeds the configured output limit.");
  File staging;
  createStage(staging, destination);
  uint64_t total = 0;
  decodeSparse(source, [&](std::span<const unsigned char> bytes) {
    if (progress && !progress(total))
      throw std::runtime_error("Extraction cancelled.");
    DWORD written = 0;
    if (!WriteFile(staging.handle, bytes.data(),
                   static_cast<DWORD>(bytes.size()), &written, nullptr) ||
        written != bytes.size())
      throw std::runtime_error("Destination write failed.");
    total += written;
  });
  if (total != info.expandedSize)
    throw std::runtime_error("Expanded sparse image size mismatch.");
  if (progress && !progress(total))
    throw std::runtime_error("Extraction cancelled.");
  finalize(staging, output);
  if(options.entryComplete)options.entryComplete(sparseName(source),false);
  return 1;
}

void writeEntry(archive *ar, const Entry &entry, const fs::path &destination,
                uint64_t &total, const Progress &progress,
                ExtractOptions options) {
  const auto relative = safeRelative(entry.name);
  const auto output =
      destination / (options.preserveFolders ? relative : relative.filename());
  if (options.preserveFolders)
    ensureDirectories(destination, relative.parent_path());
  if (GetFileAttributesW(output.c_str()) != INVALID_FILE_ATTRIBUTES)
    throw std::runtime_error("A destination file already exists. Choose an "
                             "empty folder or remove the conflicting file.");
  ULARGE_INTEGER available{};
  if (!GetDiskFreeSpaceExW(destination.c_str(), &available, nullptr, nullptr))
    throw std::runtime_error("Unable to determine destination free space.");
  if (entry.size >= 0 && static_cast<uint64_t>(entry.size) > available.QuadPart)
    throw std::runtime_error("Insufficient destination disk space.");
  if (entry.size >= 0 &&
      static_cast<uint64_t>(entry.size) > options.maximumOutput - total)
    throw std::runtime_error("Extraction exceeds the configured output limit.");
  File staging;
  createStage(staging, destination);
  std::array<unsigned char, 65536> buffer{};
  uint64_t writtenTotal = 0;
  while (true) {
    if (progress && !progress(total))
      throw std::runtime_error("Extraction cancelled.");
    auto count = archive_read_data(ar, buffer.data(), buffer.size());
    if (count < 0)
      verify(ar, static_cast<int>(count));
    if (count == 0)
      break;
    if (static_cast<uint64_t>(count) > options.maximumOutput - total)
      throw std::runtime_error(
          "Extraction exceeds the configured output limit.");
    DWORD written = 0;
    if (!WriteFile(staging.handle, buffer.data(), static_cast<DWORD>(count),
                   &written, nullptr) ||
        written != count)
      throw std::runtime_error(
          "Destination write failed. Check disk space and permissions.");
    total += written;
    writtenTotal += written;
  }
  if (entry.size >= 0 && writtenTotal != static_cast<uint64_t>(entry.size))
    throw std::runtime_error("Archive entry size mismatch.");
  finalize(staging, output);
}
std::filesystem::path safeRelative(std::wstring_view name) {
  if (name.empty() || name.size() > 32767 || name.front() == L'/' ||
      name.front() == L'\\')
    throw std::runtime_error("Unsafe archive entry path.");
  size_t first = 0;
  fs::path path;
  while (first < name.size()) {
    size_t end = name.find_first_of(L"/\\", first);
    if (end == std::wstring_view::npos)
      end = name.size();
    auto segment = name.substr(first, end - first);
    if (segment.empty() || segment == L"." || segment == L".." ||
        segment.back() == L'.' || segment.back() == L' ' ||
        segment.find_first_of(L"<>:\"|?*") != std::wstring_view::npos)
      throw std::runtime_error("Unsafe archive entry path.");
    for (wchar_t c : segment)
      if (c < 32 || (c >= 0x202a && c <= 0x202e) ||
          (c >= 0x2066 && c <= 0x2069))
        throw std::runtime_error("Unsafe archive entry name.");
    if (segment.size() > 255)
      throw std::runtime_error("Invalid archive entry name.");
    auto stem = std::wstring(segment.substr(0, segment.find(L'.')));
    std::transform(stem.begin(), stem.end(), stem.begin(), towupper);
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        stem == L"CONIN$" || stem == L"CONOUT$" ||
        (stem.size() == 4 &&
         (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
         ((stem[3] >= L'0' && stem[3] <= L'9') || stem[3] == L'¹' ||
          stem[3] == L'²' || stem[3] == L'³')))
      throw std::runtime_error("Reserved Windows device name.");
    path /= segment;
    first = end + 1;
  }
  if (path.empty() || name.back() == L'/' || name.back() == L'\\')
    throw std::runtime_error("Invalid archive entry name.");
  return path;
}
using PartitionConsumer=std::function<bool(std::span<const unsigned char>)>;
struct FirmwarePartition {
    std::wstring name;
    uint64_t size;
    std::optional<uint64_t> sourceOffset;
    bool encrypted=false;
    std::function<void(const PartitionConsumer&)> read;
    std::wstring label{}, startAddress{};
};
std::optional<uint64_t> sourceOffset(const SuperPartition& partition){
    if(partition.extents.empty())return {};
    auto first=partition.extents.front().offset;
    uint64_t next=first;
    for(const auto& extent:partition.extents){
        if(extent.zero||extent.offset!=next||extent.size>UINT64_MAX-next)return {};
        next+=extent.size;
    }
    return first;
}
std::optional<uint64_t> sourceOffset(const PayloadPartition&){return {};}
template<class Partition,class Reader>
std::vector<FirmwarePartition> partitionReaders(const fs::path& source,std::vector<Partition> partitions,Reader decode){
    std::vector<FirmwarePartition> result;
    result.reserve(partitions.size());
    for(auto& partition:partitions){
        auto name=partition.name;
        auto size=partition.size;
        auto offset=sourceOffset(partition);
        result.push_back({std::move(name),size,offset,false,[source,decode,partition=std::move(partition)](const auto& consumer){
            decode(source,partition,consumer);
        }});
    }
    return result;
}
std::optional<std::vector<FirmwarePartition>> firmwareEntries(const fs::path& source,const std::string& password){
    if(isOfp(source)||isOps(source)){
        if(isZipWrappedOfp(source))return {};
        auto package=inspectOfpQc(source,password);
        std::vector<FirmwarePartition> result;
        result.reserve(package.partitions.size());
        for(auto& partition:package.partitions){
            auto label=std::move(partition.label),address=std::move(partition.startAddress);
            auto name=partition.name;auto size=partition.size;auto offset=partition.offset;
            bool encrypted=partition.encryptedBytes!=0;
            result.push_back({std::move(name),size,offset,encrypted,[source,credential=package.credential,partition=std::move(partition)](const auto& consumer){
                readOfpPartition(source,partition,credential,consumer);
            },std::move(label),std::move(address)});
        }
        return result;
    }
    if(isRawSuper(source))return partitionReaders(source,inspectSuper(source),readSuperPartition);
    if(isAndroidPayload(source))return partitionReaders(source,inspectPayload(source),readPayloadPartition);
    return {};
}
} // namespace

std::wstring safeName(std::wstring_view name) {
  return safeRelative(name).filename().wstring();
}

std::vector<Entry> list(const fs::path &source, const std::string &password, const Progress &progress) {
  rejectProprietary(source);
  if (progress && !progress(0))
    throw std::runtime_error("Archive listing cancelled.");
  if (auto firmware = firmwareEntries(source,password)) {
    const auto& partitions = *firmware;
    std::vector<Entry> entries;
    for (const auto &partition : partitions) {
      if (progress && !progress(entries.size()))
        throw std::runtime_error("Archive listing cancelled.");
      entries.push_back({entries.size(), partition.name,
                         static_cast<int64_t>(partition.size), true, partition.encrypted, false, true, partition.sourceOffset,partition.label,partition.startAddress});
    }
    return entries;
  }
  if (!isOfp(source) && !isOps(source) && isSparseImage(source)) {
    auto info = inspectSparse(source);
    return {{0, sparseName(source), static_cast<int64_t>(info.expandedSize),
             true, false, false}};
  }
  auto handle = open(source, password);
  std::vector<Entry> result;
  size_t nameCharacters = 0;
  archive_entry *entry = nullptr;
  while (true) {
    int state = archive_read_next_header(handle.get(), &entry);
    if (state == ARCHIVE_EOF)
      break;
    verify(handle.get(), state);
    if (result.size() >= 100000)
      throw std::runtime_error(
          "Archive exceeds the 100,000-entry listing limit.");
    auto item = describe(handle.get(), entry, source, result.size());
    nameCharacters += item.name.size();
    if (nameCharacters > 8 * 1024 * 1024)
      throw std::runtime_error(
          "Archive names exceed the listing memory limit.");
    result.push_back(std::move(item));
    if (progress && !progress(result.size()))
      throw std::runtime_error("Archive listing cancelled.");
    verify(handle.get(), archive_read_data_skip(handle.get()));
  }
  return result;
}

std::vector<unsigned char> preview(const fs::path &source, size_t index,
                                   const std::string &password, const Progress &progress) {
  rejectProprietary(source);
  if (progress && !progress(0))
    throw std::runtime_error("Archive preview cancelled.");
  if (auto firmware = firmwareEntries(source,password)) {
    const auto& partitions = *firmware;
    if (index >= partitions.size())
      throw std::runtime_error("Selected firmware partition is unavailable.");
    std::vector<unsigned char> bytes;
    partitions[index].read([&](std::span<const unsigned char> block) {
          if (progress && !progress(bytes.size()))
            throw std::runtime_error("Archive preview cancelled.");
          auto amount = std::min<size_t>(4096 - bytes.size(), block.size());
          bytes.insert(bytes.end(), block.begin(), block.begin() + amount);
          return bytes.size() < 4096;
        });
    return bytes;
  }
  if (!isOfp(source) && !isOps(source) && isSparseImage(source)) {
    if (index != 0)
      throw std::runtime_error("Selected sparse image is unavailable.");
    return sparsePreview(source);
  }
  auto handle = open(source, password);
  archive_entry *entry = nullptr;
  for (size_t current = 0;; ++current) {
    int state = archive_read_next_header(handle.get(), &entry);
    if (state == ARCHIVE_EOF)
      throw std::runtime_error("Selected archive entry is unavailable.");
    verify(handle.get(), state);
    if (progress && !progress(current))
      throw std::runtime_error("Archive preview cancelled.");
    if (current == index) {
      if (!describe(handle.get(), entry, source, index).regular)
        throw std::runtime_error("Select a regular file to preview.");
      std::vector<unsigned char> bytes(4096);
      auto count = archive_read_data(handle.get(), bytes.data(), bytes.size());
      if (count < 0)
        verify(handle.get(), static_cast<int>(count));
      bytes.resize(static_cast<size_t>(count));
      return bytes;
    }
    verify(handle.get(), archive_read_data_skip(handle.get()));
  }
}

size_t extract(const fs::path &source, const fs::path &destination,
               const std::vector<size_t> &selections,
               const std::string &password, const Progress &progress,
               ExtractOptions options) {
  rejectProprietary(source);
  if (selections.empty())
    throw std::runtime_error("Select at least one regular file.");
  if (!options.maximumOutput)
    throw std::runtime_error("Set a positive extraction output limit.");
  auto attributes = GetFileAttributesW(destination.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES ||
      !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    throw std::runtime_error("Choose an existing ordinary destination folder.");
  std::unordered_set<size_t> remaining(selections.begin(), selections.end());
  if (!isOfp(source) && !isOps(source) && isSparseImage(source)) {
    if (remaining.size() != 1 || !remaining.contains(0))
      throw std::runtime_error("Select the Android sparse image.");
    return expandSparse(source, destination, progress, options);
  }
  if (auto firmware = firmwareEntries(source,password)) {
    const auto& partitions = *firmware;
    uint64_t total = 0;
    for (auto index : remaining) {
      if (index >= partitions.size() ||
          partitions[index].size > options.maximumOutput - total)
        throw std::runtime_error(
            "Invalid firmware selection or output limit exceeded.");
      total += partitions[index].size;
    }
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(destination.c_str(), &available, nullptr,
                             nullptr) ||
        total > available.QuadPart)
      throw std::runtime_error("Insufficient destination disk space.");
    total = 0;
    for (auto index : remaining) {
      const auto &partition = partitions[index];
      auto relative=safeRelative(partition.name);
      if(options.preserveFolders)ensureDirectories(destination,relative.parent_path());
      else relative=relative.filename();
      auto output = destination / relative;
      if (GetFileAttributesW(output.c_str()) != INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("A destination file already exists.");
      if (progress && !progress(total))
        throw std::runtime_error("Extraction cancelled.");
      File stage;
      createStage(stage, destination);
      partition.read([&](std::span<const unsigned char> bytes) {
            if (progress && !progress(total))
              throw std::runtime_error("Extraction cancelled.");
            DWORD written = 0;
            if (!WriteFile(stage.handle, bytes.data(),
                           static_cast<DWORD>(bytes.size()), &written,
                           nullptr) ||
                written != bytes.size())
              throw std::runtime_error("Firmware partition write failed.");
            total += written;
            return true;
          });
      if (progress && !progress(total))
        throw std::runtime_error("Extraction cancelled.");
      finalize(stage, output);
      if(options.entryComplete)options.entryComplete(partition.name,false);
    }
    return remaining.size();
  }
  auto handle = open(source, password);
  uint64_t total = 0;
  size_t current = 0, completed = 0;
  archive_entry *entry = nullptr;
  while (!remaining.empty()) {
    if (progress && !progress(total))
      throw std::runtime_error("Extraction cancelled.");
    int state = archive_read_next_header(handle.get(), &entry);
    if (state == ARCHIVE_EOF)
      throw std::runtime_error("Selected archive entry is unavailable.");
    verify(handle.get(), state);
    if (remaining.erase(current)) {
      auto item = describe(handle.get(), entry, source, current);
      if (item.directory && options.preserveFolders) {
        while (!item.name.empty() &&
               (item.name.back() == L'/' || item.name.back() == L'\\'))
          item.name.pop_back();
        ensureDirectories(destination, safeRelative(item.name));
        verify(handle.get(), archive_read_data_skip(handle.get()));
        ++completed;
        if(options.entryComplete)options.entryComplete(item.name,true);
      } else if (!item.regular)
        throw std::runtime_error("Only regular files can be extracted.");
      else {
        writeEntry(handle.get(), item, destination, total, progress, options);
        ++completed;
        if(options.entryComplete)options.entryComplete(item.name,false);
      }
    } else
      verify(handle.get(), archive_read_data_skip(handle.get()));
    ++current;
  }
  if (progress)
    progress(total);
  return completed;
}
size_t verifyIntegrity(const fs::path &source, const std::string &password,
                       const Progress &progress, uint64_t maximumOutput) {
  rejectProprietary(source);
  if (!maximumOutput)
    throw std::runtime_error("Set a positive verification limit.");
  uint64_t total = 0;
  auto consume = [&](uint64_t amount) {
    if (amount > maximumOutput - total)
      throw std::runtime_error(
          "Verification exceeds the configured output limit.");
    total += amount;
    if (progress && !progress(total))
      throw std::runtime_error("Verification cancelled.");
  };
  if (progress && !progress(0))
    throw std::runtime_error("Verification cancelled.");
  if (auto firmware = firmwareEntries(source,password)) {
    const auto& partitions = *firmware;
    for (const auto &partition : partitions)
      partition.read([&](std::span<const unsigned char> bytes) {
                           consume(bytes.size());
                           return true;
                         });
    return partitions.size();
  }
  if (!isOfp(source) && !isOps(source) && isSparseImage(source)) {
    auto info = inspectSparse(source);
    if (info.expandedSize > maximumOutput)
      throw std::runtime_error("Sparse image exceeds the verification limit.");
    decodeSparse(source, [&](std::span<const unsigned char> bytes) {
      consume(bytes.size());
    });
    if (total != info.expandedSize)
      throw std::runtime_error("Expanded sparse image size mismatch.");
    return 1;
  }
  auto handle = open(source, password);
  size_t files = 0, entries = 0;
  archive_entry *entry = nullptr;
  std::array<unsigned char, 65536> buffer{};
  while (true) {
    int state = archive_read_next_header(handle.get(), &entry);
    if (state == ARCHIVE_EOF)
      break;
    verify(handle.get(), state);
    if (++entries > 100000)
      throw std::runtime_error("Archive exceeds the verification entry limit.");
    if (progress && !progress(total))
      throw std::runtime_error("Verification cancelled.");
    auto item = describe(handle.get(), entry, source, entries - 1);
    if (!item.regular) {
      verify(handle.get(), archive_read_data_skip(handle.get()));
      if (!item.directory)
        throw std::runtime_error(
            "Archive contains an unsupported link or special entry.");
      while (!item.name.empty() &&
             (item.name.back() == L'/' || item.name.back() == L'\\'))
        item.name.pop_back();
      (void)safeRelative(item.name);
      continue;
    }
    (void)safeRelative(item.name);
    uint64_t size = 0;
    while (true) {
      auto count =
          archive_read_data(handle.get(), buffer.data(), buffer.size());
      if (count < 0)
        verify(handle.get(), static_cast<int>(count));
      if (!count)
        break;
      consume(static_cast<uint64_t>(count));
      size += static_cast<uint64_t>(count);
    }
    if (item.size >= 0 && size != static_cast<uint64_t>(item.size))
      throw std::runtime_error("Archive entry size mismatch.");
    ++files;
  }
  return files;
}
} // namespace unpacker
