#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#include "queue_store.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <span>
#include <cstring>
#include <limits>

namespace downloader {
namespace fs=std::filesystem;
namespace {
constexpr uint32_t magic=0x31514450,maxJobs=1000,maxChars=32768;
constexpr size_t maxQueueBytes=16*1024*1024;
struct SecretBytes {
    std::vector<unsigned char> data;
    ~SecretBytes(){if(!data.empty())SecureZeroMemory(data.data(),data.size());}
};
template<class T>void append(std::vector<unsigned char>& bytes,T value){
    auto start=bytes.size();bytes.resize(start+sizeof(T));std::memcpy(bytes.data()+start,&value,sizeof(T));
}
void appendString(std::vector<unsigned char>& bytes,const std::wstring& value){
    if(bytes.size()>maxQueueBytes||value.size()>maxChars||value.find(L'\0')!=value.npos||value.size()*sizeof(wchar_t)>maxQueueBytes-bytes.size())
        throw std::runtime_error("Queue entry is too large.");
    append(bytes,static_cast<uint32_t>(value.size()));
    auto start=bytes.size();bytes.resize(start+value.size()*sizeof(wchar_t));
    if(!value.empty())std::memcpy(bytes.data()+start,value.data(),value.size()*sizeof(wchar_t));
}
class Reader {
    std::span<const unsigned char> bytes;
public:
    explicit Reader(std::span<const unsigned char> value):bytes(value){}
    template<class T>T read(){
        if(bytes.size()<sizeof(T))throw std::runtime_error("Truncated download queue.");
        T value;std::memcpy(&value,bytes.data(),sizeof(T));bytes=bytes.subspan(sizeof(T));return value;
    }
    std::wstring string(){
        uint32_t length=read<uint32_t>();
        if(length>maxChars||length>bytes.size()/sizeof(wchar_t))throw std::runtime_error("Invalid queue string.");
        std::wstring value(length,L'\0');
        if(length)std::memcpy(value.data(),bytes.data(),length*sizeof(wchar_t));
        bytes=bytes.subspan(length*sizeof(wchar_t));
        if(value.find(L'\0')!=value.npos)throw std::runtime_error("Embedded null in queue value.");
        return value;
    }
    bool empty()const{return bytes.empty();}
};
struct ProtectedBuffer {
    DATA_BLOB blob{};
    ~ProtectedBuffer(){if(blob.pbData){SecureZeroMemory(blob.pbData,blob.cbData);LocalFree(blob.pbData);}}
};
bool ordinaryPartial(const Task& task){
    if(!task.ownsPartial||task.partial.empty()||!task.partial.is_absolute()||!task.destination.is_absolute())return false;
    const auto parent=task.partial.parent_path().lexically_normal().wstring(),destination=task.destination.parent_path().lexically_normal().wstring();
    if(CompareStringOrdinal(parent.c_str(),-1,destination.c_str(),-1,TRUE)!=CSTR_EQUAL)return false;
    auto filename=task.partial.filename().wstring();
    if(!filename.starts_with(L".phoneway-download-")||!filename.ends_with(L".part"))return false;
    auto parentAttributes=GetFileAttributesW(task.partial.parent_path().c_str());
    if(parentAttributes==INVALID_FILE_ATTRIBUTES||(parentAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!(parentAttributes&FILE_ATTRIBUTE_DIRECTORY))return false;
    auto attributes=GetFileAttributesW(task.partial.c_str());
    if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return false;
    std::error_code err;
    auto length=fs::file_size(task.partial,err);
    return !err&&length==task.received&&task.received>0&&!task.etag.empty()&&!task.effectiveUrl.empty();
}
void validate(Task& task){
    parseUrl(task.url);
    if(task.destination.empty()||!task.destination.is_absolute()||!validHash(task.expectedHash)||
       task.connections<1||task.connections>4||task.limitBytesPerSecond>1073741824ull)
        throw std::runtime_error("Invalid queued transfer settings.");
    if(!ordinaryPartial(task)){
        // Never delete a file whose restored ownership or size cannot be verified.
        task.ownsPartial=false;task.partial.clear();task.received=0;task.etag.clear();task.effectiveUrl.clear();
    }
}
void atomicWrite(const fs::path& path,const DATA_BLOB& data){
    if(!path.parent_path().empty())fs::create_directories(path.parent_path());
    auto temp=path;temp+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
    HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("Unable to create protected queue.");
    DWORD written=0;bool ok=WriteFile(file,data.pbData,data.cbData,&written,nullptr)&&written==data.cbData&&FlushFileBuffers(file);
    CloseHandle(file);
    if(ok)ok=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    if(!ok){DeleteFileW(temp.c_str());throw std::runtime_error("Unable to save protected queue.");}
}
}
void saveQueue(const fs::path& path,const std::vector<QueueRecord>& records){
    if(records.size()>maxJobs)throw std::runtime_error("Download queue exceeds its 1,000-job storage limit.");
    SecretBytes plain;auto& bytes=plain.data;
    append(bytes,magic);append(bytes,static_cast<uint32_t>(records.size()));
    for(const auto& record:records){
        Task task=record.task;
        task.destination=fs::absolute(task.destination).lexically_normal();
        if(task.ownsPartial)task.partial=fs::absolute(task.partial).lexically_normal();
        // Active workers can be ahead of the snapshot; the loader validates size.
        appendString(bytes,task.url);appendString(bytes,task.destination.wstring());appendString(bytes,task.expectedHash);
        appendString(bytes,task.partial.wstring());appendString(bytes,task.etag);appendString(bytes,task.effectiveUrl);
        append(bytes,task.received);append(bytes,task.limitBytesPerSecond);append(bytes,static_cast<uint32_t>(task.connections));
        append(bytes,static_cast<uint8_t>(task.ownsPartial));append(bytes,record.dueUnixMilliseconds);
        if(bytes.size()>maxQueueBytes)throw std::runtime_error("Protected queue exceeds its storage limit.");
    }
    DATA_BLOB input{static_cast<DWORD>(bytes.size()),bytes.data()};
    ProtectedBuffer encrypted;
    if(!CryptProtectData(&input,L"Phoneway Download Manager Queue",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&encrypted.blob))
        throw std::runtime_error("Unable to protect download queue for the current Windows user.");
    atomicWrite(path,encrypted.blob);
}
std::vector<QueueRecord> loadQueue(const fs::path& path){
    if(!fs::exists(path))return {};
    const auto size=fs::file_size(path);
    if(!size||size>maxQueueBytes+65536)throw std::runtime_error("Protected download queue exceeds its limit.");
    SecretBytes encrypted;encrypted.data.resize(static_cast<size_t>(size));
    std::ifstream source(path,std::ios::binary);
    if(!source.read(reinterpret_cast<char*>(encrypted.data.data()),static_cast<std::streamsize>(size)))
        throw std::runtime_error("Unable to read protected download queue.");
    DATA_BLOB input{static_cast<DWORD>(size),encrypted.data.data()};
    ProtectedBuffer plain;
    if(!CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.blob))
        throw std::runtime_error("Unable to authenticate or decrypt the download queue.");
    if(plain.blob.cbData>maxQueueBytes)throw std::runtime_error("Download queue exceeds its decoded size limit.");
    Reader reader({plain.blob.pbData,plain.blob.cbData});
    if(reader.read<uint32_t>()!=magic)throw std::runtime_error("Unrecognized download queue.");
    auto count=reader.read<uint32_t>();
    if(count>maxJobs)throw std::runtime_error("Too many stored download jobs.");
    std::vector<QueueRecord> result;
    for(uint32_t i=0;i<count;++i){
        QueueRecord record;auto& task=record.task;
        task.url=reader.string();task.destination=reader.string();task.expectedHash=reader.string();
        task.partial=reader.string();task.etag=reader.string();task.effectiveUrl=reader.string();
        task.received=reader.read<uint64_t>();task.limitBytesPerSecond=reader.read<uint64_t>();task.connections=reader.read<uint32_t>();
        auto owns=reader.read<uint8_t>();if(owns>1)throw std::runtime_error("Invalid queue ownership state.");
        task.ownsPartial=owns!=0;record.dueUnixMilliseconds=reader.read<uint64_t>();
        validate(task);
        result.push_back(std::move(record));
    }
    if(!reader.empty())throw std::runtime_error("Unexpected download queue data.");
    return result;
}
}
