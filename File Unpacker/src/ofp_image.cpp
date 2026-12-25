#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <objidl.h>
#include <shlwapi.h>
#include <xmllite.h>

#include "ofp_image.h"
#include "archive_engine.h"
#include <algorithm>
#include <array>
#include <cwctype>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_set>

namespace unpacker {
enum class OfpCipher { AesCfb, OpsBox };
struct OfpKey {
  OfpCipher cipher = OfpCipher::AesCfb;
  std::array<unsigned char, 16> key{}, iv{};
  std::array<uint32_t, 4> opsKey{};
  std::array<uint32_t, 62> mbox{};
  ~OfpKey() {
    SecureZeroMemory(key.data(), key.size());
    SecureZeroMemory(iv.data(), iv.size());
    SecureZeroMemory(opsKey.data(), sizeof(opsKey));
    SecureZeroMemory(mbox.data(), sizeof(mbox));
  }
};
namespace {
using Bytes = std::vector<unsigned char>;
constexpr uint64_t maxManifest = 8ull * 1024 * 1024;
constexpr uint64_t maxEncryptedPrefix = 64ull * 1024 * 1024;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
int hexDigit(wchar_t value) {
  if (value >= L'0' && value <= L'9') return value - L'0';
  if (value >= L'a' && value <= L'f') return value - L'a' + 10;
  if (value >= L'A' && value <= L'F') return value - L'A' + 10;
  return -1;
}
int hexDigit(char value) { return hexDigit(static_cast<wchar_t>(static_cast<unsigned char>(value))); }
template <size_t N, class String>
void parseHex(const String &text, std::array<unsigned char, N> &out,
              const char *error) {
  require(text.size() == N * 2, error);
  for (size_t i = 0; i < N; ++i) {
    int hi = hexDigit(text[i * 2]), lo = hexDigit(text[i * 2 + 1]);
    require(hi >= 0 && lo >= 0, error);
    out[i] = static_cast<unsigned char>((hi << 4) | lo);
  }
}
std::shared_ptr<OfpKey> parseCredential(const std::string &value) {
  if (value.empty()) return {};
  constexpr const char *error =
      "Enter the authorized Qualcomm OFP credential as qc:<32 hex key>:<32 hex IV> in Password. No default key is included.";
  require(value.size() == 68 && value.starts_with("qc:") && value[35] == ':', error);
  auto key = std::make_shared<OfpKey>();
  std::string_view input(value);
  parseHex(input.substr(3, 32), key->key, error);
  parseHex(input.substr(36, 32), key->iv, error);
  return key;
}
struct Cipher {
  BCRYPT_ALG_HANDLE algorithm{};
  BCRYPT_KEY_HANDLE key{};
  Bytes object;
  ~Cipher() {
    if (key) BCryptDestroyKey(key);
    if (!object.empty()) SecureZeroMemory(object.data(), object.size());
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
  }
};
Bytes decrypt(Bytes ciphertext, const OfpKey &credential) {
  if (ciphertext.empty()) return {};
  Cipher cipher;
  auto check = [](NTSTATUS status) { require(status >= 0, "OFP AES-CFB operation failed."); };
  check(BCryptOpenAlgorithmProvider(&cipher.algorithm, BCRYPT_AES_ALGORITHM, nullptr, 0));
  const wchar_t mode[] = BCRYPT_CHAIN_MODE_CFB;
  check(BCryptSetProperty(cipher.algorithm, BCRYPT_CHAINING_MODE,
        reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(mode)), sizeof(mode), 0));
  DWORD length = 0, returned = 0;
  check(BCryptGetProperty(cipher.algorithm, BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<PUCHAR>(&length), sizeof(length), &returned, 0));
  cipher.object.resize(length);
  check(BCryptGenerateSymmetricKey(cipher.algorithm, &cipher.key, cipher.object.data(),
        length, const_cast<PUCHAR>(credential.key.data()), 16, 0));
  DWORD messageBlock = 16;
  check(BCryptSetProperty(cipher.key, BCRYPT_MESSAGE_BLOCK_LENGTH,
        reinterpret_cast<PUCHAR>(&messageBlock), sizeof(messageBlock), 0));
  const auto originalSize = ciphertext.size();
  ciphertext.resize((originalSize + 15) & ~size_t(15), 0);
  Bytes plaintext(ciphertext.size());
  auto iv = credential.iv;
  ULONG actual = 0;
  check(BCryptDecrypt(cipher.key, ciphertext.data(), static_cast<ULONG>(ciphertext.size()),
        nullptr, iv.data(), 16, plaintext.data(), static_cast<ULONG>(plaintext.size()), &actual, 0));
  require(actual == ciphertext.size(), "OFP AES-CFB output length mismatch.");
  plaintext.resize(originalSize);
  return plaintext;
}
struct AesCfbReader {
  Cipher cipher;
  std::array<unsigned char, 16> iv{};
  Bytes pending;
  explicit AesCfbReader(const OfpKey &credential) : iv(credential.iv) {
    auto check = [](NTSTATUS status) { require(status >= 0, "OFP AES-CFB operation failed."); };
    check(BCryptOpenAlgorithmProvider(&cipher.algorithm, BCRYPT_AES_ALGORITHM, nullptr, 0));
    const wchar_t mode[] = BCRYPT_CHAIN_MODE_CFB;
    check(BCryptSetProperty(cipher.algorithm, BCRYPT_CHAINING_MODE,
          reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(mode)), sizeof(mode), 0));
    DWORD length = 0, returned = 0;
    check(BCryptGetProperty(cipher.algorithm, BCRYPT_OBJECT_LENGTH,
          reinterpret_cast<PUCHAR>(&length), sizeof(length), &returned, 0));
    cipher.object.resize(length);
    check(BCryptGenerateSymmetricKey(cipher.algorithm, &cipher.key, cipher.object.data(),
          length, const_cast<PUCHAR>(credential.key.data()), 16, 0));
    DWORD messageBlock = 16;
    check(BCryptSetProperty(cipher.key, BCRYPT_MESSAGE_BLOCK_LENGTH,
          reinterpret_cast<PUCHAR>(&messageBlock), sizeof(messageBlock), 0));
  }
  Bytes push(Bytes chunk, bool last) {
    pending.insert(pending.end(), chunk.begin(), chunk.end());
    const size_t ready = last ? pending.size() : pending.size() - pending.size() % 16;
    if (!ready)
      return {};
    Bytes block(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(ready));
    pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(ready));
    const auto original = block.size();
    if (last)
      block.resize((original + 15) & ~size_t(15), 0);
    Bytes plaintext(block.size());
    ULONG actual = 0;
    require(BCryptDecrypt(cipher.key, block.data(), static_cast<ULONG>(block.size()), nullptr, iv.data(), 16,
                          plaintext.data(), static_cast<ULONG>(plaintext.size()), &actual, 0) >= 0,
            "OFP AES-CFB operation failed.");
    require(actual == block.size(), "OFP AES-CFB output length mismatch.");
    plaintext.resize(original);
    return plaintext;
  }
};
Bytes readAt(std::ifstream &file, uint64_t offset, size_t length) {
  require(offset <= static_cast<uint64_t>(INT64_MAX), "OFP offset exceeds supported range.");
  Bytes data(length);
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  require(static_cast<bool>(file), "Unable to seek within OFP source.");
  if (length) {
    file.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(length));
    require(static_cast<size_t>(file.gcount()) == length, "Truncated OFP source.");
  }
  return data;
}
uint32_t little(const Bytes &data, size_t offset) {
  require(offset <= data.size() && data.size() - offset >= 4, "Truncated OFP trailer.");
  uint32_t value = 0;
  for (unsigned n = 0; n < 4; ++n) value |= static_cast<uint32_t>(data[offset+n]) << (n*8);
  return value;
}
uint64_t little64(const Bytes &data, size_t offset) {
  require(offset <= data.size() && data.size() - offset >= 8, "Truncated OFP trailer.");
  uint64_t value = 0;
  for (unsigned n = 0; n < 8; ++n) value |= static_cast<uint64_t>(data[offset+n]) << (n*8);
  return value;
}
uint16_t little16(const Bytes &data, size_t offset) {
  require(offset <= data.size() && data.size() - offset >= 2, "Truncated OFP trailer.");
  return static_cast<uint16_t>(data[offset] | (data[offset+1] << 8));
}
struct Trailer { uint64_t pageSize, xmlOffset, xmlSize; };
std::optional<Trailer> findTrailer(std::ifstream &file, uint64_t fileSize) {
  std::optional<Trailer> trailer;
  for (uint64_t page : {512ull, 4096ull}) {
    if (fileSize < page) continue;
    const uint64_t tail = fileSize - page;
    auto bytes = readAt(file, tail, static_cast<size_t>(page));
    if (little(bytes, 0x10) != 0x7cef) continue;
    const uint64_t offset = static_cast<uint64_t>(little(bytes, 0x14)) * page;
    uint64_t length = little(bytes, 0x18);
    if (offset >= tail) continue;
    if (length < 200) {
      if (tail - offset <= 0x57) continue;
      length = tail - offset - 0x57;
    }
    if (!length || length > maxManifest || length > tail - offset) continue;
    require(!trailer, "Ambiguous OFP QC trailer; inspection refused.");
    trailer = Trailer{page, offset, length};
  }
  return trailer;
}
bool xmlStart(const Bytes &bytes) {
  size_t i = 0;
  if (bytes.size() >= 3 && bytes[0]==0xef && bytes[1]==0xbb && bytes[2]==0xbf) i=3;
  while (i < bytes.size() && (bytes[i]==' ' || bytes[i]=='\n' || bytes[i]=='\r' || bytes[i]=='\t')) ++i;
  const std::string_view declaration = "<?xml";
  return bytes.size() - i >= declaration.size() &&
         std::equal(declaration.begin(), declaration.end(), bytes.begin()+i);
}
void trimManifest(Bytes &xml) {
  while (!xml.empty() && (xml.back()==0 || xml.back()==' ' || xml.back()=='\n' || xml.back()=='\r' || xml.back()=='\t'))
    xml.pop_back();
  if (xmlStart(xml)) {
    auto end = std::find(xml.rbegin(), xml.rend(), static_cast<unsigned char>('>'));
    if (end != xml.rend()) xml.resize(static_cast<size_t>(xml.rend() - end));
  }
}
struct XmlRelease {
  template<class T> void operator()(T *object) const { if (object) object->Release(); }
};
std::wstring attribute(IXmlReader *reader, const wchar_t *name) {
  HRESULT result = reader->MoveToAttributeByName(name, nullptr);
  if (result == S_FALSE) return {};
  require(SUCCEEDED(result), "Unable to read OFP XML attribute.");
  const wchar_t *value = nullptr;
  UINT count = 0;
  require(SUCCEEDED(reader->GetValue(&value, &count)), "Invalid OFP XML attribute.");
  std::wstring output(value, count);
  reader->MoveToElement();
  return output;
}
uint64_t number(std::wstring_view value, const char *error) {
  require(!value.empty(), error);
  uint64_t parsed = 0;
  for (wchar_t c : value) {
    require(c >= '0' && c <= '9' && parsed <= (UINT64_MAX - (c-'0'))/10, error);
    parsed = parsed*10 + (c-'0');
  }
  return parsed;
}
std::wstring elementName(IXmlReader *reader) {
  const wchar_t *name = nullptr;
  UINT length = 0;
  require(SUCCEEDED(reader->GetLocalName(&name,&length)), "Invalid OFP XML element.");
  return std::wstring(name,length);
}
std::wstring lower(std::wstring value) {
  std::transform(value.begin(), value.end(), value.begin(), towlower);
  return value;
}
bool startsWith(const std::wstring &value, std::wstring_view prefix) {
  return value.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), value.begin());
}

struct RawEntry {
  std::wstring group, name, label, address, sha, md5, encrypt;
  uint64_t offset = 0;
  uint64_t size = 0;
  uint64_t sectors = 0;
  bool hasOffset = false;
  bool hasSectors = false;
};

std::vector<RawEntry> readManifestEntries(Bytes xml, std::wstring &rootName) {
  trimManifest(xml);
  require(xmlStart(xml), "OFP manifest decryption failed: incorrect credential or unsupported variant.");
  std::unique_ptr<IStream,XmlRelease> input(SHCreateMemStream(xml.data(), static_cast<UINT>(xml.size())));
  require(static_cast<bool>(input), "Unable to open OFP manifest in memory.");
  IXmlReader *raw = nullptr;
  require(SUCCEEDED(CreateXmlReader(__uuidof(IXmlReader),reinterpret_cast<void **>(&raw),nullptr)), "Unable to initialize OFP XML reader.");
  std::unique_ptr<IXmlReader,XmlRelease> reader(raw);
  require(SUCCEEDED(reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit)) &&
          SUCCEEDED(reader->SetInput(input.get())), "Unable to configure secure OFP XML parsing.");
  std::vector<RawEntry> entries;
  std::wstring group;
  XmlNodeType node{};
  HRESULT state;
  while ((state=reader->Read(&node))==S_OK) {
    if (node != XmlNodeType_Element) continue;
    UINT depth = 0;
    require(SUCCEEDED(reader->GetDepth(&depth)) && depth <= 16, "OFP manifest nesting exceeds the supported limit.");
    if (depth==0) rootName = elementName(reader.get());
    if (depth==1) group=elementName(reader.get());
    auto path=attribute(reader.get(),L"Path");
    auto filename=attribute(reader.get(),L"filename");
    if (path.empty()) path=filename;
    if (path.empty()) continue;
    auto offset=attribute(reader.get(),L"FileOffsetInSrc");
    auto length=attribute(reader.get(),L"SizeInByteInSrc");
    auto sectors=attribute(reader.get(),L"SizeInSectorInSrc");
    if (offset.empty() && length.empty() && sectors.empty()) continue;
    if (length.empty() || (offset.empty() && sectors.empty())) continue;
    require(depth>=1 && !path.empty(), "Invalid OFP manifest entry.");
    (void)safeName(path);
    RawEntry entry;
    entry.group = group.empty() ? rootName : group;
    entry.name = std::move(path);
    entry.label = attribute(reader.get(),L"Label");
    if (entry.label.empty()) entry.label = attribute(reader.get(),L"label");
    entry.address = attribute(reader.get(),L"StartAddr");
    if (entry.address.empty()) entry.address = attribute(reader.get(),L"start_addr");
    entry.sha = attribute(reader.get(),L"sha256");
    if (entry.sha.empty()) entry.sha = attribute(reader.get(),L"Sha256");
    entry.md5 = attribute(reader.get(),L"md5");
    if (entry.md5.empty()) entry.md5 = attribute(reader.get(),L"MD5");
    entry.encrypt = lower(attribute(reader.get(),L"encrypt"));
    if (!offset.empty()) { entry.offset = number(offset, "Invalid OFP entry offset."); entry.hasOffset = true; }
    else { entry.offset = number(sectors, "Invalid OFP sector offset."); entry.hasOffset = true; }
    entry.size = number(length, "OFP entry requires an explicit byte length.");
    if (!sectors.empty() && !offset.empty()) {
      entry.sectors = number(sectors, "Invalid OFP sector length.");
      entry.hasSectors = true;
    }
    if (!entry.size) continue;
    require(entries.size()<100000, "OFP entry count exceeds the supported limit.");
    entries.push_back(std::move(entry));
  }
  require(state==S_FALSE && !entries.empty(),"OFP manifest is invalid or contains no supported entries.");
  return entries;
}

bool sectorLayoutFits(const std::vector<RawEntry> &entries, const Trailer &trailer) {
  for (const auto &entry : entries) {
    if (entry.offset > trailer.xmlOffset / trailer.pageSize) return false;
    const uint64_t start = entry.offset * trailer.pageSize;
    if (start > trailer.xmlOffset || entry.size > trailer.xmlOffset - start) return false;
  }
  return true;
}
bool byteLayoutFits(const std::vector<RawEntry> &entries, const Trailer &trailer) {
  for (const auto &entry : entries) {
    if (entry.offset > trailer.xmlOffset || entry.size > trailer.xmlOffset - entry.offset) return false;
  }
  return true;
}

OfpDecode qcDecode(const RawEntry &entry, bool encryptedManifest) {
  const auto group = entry.group;
  const auto name = lower(entry.name);
  if (startsWith(group, L"Sahara") || name.find(L"firehose") != std::wstring::npos) return OfpDecode::AesFull;
  if (group==L"Firmware" || startsWith(group, L"DigestsToSign") || startsWith(group, L"ChainedTableOfDigests") ||
      name.starts_with(L"digeststosign") || name.starts_with(L"chainedtableofdigests"))
    return OfpDecode::Raw;
  if (entry.encrypt == L"false") return OfpDecode::Raw;
  if (entry.encrypt == L"true" || encryptedManifest) return OfpDecode::AesPrefix;
  return OfpDecode::Raw;
}

std::vector<OfpPartition> buildPartitions(const std::vector<RawEntry> &raw, const Trailer &trailer,
                                          bool ops, bool encryptedManifest, bool strict) {
  const bool sectors = sectorLayoutFits(raw, trailer);
  require(sectors || byteLayoutFits(raw, trailer), "OFP entry crosses the manifest or falls outside the source.");
  std::vector<OfpPartition> entries;
  std::unordered_set<std::wstring> names;
  for (const auto &item : raw) {
    if (startsWith(item.group, L"Patch")) continue;
    uint64_t start = sectors ? item.offset * trailer.pageSize : item.offset;
    require(start <= trailer.xmlOffset && item.size <= trailer.xmlOffset - start && item.size <= INT64_MAX,
            "OFP entry crosses the manifest or falls outside the source.");
    if (item.hasSectors && item.sectors) {
      require(item.sectors <= UINT64_MAX / trailer.pageSize && item.size <= item.sectors * trailer.pageSize,
              "OFP entry byte length exceeds its declared storage extent.");
    }
    auto path = item.name;
    auto folded = lower(path);
    std::replace(folded.begin(), folded.end(), L'\\', L'/');
    if (!names.insert(folded).second) {
      path = item.group + L"_" + item.name;
      folded = lower(path);
      require(names.insert(folded).second, "Duplicate OFP output name.");
    }
    (void)safeName(path);
    OfpPartition entry;
    entry.label = item.label;
    if (entry.label.size()>128 || std::any_of(entry.label.begin(),entry.label.end(),[](wchar_t c){
        return c<32 || (c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069);
    })) entry.label.clear();
    const bool hex = item.address.starts_with(L"0x") || item.address.starts_with(L"0X");
    const auto prefix = hex ? 2u : 0u;
    if (item.address.size()>prefix && item.address.size()<=(hex?18u:20u) &&
        item.address.find_first_not_of(hex?L"0123456789ABCDEFabcdef":L"0123456789",prefix)==std::wstring::npos &&
        (hex || item.address.size()<20 || item.address<=L"18446744073709551615"))
      entry.startAddress = item.address;
    entry.name = std::move(path);
    entry.offset = start;
    entry.size = item.size;
    entry.strictHash = strict;
    entry.hashPage = ops ? 4096 : trailer.pageSize;
    if (ops) entry.decode = item.group==L"SAHARA" ? OfpDecode::OpsFull : OfpDecode::Raw;
    else entry.decode = qcDecode(item, encryptedManifest);
    if (entry.decode==OfpDecode::AesPrefix) entry.encryptedBytes = std::min<uint64_t>(item.size, 0x40000);
    else if (entry.decode==OfpDecode::AesFull || entry.decode==OfpDecode::OpsFull) entry.encryptedBytes = item.size;
    if (entry.decode==OfpDecode::AesPrefix)
      require(entry.encryptedBytes<=maxEncryptedPrefix,"OFP encrypted prefix exceeds the 64 MiB supported limit.");
    if (!item.sha.empty()) {
      parseHex(item.sha, entry.sha256, strict ? "OFP entry lacks a full SHA-256 digest. This variant cannot be verified safely."
                                              : "OFP entry SHA-256 digest is invalid.");
      entry.hasSha256 = true;
    } else if (strict) {
      throw std::runtime_error("OFP entry lacks a full SHA-256 digest. This variant cannot be verified safely.");
    }
    if (item.md5.size()==32) {
      parseHex(item.md5, entry.md5, "OFP entry MD5 digest is invalid.");
      entry.hasMd5 = true;
    }
    entries.push_back(std::move(entry));
  }
  require(!entries.empty(), "OFP manifest is invalid or contains no supported entries.");
  return entries;
}

std::vector<OfpPartition> parseManifest(Bytes xml, const Trailer &trailer, bool ops, bool encryptedManifest) {
  std::wstring root;
  auto raw = readManifestEntries(std::move(xml), root);
  const bool strict = root==L"OFP" || root==L"Package";
  return buildPartitions(raw, trailer, ops, encryptedManifest, strict);
}

struct Sha256 {
  BCRYPT_ALG_HANDLE algorithm{};
  BCRYPT_HASH_HANDLE hash{};
  Bytes object;
  ~Sha256(){if(hash)BCryptDestroyHash(hash);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);}
  void initialize() {
    require(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,"Unable to initialize SHA-256.");
    DWORD length=0,returned=0;
    require(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&length),sizeof(length),&returned,0)>=0,
            "Unable to allocate SHA-256 state.");
    object.resize(length);
    require(BCryptCreateHash(algorithm,&hash,object.data(),length,nullptr,0,0)>=0,"Unable to create SHA-256.");
  }
  void update(std::span<const unsigned char> bytes){
    if (bytes.empty()) return;
    require(BCryptHashData(hash,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),0)>=0,"SHA-256 update failed.");
  }
  std::array<unsigned char,32> finish(){
    std::array<unsigned char,32> result{};
    require(BCryptFinishHash(hash,result.data(),static_cast<ULONG>(result.size()),0)>=0,"SHA-256 finalization failed.");
    return result;
  }
};
std::array<unsigned char,16> md5Digest(std::span<const unsigned char> bytes) {
  BCRYPT_ALG_HANDLE algorithm{};
  BCRYPT_HASH_HANDLE hash{};
  require(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_MD5_ALGORITHM,nullptr,0)>=0,"Unable to initialize MD5.");
  DWORD length=0,returned=0;
  require(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&length),sizeof(length),&returned,0)>=0,
          "Unable to allocate MD5 state.");
  Bytes object(length);
  require(BCryptCreateHash(algorithm,&hash,object.data(),length,nullptr,0,0)>=0,"Unable to create MD5.");
  if (!bytes.empty())
    require(BCryptHashData(hash,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),0)>=0,"MD5 update failed.");
  std::array<unsigned char,16> result{};
  require(BCryptFinishHash(hash,result.data(),static_cast<ULONG>(result.size()),0)>=0,"MD5 finalization failed.");
  BCryptDestroyHash(hash);
  BCryptCloseAlgorithmProvider(algorithm,0);
  return result;
}
std::array<unsigned char,32> sha256Digest(std::span<const unsigned char> bytes) {
  Sha256 digest; digest.initialize(); digest.update(bytes); return digest.finish();
}
Bytes fromHex(std::string_view hex) {
  Bytes out(hex.size()/2);
  for (size_t i=0;i<out.size();++i) {
    int hi=hexDigit(hex[i*2]), lo=hexDigit(hex[i*2+1]);
    require(hi>=0 && lo>=0, "Invalid firmware key material.");
    out[i]=static_cast<unsigned char>((hi<<4)|lo);
  }
  return out;
}
unsigned char nibbleSwap(unsigned char value) {
  return static_cast<unsigned char>(((value & 0x0f) << 4) | ((value & 0xf0) >> 4));
}
void asciiKey(const std::array<unsigned char,16> &digest, std::array<unsigned char,16> &out) {
  constexpr char digits[] = "0123456789abcdef";
  for (size_t i=0;i<8;++i) {
    out[i*2] = static_cast<unsigned char>(digits[digest[i] >> 4]);
    out[i*2+1] = static_cast<unsigned char>(digits[digest[i] & 15]);
  }
}
std::shared_ptr<OfpKey> aesKey(const std::array<unsigned char,16> &key, const std::array<unsigned char,16> &iv) {
  auto credential = std::make_shared<OfpKey>();
  credential->key = key;
  credential->iv = iv;
  return credential;
}
std::shared_ptr<OfpKey> derivedAscii(std::span<const unsigned char> keyMaterial, std::span<const unsigned char> ivMaterial) {
  std::array<unsigned char,16> key{}, iv{};
  asciiKey(md5Digest(keyMaterial), key);
  asciiKey(md5Digest(ivMaterial), iv);
  return aesKey(key, iv);
}
Bytes deobfuscate(const Bytes &data, const Bytes &mask) {
  require(data.size()==mask.size(), "Invalid firmware key material.");
  Bytes out(data.size());
  for (size_t i=0;i<data.size();++i) out[i] = nibbleSwap(static_cast<unsigned char>(data[i] ^ mask[i]));
  return out;
}
Bytes shuffleKey(Bytes key, const Bytes &mask) {
  require(key.size()==16 && mask.size()==16, "Invalid firmware key material.");
  for (size_t i=0;i<16;i+=4) {
    key[i] = nibbleSwap(static_cast<unsigned char>(mask[i] ^ key[i]));
    key[i+1] = nibbleSwap(static_cast<unsigned char>(mask[i+1] ^ key[i+1]));
    key[i+2] = nibbleSwap(static_cast<unsigned char>(mask[i+2] ^ key[i+2]));
    key[i+3] = nibbleSwap(static_cast<unsigned char>(mask[i+3] ^ key[i+3]));
  }
  return key;
}
std::vector<std::shared_ptr<OfpKey>> qcKeys() {
  std::vector<std::shared_ptr<OfpKey>> keys;
  auto key1 = fromHex("42F2D5399137E2B2813CD8ECDF2F4D72");
  auto key2 = fromHex("F6C50203515A2CE7D8C3E1F938B7E94C");
  auto key3 = fromHex("67657963787565E837D226B69A495D21");
  keys.push_back(derivedAscii(shuffleKey(key2, key3), shuffleKey(key1, key3)));
  const char *sets[][3] = {
    {"27827963787265EF89D126B69A495A21","82C50203285A2CE7D8C3E198383CE94C","422DD5399181E223813CD8ECDF2E4D72"},
    {"E11AA7BB558A436A8375FD15DDD4651F","77DDF6A0696841F6B74782C097835169","A739742384A44E8BA45207AD5C3700EA"},
    {"67657963787565E837D226B69A495D21","F6C50203515A2CE7D8C3E1F938B7E94C","42F2D5399137E2B2813CD8ECDF2F4D72"},
    {"3C2D518D9BF2E4279DC758CD535147C3","87C74A29709AC1BF2382276C4E8DF232","598D92E967265E9BCABE2469FE4A915E"},
    {"8FB8FB261930260BE945B841AEFA9FD4","E529E82B28F5A2F8831D860AE39E425D","8A09DA60ED36F125D64709973372C1CF"},
    {"E8AE288C0192C54BF10C5707E9C4705B","D64FC385DCD52A3C9B5FBA8650F92EDA","79051FD8D8B6297E2E4559E997F63B7F"},
  };
  for (const auto &set : sets) {
    auto mask = fromHex(set[0]), user = fromHex(set[1]), iv = fromHex(set[2]);
    keys.push_back(derivedAscii(deobfuscate(user, mask), deobfuscate(iv, mask)));
  }
  return keys;
}

constexpr unsigned char opsSbox[2048] = {
#include "ops_sbox.inc"
};
uint32_t gsbox(uint32_t offset) {
  require(offset + 4 <= sizeof(opsSbox), "OPS key schedule overflow.");
  return static_cast<uint32_t>(opsSbox[offset]) | (static_cast<uint32_t>(opsSbox[offset+1])<<8) |
         (static_cast<uint32_t>(opsSbox[offset+2])<<16) | (static_cast<uint32_t>(opsSbox[offset+3])<<24);
}
std::array<uint32_t,4> opsUpdate(const std::array<uint32_t,4> &iv, const std::array<uint32_t,62> &box) {
  uint32_t d = iv[0] ^ box[0], a = iv[1] ^ box[1], b = iv[2] ^ box[2], c = iv[3] ^ box[3];
  uint32_t e = gsbox(((b >> 16) & 0xff) * 8 + 2) ^ gsbox(((a >> 8) & 0xff) * 8 + 3) ^ gsbox((c >> 24) * 8 + 1) ^ gsbox((d & 0xff) * 8) ^ box[4];
  uint32_t h = gsbox(((c >> 16) & 0xff) * 8 + 2) ^ gsbox(((b >> 8) & 0xff) * 8 + 3) ^ gsbox((d >> 24) * 8 + 1) ^ gsbox((a & 0xff) * 8) ^ box[5];
  uint32_t i = gsbox(((d >> 16) & 0xff) * 8 + 2) ^ gsbox(((c >> 8) & 0xff) * 8 + 3) ^ gsbox((a >> 24) * 8 + 1) ^ gsbox((b & 0xff) * 8) ^ box[6];
  a = gsbox(((d >> 8) & 0xff) * 8 + 3) ^ gsbox(((a >> 16) & 0xff) * 8 + 2) ^ gsbox((b >> 24) * 8 + 1) ^ gsbox((c & 0xff) * 8) ^ box[7];
  uint32_t g = 8;
  for (uint32_t round = 0; round < box[0x3c] - 2; ++round) {
    uint32_t dd = e >> 24, m = h >> 16, s = h >> 24, z = e >> 16, l = i >> 24, t = e >> 8;
    e = gsbox(((i >> 16) & 0xff) * 8 + 2) ^ gsbox(((h >> 8) & 0xff) * 8 + 3) ^ gsbox((a >> 24) * 8 + 1) ^ gsbox((e & 0xff) * 8) ^ box[g];
    h = gsbox(((a >> 16) & 0xff) * 8 + 2) ^ gsbox(((i >> 8) & 0xff) * 8 + 3) ^ gsbox(dd * 8 + 1) ^ gsbox((h & 0xff) * 8) ^ box[g+1];
    i = gsbox((z & 0xff) * 8 + 2) ^ gsbox(((a >> 8) & 0xff) * 8 + 3) ^ gsbox(s * 8 + 1) ^ gsbox((i & 0xff) * 8) ^ box[g+2];
    a = gsbox((t & 0xff) * 8 + 3) ^ gsbox((m & 0xff) * 8 + 2) ^ gsbox(l * 8 + 1) ^ gsbox((a & 0xff) * 8) ^ box[g+3];
    g += 4;
  }
  return {
    (gsbox(((i >> 16) & 0xff) * 8) & 0xff0000) ^ (gsbox(((h >> 8) & 0xff) * 8 + 1) & 0xff00) ^ (gsbox((a >> 24) * 8 + 3) & 0xff000000) ^ (gsbox((e & 0xff) * 8 + 2) & 0xff) ^ box[g],
    (gsbox(((a >> 16) & 0xff) * 8) & 0xff0000) ^ (gsbox(((i >> 8) & 0xff) * 8 + 1) & 0xff00) ^ (gsbox((e >> 24) * 8 + 3) & 0xff000000) ^ (gsbox((h & 0xff) * 8 + 2) & 0xff) ^ box[g+3],
    (gsbox(((e >> 16) & 0xff) * 8) & 0xff0000) ^ (gsbox(((a >> 8) & 0xff) * 8 + 1) & 0xff00) ^ (gsbox((h >> 24) * 8 + 3) & 0xff000000) ^ (gsbox((i & 0xff) * 8 + 2) & 0xff) ^ box[g+2],
    (gsbox(((h >> 16) & 0xff) * 8) & 0xff0000) ^ (gsbox(((e >> 8) & 0xff) * 8 + 1) & 0xff00) ^ (gsbox((i >> 24) * 8 + 3) & 0xff000000) ^ (gsbox((a & 0xff) * 8 + 2) & 0xff) ^ box[g+1]
  };
}
std::array<uint32_t,62> opsBoxFrom(const unsigned char *seed) {
  std::array<uint32_t,62> box{};
  for (size_t i=0;i<62;++i) box[i] = seed[i];
  return box;
}
std::array<uint32_t,62> opsSboxWords() {
  std::array<uint32_t,62> box{};
  for (size_t i=0;i<62;++i)
    box[i] = static_cast<uint32_t>(opsSbox[i*4]) | (static_cast<uint32_t>(opsSbox[i*4+1])<<8) |
             (static_cast<uint32_t>(opsSbox[i*4+2])<<16) | (static_cast<uint32_t>(opsSbox[i*4+3])<<24);
  return box;
}
struct OpsReader {
  std::array<uint32_t, 4> rkey{};
  std::array<uint32_t, 62> mbox{}, sbox{};
  Bytes pending;
  explicit OpsReader(const OfpKey &credential)
      : rkey(credential.opsKey), mbox(credential.mbox), sbox(opsSboxWords()) {}
  static uint32_t wordAt(const Bytes &input, size_t offset) {
    uint32_t value = 0;
    for (unsigned n = 0; n < 4 && offset + n < input.size(); ++n)
      value |= static_cast<uint32_t>(input[offset + n]) << (n * 8);
    return value;
  }
  static void appendWord(Bytes &output, uint32_t value) {
    for (unsigned n = 0; n < 4; ++n)
      output.push_back(static_cast<unsigned char>(value >> (n * 8)));
  }
  Bytes push(Bytes chunk, bool last) {
    pending.insert(pending.end(), chunk.begin(), chunk.end());
    Bytes output;
    if (!last) {
      const size_t ready = pending.size() - pending.size() % 16;
      size_t ptr = 0;
      while (ptr + 16 <= ready) {
        rkey = opsUpdate(rkey, mbox);
        for (unsigned i = 0; i < 4; ++i) {
          const uint32_t cipher = wordAt(pending, ptr + i * 4);
          appendWord(output, rkey[i] ^ cipher);
          rkey[i] = cipher;
        }
        ptr += 16;
      }
      pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(ready));
      return output;
    }
    const auto original = pending.size();
    if (pending.size() % 4)
      pending.resize(pending.size() + (4 - pending.size() % 4), 0);
    size_t length = pending.size();
    size_t ptr = 0;
    if (length > 0x0f) {
      for (; ptr < pending.size() && length > 0x0f; ptr += 0x10) {
        rkey = opsUpdate(rkey, mbox);
        for (unsigned i = 0; i < 4; ++i) {
          const uint32_t cipher = wordAt(pending, ptr + i * 4);
          appendWord(output, rkey[i] ^ cipher);
          rkey[i] = cipher;
        }
        length -= 0x10;
      }
    }
    if (length) {
      rkey = opsUpdate(rkey, sbox);
      size_t cursor = ptr;
      unsigned index = 0;
      while (length) {
        const uint32_t cipher = wordAt(pending, cursor);
        appendWord(output, cipher ^ rkey[index]);
        rkey[index] = cipher;
        cursor += 4;
        ++index;
        length = length > 4 ? length - 4 : 0;
      }
    }
    pending.clear();
    if (output.size() > original)
      output.resize(original);
    return output;
  }
};
Bytes opsDecrypt(Bytes input, const OfpKey &credential) {
  const auto original = input.size();
  if (original % 4) input.resize(original + (4 - original % 4), 0);
  Bytes output;
  output.reserve(input.size());
  auto rkey = credential.opsKey;
  const auto sbox = opsSboxWords();
  size_t length = input.size();
  size_t ptr = 0;
  auto word = [&](size_t offset) {
    uint32_t value = 0;
    for (unsigned n=0;n<4 && offset+n<input.size();++n) value |= static_cast<uint32_t>(input[offset+n]) << (n*8);
    return value;
  };
  auto append = [&](uint32_t value) {
    for (unsigned n=0;n<4;++n) output.push_back(static_cast<unsigned char>(value >> (n*8)));
  };
  if (length > 0x0f) {
    for (; ptr < input.size() && length > 0x0f; ptr += 0x10) {
      rkey = opsUpdate(rkey, credential.mbox);
      for (unsigned i=0;i<4;++i) {
        uint32_t cipher = word(ptr + i*4);
        append(rkey[i] ^ cipher);
        rkey[i] = cipher;
      }
      length -= 0x10;
    }
  }
  if (length) {
    rkey = opsUpdate(rkey, sbox);
    size_t cursor = ptr;
    unsigned index = 0;
    while (length) {
      uint32_t cipher = word(cursor);
      append(cipher ^ rkey[index]);
      rkey[index] = cipher;
      cursor += 4;
      ++index;
      length = length > 4 ? length - 4 : 0;
    }
  }
  output.resize(original);
  return output;
}
std::shared_ptr<OfpKey> opsCredential(const unsigned char *seed) {
  auto key = std::make_shared<OfpKey>();
  key->cipher = OfpCipher::OpsBox;
  const unsigned char packed[] = {0xd1,0xb5,0xe3,0x9e,0x5e,0xea,0x04,0x9d,0x67,0x1d,0xd5,0xab,0xd2,0xaf,0xcb,0xaf};
  for (unsigned i=0;i<4;++i)
    key->opsKey[i] = static_cast<uint32_t>(packed[i*4]) | (static_cast<uint32_t>(packed[i*4+1])<<8) |
                     (static_cast<uint32_t>(packed[i*4+2])<<16) | (static_cast<uint32_t>(packed[i*4+3])<<24);
  key->mbox = opsBoxFrom(seed);
  return key;
}

Bytes mtkShuffle2(const Bytes &key, Bytes data) {
  for (size_t i=0;i<data.size();++i) {
    unsigned char tmp = static_cast<unsigned char>(key[i % key.size()] ^ data[i]);
    data[i] = nibbleSwap(tmp);
  }
  return data;
}
void mtkUnshuffle(Bytes &data) {
  constexpr unsigned char key[] = {'g','e','y','i','x','u','e'};
  for (size_t i=0;i<data.size();++i) {
    unsigned char swapped = nibbleSwap(data[i]);
    data[i] = static_cast<unsigned char>(key[i % 7] ^ swapped);
  }
}
std::wstring asciiName(const Bytes &data, size_t offset, size_t length) {
  std::wstring name;
  for (size_t i=0;i<length && data[offset+i];++i) {
    unsigned char c = data[offset+i];
    require(c >= 32 && c < 127, "Invalid MediaTek OFP name.");
    name.push_back(static_cast<wchar_t>(c));
  }
  return name;
}
std::vector<std::shared_ptr<OfpKey>> mtkKeys() {
  std::vector<std::shared_ptr<OfpKey>> keys;
  const char *sets[][3] = {
    {"67657963787565E837D226B69A495D21","F6C50203515A2CE7D8C3E1F938B7E94C","42F2D5399137E2B2813CD8ECDF2F4D72"},
    {"9E4F32639D21357D37D226B69A495D21","A3D8D358E42F5A9E931DD3917D9A3218","386935399137416B67416BECF22F519A"},
    {"892D57E92A4D8A975E3C216B7C9DE189","D26DF2D9913785B145D18C7219B89F26","516989E4A1BFC78B365C6BC57D944391"},
    {"27827963787265EF89D126B69A495A21","82C50203285A2CE7D8C3E198383CE94C","422DD5399181E223813CD8ECDF2E4D72"},
    {"3C4A618D9BF2E4279DC758CD535147C3","87B13D29709AC1BF2382276C4E8DF232","59B7A8E967265E9BCABE2469FE4A915E"},
    {"1C3288822BF824259DC852C1733127D3","E7918D22799181CF2312176C9E2DF298","3247F889A7B6DECBCA3E28693E4AAAFE"},
    {"1E4F32239D65A57D37D2266D9A775D43","A332D3C3E42F5A3E931DD991729A321D","3F2A35399A373377674155ECF28FD19A"},
    {"122D57E92A518AFF5E3C786B7C34E189","DD6DF2D9543785674522717219989FB0","12698965A132C76136CC88C5DD94EE91"},
  };
  for (const auto &set : sets) {
    auto mask = fromHex(set[0]), key = fromHex(set[1]), iv = fromHex(set[2]);
    keys.push_back(derivedAscii(mtkShuffle2(mask, key), mtkShuffle2(mask, iv)));
  }
  std::array<unsigned char,16> key{}, iv{};
  constexpr char directKey[] = "ab3f76d7989207f2";
  constexpr char directIv[] = "2bf515b3a9737835";
  for (size_t i=0;i<16;++i) { key[i]=static_cast<unsigned char>(directKey[i]); iv[i]=static_cast<unsigned char>(directIv[i]); }
  keys.push_back(aesKey(key, iv));
  return keys;
}
struct MtkTable {
  OfpLayout layout;
  std::shared_ptr<OfpKey> credential;
  std::vector<OfpPartition> partitions;
};
std::optional<MtkTable> inspectMtk(std::ifstream &input, uint64_t fileSize) {
  if (fileSize < 0x6c + 16) return {};
  auto headerCipher = readAt(input, 0, 16);
  std::shared_ptr<OfpKey> credential;
  for (const auto &candidate : mtkKeys()) {
    auto plain = decrypt(headerCipher, *candidate);
    if (plain.size()>=3 && plain[0]=='M' && plain[1]=='M' && plain[2]=='M') { credential = candidate; break; }
  }
  if (!credential) return {};
  auto footer = readAt(input, fileSize - 0x6c, 0x6c);
  mtkUnshuffle(footer);
  // The footer header uses native alignment: a 2-byte pad follows the 46-byte name.
  const uint16_t count = little16(footer, 72);
  require(count > 0 && count <= 4096, "MediaTek OFP entry count is invalid.");
  const uint64_t tableBytes = static_cast<uint64_t>(count) * 0x60;
  require(fileSize >= 0x6c + tableBytes, "MediaTek OFP table is truncated.");
  auto table = readAt(input, fileSize - 0x6c - tableBytes, static_cast<size_t>(tableBytes));
  mtkUnshuffle(table);
  MtkTable result;
  result.credential = credential;
  result.layout.pageSize = 0;
  result.layout.manifestOffset = fileSize - 0x6c - tableBytes;
  result.layout.manifestLength = tableBytes + 0x6c;
  result.layout.format = L"MediaTek OFP";
  result.layout.packageId = asciiName(footer, 60, 7);
  if (result.layout.packageId.empty()) result.layout.packageId = asciiName(footer, 67, 5);
  if (result.layout.packageId.empty()) result.layout.packageId = asciiName(footer, 0, 46);
  std::unordered_set<std::wstring> names;
  const uint64_t payloadLimit = result.layout.manifestOffset;
  for (uint16_t i=0;i<count;++i) {
    const size_t base = static_cast<size_t>(i) * 0x60;
    auto label = asciiName(table, base, 32);
    auto filename = asciiName(table, base + 56, 32);
    if (filename.empty()) filename = label;
    require(!filename.empty(), "MediaTek OFP entry name is empty.");
    const uint64_t start = little64(table, base + 32);
    const uint64_t length = little64(table, base + 40);
    const uint64_t encrypted = little64(table, base + 48);
    require(length && length <= INT64_MAX && start <= payloadLimit && length <= payloadLimit - start,
            "MediaTek OFP entry falls outside the source.");
    require(encrypted <= length && encrypted <= maxEncryptedPrefix, "MediaTek OFP encrypted length is invalid.");
    auto path = filename;
    auto folded = lower(path);
    if (!names.insert(folded).second) {
      path = label.empty() ? filename + L"_" + std::to_wstring(i) : label + L"_" + filename;
      folded = lower(path);
      require(names.insert(folded).second, "Duplicate MediaTek OFP output name.");
    }
    (void)safeName(path);
    OfpPartition entry;
    entry.name = std::move(path);
    entry.label = label;
    entry.offset = start;
    entry.size = length;
    entry.decode = encrypted ? OfpDecode::AesPrefix : OfpDecode::Raw;
    entry.encryptedBytes = encrypted;
    entry.strictHash = false;
    result.partitions.push_back(std::move(entry));
  }
  require(!result.partitions.empty(), "MediaTek OFP contains no entries.");
  return result;
}

bool manifestReadable(const Bytes &xml) {
  Bytes copy = xml;
  trimManifest(copy);
  return xmlStart(copy);
}
std::shared_ptr<OfpKey> openQcManifest(Bytes &xml, const std::string &credentialText) {
  if (manifestReadable(xml)) return {};
  if (!credentialText.empty()) {
    auto credential = parseCredential(credentialText);
    xml = decrypt(std::move(xml), *credential);
    require(manifestReadable(xml), "OFP manifest decryption failed: incorrect credential or unsupported variant.");
    return credential;
  }
  for (const auto &candidate : qcKeys()) {
    auto plain = decrypt(xml, *candidate);
    if (manifestReadable(plain)) {
      xml = std::move(plain);
      return candidate;
    }
  }
  throw std::runtime_error("Qualcomm OFP encrypted manifest detected. An authorized AES-128 key and IV are required (qc:<32 hex key>:<32 hex IV>).");
}
Bytes readOpsManifest(std::ifstream &input, const OfpLayout &layout, std::shared_ptr<OfpKey> &credential) {
  const uint64_t padded = layout.manifestLength + (0x200 - (layout.manifestLength % 0x200));
  require(layout.manifestOffset + layout.manifestLength <= layout.manifestOffset + padded, "OPS manifest bounds overflow.");
  auto blob = readAt(input, layout.manifestOffset, static_cast<size_t>(padded));
  if (manifestReadable(blob)) {
    blob.resize(static_cast<size_t>(layout.manifestLength));
    return blob;
  }
  const unsigned char seeds[][62] = {
    {0x60,0x8a,0x3f,0x2d,0x68,0x6b,0xd4,0x23,0x51,0x0c,0xd0,0x95,0xbb,0x40,0xe9,0x76,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x0a,0x00},
    {0xAA,0x69,0x82,0x9E,0x5D,0xDE,0xB1,0x3D,0x30,0xBB,0x81,0xA3,0x46,0x65,0xa3,0xe1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x0a,0x00},
    {0xC4,0x5D,0x05,0x71,0x99,0xDD,0xBB,0xEE,0x29,0xA1,0x6D,0xC7,0xAD,0xBF,0xA4,0x3F,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x0a,0x00},
  };
  for (const auto &seed : seeds) {
    auto candidate = opsCredential(seed);
    auto plain = opsDecrypt(blob, *candidate);
    if (manifestReadable(plain)) {
      plain.resize(static_cast<size_t>(layout.manifestLength));
      credential = std::move(candidate);
      return plain;
    }
  }
  throw std::runtime_error("OPS package identified. The manifest is not readable XML. Protected OPS extraction is unavailable.");
}

} // namespace

std::wstring sourceSha256(const std::filesystem::path &source, const Progress &progress) {
  std::ifstream input(source,std::ios::binary | std::ios::ate);
  require(input && input.tellg() >= 0, "Cannot read source file.");
  const auto size = static_cast<uint64_t>(input.tellg());
  input.seekg(0);
  Sha256 digest;
  digest.initialize();
  Bytes block(1024 * 1024);
  uint64_t done = 0;
  while (done < size) {
    require(!progress || progress(done), "Source hash cancelled.");
    const auto count = static_cast<size_t>(std::min<uint64_t>(block.size(), size-done));
    input.read(reinterpret_cast<char *>(block.data()),count);
    require(input && static_cast<size_t>(input.gcount()) == count, "Source read failed.");
    digest.update(std::span(block).first(count));
    done += count;
  }
  require(!progress || progress(done), "Source hash cancelled.");
  require(input.peek() == EOF && !input.bad(), "Source changed during hashing.");
  std::wstring result;
  constexpr wchar_t digits[] = L"0123456789ABCDEF";
  for (auto byte : digest.finish()) {
    result.push_back(digits[byte >> 4]);
    result.push_back(digits[byte & 15]);
  }
  return result;
}

bool isOfp(const std::filesystem::path &source) {
  auto extension=source.extension().wstring();
  std::transform(extension.begin(),extension.end(),extension.begin(),towlower);
  return extension==L".ofp";
}
bool isZipWrappedOfp(const std::filesystem::path &source) {
  if(!isOfp(source))return false;
  std::ifstream input(source,std::ios::binary);
  std::array<unsigned char,4> signature{};
  input.read(reinterpret_cast<char *>(signature.data()),4);
  return input.gcount()==4 && signature[0]=='P'&&signature[1]=='K'&&
    ((signature[2]==3&&signature[3]==4)||(signature[2]==5&&signature[3]==6));
}
bool isOps(const std::filesystem::path& source) {
  auto ext=source.extension().wstring();
  std::transform(ext.begin(),ext.end(),ext.begin(),towlower);
  return ext==L".ops";
}
OfpLayout inspectOfpLayout(const std::filesystem::path& source){
  std::ifstream input(source,std::ios::binary);
  require(static_cast<bool>(input),"Unable to open OFP source.");
  const auto fileSize = std::filesystem::file_size(source);
  if (auto trailer = findTrailer(input, fileSize)) {
    OfpLayout layout{trailer->pageSize, trailer->xmlOffset, trailer->xmlSize};
    layout.format = isOps(source) ? L"OPS" : L"Qualcomm OFP";
    if(isOps(source)){
      require(layout.pageSize==512,"Unsupported OPS trailer size.");
      const auto tail=readAt(input,fileSize-512,512);
      require(little(tail,0)==2 && little(tail,4)==1 && little(tail,24)==layout.manifestLength,
              "Unsupported OPS trailer fields.");
      for(size_t i=44;i<108 && tail[i];++i){
        auto c=tail[i];
        require((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.',
                "Invalid OPS package identifier.");
        layout.packageId.push_back(c);
      }
      require(!layout.packageId.empty() && layout.packageId.size()<64,"Invalid OPS package identifier length.");
    }
    return layout;
  }
  if(isOps(source)) throw std::runtime_error("Invalid or unsupported OPS trailer.");
  if (auto mtk = inspectMtk(input, fileSize)) return mtk->layout;
  throw std::runtime_error("This OFP variant has no supported Qualcomm trailer. MediaTek or proprietary variants require a dedicated parser.");
}
OfpPackage inspectOfpQc(const std::filesystem::path &source,const std::string &credentialText){
  std::ifstream input(source,std::ios::binary);
  require(static_cast<bool>(input),"Unable to open OFP source.");
  if(isOps(source)){
    const auto layout=inspectOfpLayout(source);
    std::shared_ptr<OfpKey> credential;
    auto manifest=readOpsManifest(input, layout, credential);
    const bool encrypted = static_cast<bool>(credential);
    return {parseManifest(std::move(manifest),{layout.pageSize,layout.manifestOffset,layout.manifestLength}, true, encrypted), std::move(credential)};
  }
  auto fileSize=std::filesystem::file_size(source);
  if (auto trailer=findTrailer(input,fileSize)) {
    auto xml=readAt(input,trailer->xmlOffset,static_cast<size_t>(trailer->xmlSize));
    const bool encrypted = !manifestReadable(xml);
    auto credential=openQcManifest(xml, credentialText);
    return {parseManifest(std::move(xml),*trailer,false,encrypted || static_cast<bool>(credential)), std::move(credential)};
  }
  if (auto mtk = inspectMtk(input, fileSize)) return {std::move(mtk->partitions), std::move(mtk->credential)};
  throw std::runtime_error("This OFP variant has no supported Qualcomm trailer. MediaTek or proprietary variants require a dedicated parser.");
}
void readOfpPartition(const std::filesystem::path &source,const OfpPartition &partition,
                      const std::shared_ptr<const OfpKey> &credential,
                      const std::function<bool(std::span<const unsigned char>)> &consume) {
  std::ifstream input(source,std::ios::binary);
  require(static_cast<bool>(input),"Unable to reopen OFP source.");
  Sha256 outputHash, storedHash, outputPad, storedPad;
  outputHash.initialize(); storedHash.initialize(); outputPad.initialize(); storedPad.initialize();
  Bytes outputPrefix, storedPrefix;
  uint64_t done = 0;
  auto note = [&](const Bytes &plain, const Bytes &raw) {
    outputHash.update(plain); storedHash.update(raw);
    outputPad.update(plain); storedPad.update(raw);
    auto keep = [&](Bytes &prefix, const Bytes &bytes) {
      if (prefix.size()>=0x40000) return;
      const auto take = std::min(bytes.size(), size_t(0x40000)-prefix.size());
      prefix.insert(prefix.end(), bytes.begin(), bytes.begin()+static_cast<std::ptrdiff_t>(take));
    };
    keep(outputPrefix, plain); keep(storedPrefix, raw);
  };
  auto emit = [&](const Bytes &plain, const Bytes &raw) {
    note(plain, raw);
    done += plain.size();
    return consume(plain);
  };
  auto finishPad = [&](Sha256 &hash, uint64_t size) {
    if (!partition.hashPage || size % partition.hashPage == 0) return hash.finish();
    Bytes zeros(static_cast<size_t>(partition.hashPage - (size % partition.hashPage)), 0);
    hash.update(zeros);
    return hash.finish();
  };
  auto verified = [&]() {
    if (partition.strictHash) return partition.hasSha256 && outputHash.finish()==partition.sha256;
    if (!partition.hasSha256 && !partition.hasMd5) return true;
    const auto exact = outputHash.finish();
    const auto padded = finishPad(outputPad, partition.size);
    const auto rawExact = storedHash.finish();
    const auto rawPadded = finishPad(storedPad, partition.size);
    if (partition.hasSha256 && (exact==partition.sha256 || padded==partition.sha256 ||
        rawExact==partition.sha256 || rawPadded==partition.sha256)) return true;
    if (partition.hasMd5 && md5Digest(outputPrefix)==partition.md5) return true;
    return false;
  };
  if (partition.decode==OfpDecode::Raw) {
    while (done<partition.size) {
      auto bytes=readAt(input,partition.offset+done,static_cast<size_t>(std::min<uint64_t>(1024*1024,partition.size-done)));
      if (!emit(bytes, bytes)) return;
    }
    require(verified(),
            "OFP full-entry SHA-256 mismatch. Incorrect credential, unsupported offset variant or damaged source; output is not committed.");
    return;
  }
  require(static_cast<bool>(credential),"OFP encrypted entry requires its authorized credential.");
  auto emitDecoded = [&](Bytes &rawPending, const Bytes &plain) {
    if (plain.empty())
      return true;
    require(rawPending.size() >= plain.size(), "OFP decrypted entry length mismatch.");
    Bytes rawOut(rawPending.begin(), rawPending.begin() + static_cast<std::ptrdiff_t>(plain.size()));
    rawPending.erase(rawPending.begin(), rawPending.begin() + static_cast<std::ptrdiff_t>(plain.size()));
    return emit(plain, rawOut);
  };
  if (partition.decode==OfpDecode::OpsFull) {
    require(credential->cipher==OfpCipher::OpsBox, "OPS encrypted entry requires the OPS credential.");
    OpsReader reader(*credential);
    Bytes rawPending;
    uint64_t consumed = 0;
    while (consumed < partition.size) {
      const auto amount = static_cast<size_t>(std::min<uint64_t>(1024 * 1024, partition.size - consumed));
      auto raw = readAt(input, partition.offset + consumed, amount);
      consumed += amount;
      rawPending.insert(rawPending.end(), raw.begin(), raw.end());
      if (!emitDecoded(rawPending, reader.push(std::move(raw), consumed == partition.size)))
        return;
    }
    require(rawPending.empty(), "OFP decrypted entry length mismatch.");
  } else {
    require(credential->cipher==OfpCipher::AesCfb, "OFP encrypted entry requires its authorized credential.");
    const uint64_t span = partition.decode==OfpDecode::AesFull ? partition.size : std::min(partition.size, partition.encryptedBytes);
    if (span) {
      AesCfbReader reader(*credential);
      Bytes rawPending;
      uint64_t consumed = 0;
      while (consumed < span) {
        const auto amount = static_cast<size_t>(std::min<uint64_t>(1024 * 1024, span - consumed));
        auto raw = readAt(input, partition.offset + consumed, amount);
        consumed += amount;
        rawPending.insert(rawPending.end(), raw.begin(), raw.end());
        if (!emitDecoded(rawPending, reader.push(std::move(raw), consumed == span)))
          return;
      }
      require(rawPending.empty(), "OFP decrypted entry length mismatch.");
    }
    while (done<partition.size) {
      auto bytes=readAt(input,partition.offset+done,static_cast<size_t>(std::min<uint64_t>(1024*1024,partition.size-done)));
      if (!emit(bytes, bytes)) return;
    }
  }
  require(done==partition.size, "OFP decrypted entry length mismatch.");
  require(verified(),
          "OFP full-entry SHA-256 mismatch. Incorrect credential, unsupported offset variant or damaged source; output is not committed.");
}
} // namespace unpacker
