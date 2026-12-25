#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <bzlib.h>
#define LZMA_API_STATIC
#include <lzma.h>
#include "payload_image.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_set>

namespace unpacker {
namespace {
using Bytes=std::vector<unsigned char>;
using View=std::span<const unsigned char>;
constexpr uint64_t maxManifest=64ull*1024*1024,maxOperation=64ull*1024*1024;
constexpr size_t maxOperations=200000;
class Hash {
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    Bytes object;
public:
    Hash(){
        if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)
            throw std::runtime_error("SHA-256 provider unavailable.");
        DWORD length=0,written=0;
        if(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&length),sizeof(length),&written,0)<0){
            BCryptCloseAlgorithmProvider(algorithm,0);throw std::runtime_error("Unable to initialize SHA-256.");
        }
        try{object.resize(length);}catch(...){BCryptCloseAlgorithmProvider(algorithm,0);throw;}
        if(BCryptCreateHash(algorithm,&hash,object.data(),length,nullptr,0,0)<0){
            BCryptCloseAlgorithmProvider(algorithm,0);throw std::runtime_error("Unable to create SHA-256.");
        }
    }
    ~Hash(){BCryptDestroyHash(hash);BCryptCloseAlgorithmProvider(algorithm,0);}
    Hash(const Hash&)=delete;
    void update(View data){
        if(data.size()>ULONG_MAX||BCryptHashData(hash,const_cast<PUCHAR>(data.data()),static_cast<ULONG>(data.size()),0)<0)
            throw std::runtime_error("Payload SHA-256 update failed.");
    }
    Bytes final(){
        Bytes result(32);
        if(BCryptFinishHash(hash,result.data(),32,0)<0)throw std::runtime_error("Payload SHA-256 failed.");
        return result;
    }
};
uint64_t big(View bytes,size_t offset,size_t size){
    if(offset>bytes.size()||size>bytes.size()-offset||size>8)throw std::runtime_error("Truncated OTA payload header.");
    uint64_t result=0;for(size_t i=0;i<size;++i)result=(result<<8)|bytes[offset+i];return result;
}
Bytes readAt(std::ifstream& source,uint64_t offset,size_t size){
    if(offset>INT64_MAX)throw std::runtime_error("Payload file offset exceeds supported range.");
    source.clear();source.seekg(static_cast<std::streamoff>(offset));
    Bytes result(size);
    if(size&&!source.read(reinterpret_cast<char*>(result.data()),static_cast<std::streamsize>(size)))
        throw std::runtime_error("Truncated OTA payload.");
    return result;
}
struct Field {uint32_t number=0,wire=0;uint64_t value=0;View bytes;};
class ProtoReader {
    View remaining;
    uint64_t varint(){
        uint64_t value=0;
        for(unsigned shift=0;shift<64;shift+=7){
            if(remaining.empty())throw std::runtime_error("Truncated OTA manifest varint.");
            unsigned byte=remaining.front();remaining=remaining.subspan(1);
            if(shift==63&&byte>1)throw std::runtime_error("OTA manifest integer overflow.");
            value|=static_cast<uint64_t>(byte&127)<<shift;
            if(!(byte&128))return value;
        }
        throw std::runtime_error("Invalid OTA manifest integer.");
    }
public:
    explicit ProtoReader(View bytes):remaining(bytes){}
    bool next(Field& field){
        if(remaining.empty())return false;
        auto key=varint();field={};
        if(!(key>>3)||(key>>3)>0x1fffffff)throw std::runtime_error("Invalid OTA manifest field.");
        field.number=static_cast<uint32_t>(key>>3);field.wire=static_cast<uint32_t>(key&7);
        if(field.wire==0){field.value=varint();return true;}
        uint64_t size=field.wire==2?varint():field.wire==1?8:field.wire==5?4:UINT64_MAX;
        if(size>remaining.size())throw std::runtime_error("Unsupported or truncated OTA manifest field.");
        field.bytes=remaining.first(static_cast<size_t>(size));remaining=remaining.subspan(static_cast<size_t>(size));
        return true;
    }
};
uint64_t scalar(const Field& field){
    if(field.wire!=0)throw std::runtime_error("Invalid numeric OTA manifest field.");
    return field.value;
}
View blob(const Field& field){
    if(field.wire!=2)throw std::runtime_error("Invalid binary OTA manifest field.");
    return field.bytes;
}
Bytes hashField(const Field& field){
    auto result=blob(field);
    if(result.size()!=32)throw std::runtime_error("OTA payload requires a 32-byte SHA-256.");
    return Bytes(result.begin(),result.end());
}
struct Extent{uint64_t start,count;};
Extent readExtent(View bytes){
    ProtoReader reader(bytes);Field field;std::optional<uint64_t> start,count;
    while(reader.next(field)){
        if(field.number==1){if(start)throw std::runtime_error("Duplicate extent start.");start=scalar(field);}
        if(field.number==2){if(count)throw std::runtime_error("Duplicate extent count.");count=scalar(field);}
    }
    if(!start||!count||!*count)throw std::runtime_error("Invalid OTA destination extent.");
    return {*start,*count};
}
struct ParsedOperation{PayloadOperation operation;std::vector<Extent> extents;};
ParsedOperation readOperation(View bytes,uint32_t blockSize,bool& sourceDependent){
    ProtoReader reader(bytes);Field field;std::optional<uint64_t> type,offset,length,dstSize;
    ParsedOperation parsed;
    while(reader.next(field)){
        switch(field.number){
        case 1:type=scalar(field);break;
        case 2:offset=scalar(field);break;
        case 3:length=scalar(field);break;
        case 4:sourceDependent=true;break;
        case 5:if(scalar(field))sourceDependent=true;break;
        case 9:if(!blob(field).empty())sourceDependent=true;break;
        case 6:
            if(parsed.extents.size()>=maxOperations)throw std::runtime_error("OTA operation has too many extents.");
            parsed.extents.push_back(readExtent(blob(field)));break;
        case 7:dstSize=scalar(field);break;
        case 8:if(!blob(field).empty())parsed.operation.hash=hashField(field);break;
        }
    }
    if(!type||(*type!=0&&*type!=1&&*type!=6&&*type!=8))throw std::runtime_error("Unsupported OTA operation. Full REPLACE, BZIP2, XZ and ZERO operations only.");
    if(parsed.extents.empty())throw std::runtime_error("OTA operation has no destination extent.");
    uint64_t size=0;
    for(auto extent:parsed.extents){
        if(extent.count>maxOperation/blockSize||extent.count*blockSize>maxOperation-size)
            throw std::runtime_error("OTA operation exceeds the 64 MiB block limit.");
        size+=extent.count*blockSize;
    }
    if(dstSize&&*dstSize!=size)throw std::runtime_error("OTA destination length mismatch.");
    parsed.operation.type=static_cast<uint32_t>(*type);
    parsed.operation.dataOffset=offset.value_or(0);parsed.operation.dataLength=length.value_or(0);
    parsed.operation.outputLength=size;
    if(*type==6){
        if(parsed.operation.dataLength||!parsed.operation.hash.empty())throw std::runtime_error("Invalid OTA ZERO operation.");
    }else if(!offset||!length||!*length||*length>maxOperation||parsed.operation.hash.size()!=32)
        throw std::runtime_error("OTA operation requires bounded data and SHA-256.");
    return parsed;
}
std::wstring safePartition(View name){
    if(name.empty()||name.size()>64)throw std::runtime_error("Invalid OTA partition name.");
    std::wstring result;
    for(auto c:name){
        if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))
            throw std::runtime_error("Unsafe OTA partition name.");
        result+=static_cast<wchar_t>(c);
    }
    return result+L".img";
}
PayloadPartition readPartition(View bytes,uint32_t blockSize,uint64_t dataStart,uint64_t dataLength,size_t& operationCount){
    ProtoReader reader(bytes);Field field;PayloadPartition partition;
    partition.blockSize=blockSize;partition.dataStart=dataStart;
    bool sourceDependent=false,hasInfo=false;uint64_t nextBlock=0;
    while(reader.next(field)){
        if(field.number==1)partition.name=safePartition(blob(field));
        if(field.number==6&&!blob(field).empty())sourceDependent=true;
        if(field.number==7){
            ProtoReader info(blob(field));Field entry;std::optional<uint64_t> size;
            while(info.next(entry)){
                if(entry.number==1)size=scalar(entry);
                if(entry.number==2)partition.hash=hashField(entry);
            }
            if(!size||!*size||*size>INT64_MAX||partition.hash.size()!=32)throw std::runtime_error("OTA partition requires a valid size and SHA-256.");
            partition.size=*size;hasInfo=true;
        }
        if(field.number==8){
            if(++operationCount>maxOperations)throw std::runtime_error("OTA manifest has too many operations.");
            auto parsed=readOperation(blob(field),blockSize,sourceDependent);
            for(auto extent:parsed.extents){
                if(extent.start!=nextBlock||extent.count>UINT64_MAX-nextBlock)
                    throw std::runtime_error("Only contiguous ordered full OTA destination extents are supported.");
                nextBlock+=extent.count;
            }
            const auto& op=parsed.operation;
            if(op.dataOffset>dataLength||op.dataLength>dataLength-op.dataOffset)
                throw std::runtime_error("OTA operation data lies outside the payload.");
            partition.operations.push_back(std::move(parsed.operation));
        }
    }
    if(sourceDependent)throw std::runtime_error("Delta OTA payloads require a verified original partition and patch engine.");
    if(partition.name.empty()||!hasInfo||partition.operations.empty()||
       nextBlock>static_cast<uint64_t>(INT64_MAX)/blockSize||nextBlock*blockSize!=partition.size)
        throw std::runtime_error("OTA operations do not cover the complete partition.");
    return partition;
}

}
bool isAndroidPayload(const std::filesystem::path& source){
    std::ifstream input(source,std::ios::binary);
    std::array<char,4> magic{};
    return bool(input.read(magic.data(),magic.size()))&&std::string_view(magic.data(),4)=="CrAU";
}
std::vector<PayloadPartition> inspectPayload(const std::filesystem::path& source){
    auto size=std::filesystem::file_size(source);std::ifstream input(source,std::ios::binary);
    auto header=readAt(input,0,24);
    if(std::string_view(reinterpret_cast<const char*>(header.data()),4)!="CrAU"||big(header,4,8)!=2)
        throw std::runtime_error("Only Android OTA payload major version 2 is supported.");
    uint64_t manifestSize=big(header,12,8),signatureSize=big(header,20,4);
    if(!manifestSize||manifestSize>maxManifest||size<24||manifestSize>size-24||signatureSize>size-24-manifestSize)
        throw std::runtime_error("Invalid OTA payload manifest or signature size.");
    uint64_t dataStart=24+manifestSize+signatureSize,dataLength=size-dataStart;
    auto manifest=readAt(input,24,static_cast<size_t>(manifestSize));
    ProtoReader reader(manifest);Field field;uint64_t blockSize=4096,minorVersion=0;std::optional<uint64_t> signatureOffset,signatureLength;
    std::vector<View> partitions;
    while(reader.next(field)){
        switch(field.number){
        case 3:blockSize=scalar(field);break;
        case 4:signatureOffset=scalar(field);break;
        case 5:signatureLength=scalar(field);break;
        case 12:minorVersion=scalar(field);break;
        case 13:
            if(partitions.size()>=256)throw std::runtime_error("Too many OTA partitions.");
            partitions.push_back(blob(field));break;
        }
    }
    if(minorVersion!=0)throw std::runtime_error("Delta OTA payloads are unsupported; use a full OTA payload.");
    if(blockSize<512||blockSize>65536||(blockSize&(blockSize-1))||partitions.empty())
        throw std::runtime_error("Invalid OTA payload block size or partition list.");
    if(signatureOffset||signatureLength){
        if(!signatureOffset||!signatureLength||*signatureOffset>dataLength||*signatureLength>dataLength-*signatureOffset)
            throw std::runtime_error("Invalid OTA payload signature range.");
        dataLength=*signatureOffset;
    }
    std::vector<PayloadPartition> result;std::unordered_set<std::wstring> names;size_t operationCount=0;
    for(auto partition:partitions){
        auto value=readPartition(partition,static_cast<uint32_t>(blockSize),dataStart,dataLength,operationCount);
        auto folded=value.name;std::transform(folded.begin(),folded.end(),folded.begin(),towlower);
        if(!names.insert(folded).second)throw std::runtime_error("Duplicate OTA partition name.");
        result.push_back(std::move(value));
    }
    return result;
}
void readPayloadPartition(const std::filesystem::path& source,const PayloadPartition& partition,
    const std::function<bool(View)>& consume){
    std::ifstream input(source,std::ios::binary);Hash partitionHash;uint64_t total=0;
    std::array<unsigned char,65536> buffer{};
    for(const auto& operation:partition.operations){
        uint64_t written=0;
        auto output=[&](View bytes){
            if(bytes.size()>operation.outputLength-written)throw std::runtime_error("OTA operation expands beyond its destination extent.");
            partitionHash.update(bytes);
            written+=bytes.size();total+=bytes.size();
            return consume(bytes);
        };
        if(operation.type==6){
            buffer.fill(0);
            while(written<operation.outputLength){
                auto amount=static_cast<size_t>(std::min<uint64_t>(buffer.size(),operation.outputLength-written));
                if(!output(View(buffer.data(),amount)))return;
            }
            continue;
        }
        auto bytes=readAt(input,partition.dataStart+operation.dataOffset,static_cast<size_t>(operation.dataLength));
        Hash operationHash;operationHash.update(bytes);
        if(operationHash.final()!=operation.hash)throw std::runtime_error("OTA operation SHA-256 mismatch.");
        if(operation.type==0){
            for(size_t offset=0;offset<bytes.size();){
                auto amount=std::min<size_t>(buffer.size(),bytes.size()-offset);
                if(!output(View(bytes.data()+offset,amount)))return;
                offset+=amount;
            }
        } else if(operation.type==1){
            bz_stream stream{};
            if(BZ2_bzDecompressInit(&stream,0,0)!=BZ_OK)throw std::runtime_error("Unable to initialize OTA BZIP2.");
            struct Cleanup{bz_stream* stream;~Cleanup(){BZ2_bzDecompressEnd(stream);}} cleanup{&stream};
            stream.next_in=reinterpret_cast<char*>(bytes.data());stream.avail_in=static_cast<unsigned>(bytes.size());
            while(true){
                auto before=stream.avail_in;
                stream.next_out=reinterpret_cast<char*>(buffer.data());stream.avail_out=static_cast<unsigned>(buffer.size());
                int status=BZ2_bzDecompress(&stream);
                auto produced=buffer.size()-stream.avail_out;
                if((status!=BZ_OK&&status!=BZ_STREAM_END)||(!produced&&before==stream.avail_in&&status!=BZ_STREAM_END))
                    throw std::runtime_error("Invalid OTA BZIP2 operation.");
                if(produced&&!output(View(buffer.data(),produced)))return;
                if(status==BZ_STREAM_END){
                    if(stream.avail_in)throw std::runtime_error("Unexpected data after OTA BZIP2 stream.");
                    break;
                }
            }
        } else {
            lzma_stream stream=LZMA_STREAM_INIT;
            if(lzma_stream_decoder(&stream,128ull*1024*1024,0)!=LZMA_OK)throw std::runtime_error("Unable to initialize bounded OTA XZ decoder.");
            struct Cleanup{lzma_stream* stream;~Cleanup(){lzma_end(stream);}} cleanup{&stream};
            stream.next_in=bytes.data();stream.avail_in=bytes.size();
            while(true){
                auto before=stream.avail_in;
                stream.next_out=buffer.data();stream.avail_out=buffer.size();
                auto status=lzma_code(&stream,LZMA_FINISH);
                auto produced=buffer.size()-stream.avail_out;
                if((status!=LZMA_OK&&status!=LZMA_STREAM_END)||(!produced&&before==stream.avail_in&&status!=LZMA_STREAM_END))
                    throw std::runtime_error("Invalid OTA XZ operation or decoder memory limit exceeded.");
                if(produced&&!output(View(buffer.data(),produced)))return;
                if(status==LZMA_STREAM_END){
                    if(stream.avail_in)throw std::runtime_error("Unexpected data after OTA XZ stream.");
                    break;
                }
            }
        }
        if(operation.outputLength-written>=partition.blockSize)throw std::runtime_error("OTA operation ended before its destination extent.");
        if(written<operation.outputLength){
            buffer.fill(0);
            if(!output(View(buffer.data(),static_cast<size_t>(operation.outputLength-written))))return;
        }
    }
    if(total!=partition.size||partitionHash.final()!=partition.hash)
        throw std::runtime_error("OTA reconstructed partition SHA-256 mismatch.");
}
}
