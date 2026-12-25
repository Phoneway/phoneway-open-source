#include "archive_engine.h"
#include <archive.h>
#include <archive_entry.h>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace unpacker;
int passed = 0, failed = 0;
void check(const char *id, bool status) {
    std::cout << id << (status ? " PASS\n" : " FAIL\n");
    status ? ++passed : ++failed;
}
void expectError(const char *id, const auto &operation) {
    bool error = false;
    try {
        operation();
    } catch (const std::exception &) {
        error = true;
    }
    check(id, error);
}
void verify(archive *handle, int result) {
    if (result != ARCHIVE_OK)
        throw std::runtime_error(archive_error_string(handle));
}
void fixture(const fs::path &path, const std::vector<std::pair<std::string, std::string>> &files,
             bool tar = false, bool encrypt = false, bool stored = false, bool aes = false) {
    archive *writer = archive_write_new();
    try {
        verify(writer,
               tar ? archive_write_set_format_pax_restricted(writer) : archive_write_set_format_zip(writer));
        if (stored)
            verify(writer, archive_write_set_options(writer, "zip:compression=store"));
        if (encrypt) {
            verify(writer, archive_write_set_options(writer, aes ? "zip:encryption=aes256"
                                                                 : "zip:encryption=traditional"));
            verify(writer, archive_write_set_passphrase(writer, "phoneway-test"));
        }
        verify(writer, archive_write_open_filename_w(writer, path.c_str()));
        for (const auto &[name, data] : files) {
            archive_entry *entry = archive_entry_new();
            archive_entry_set_pathname(entry, name.c_str());
            archive_entry_set_filetype(entry, AE_IFREG);
            archive_entry_set_perm(entry, 0644);
            archive_entry_set_size(entry, data.size());
            verify(writer, archive_write_header(writer, entry));
            if (archive_write_data(writer, data.data(), data.size()) != static_cast<la_ssize_t>(data.size()))
                throw std::runtime_error("Fixture write failed");
            archive_entry_free(entry);
        }
        verify(writer, archive_write_close(writer));
        archive_write_free(writer);
    } catch (...) {
        archive_write_free(writer);
        throw;
    }
}
std::string read(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
int main(int argc, char** argv) {
    try {
        if(argc==4 && std::string_view(argv[1])=="--field-refusal"){
            const fs::path source=argv[2],output=argv[3];
            if(!fs::is_directory(output)||!fs::is_empty(output))return 2;
            const bool ops=source.extension()==".ops";
            if(!ops && source.extension()!=".ofp")return 2;
            const auto before=fs::last_write_time(source);
            const auto size=fs::file_size(source);
            std::string reason;
            try {
                extract(source,output,{0},{},{});
            } catch(const std::runtime_error& error){reason=error.what();}
            const bool blocked=reason.find(ops?"manifest is not readable XML":"encrypted manifest detected")!=std::string::npos;
            check(ops?"FU-FIELD-11 OPS extraction rejected before writes":"FU-FIELD-10 OFP extraction rejected before writes",
                  blocked&&fs::is_empty(output)&&size==fs::file_size(source)&&before==fs::last_write_time(source));
            return failed?1:0;
        }
        if(argc!=1)return 2;
        const auto root = fs::current_path() / "archive_test_artifacts";
        fs::create_directories(root);
        const auto zip = root / "source.zip", tar = root / "source.tar", gz = root / "source.txt.gz",
                   unsafe = root / "unsafe.zip", locked = root / "locked.zip";
        const auto output = root / "output";
        fs::create_directories(output);
        for (const auto &name :
             {L"hello.txt", L"second.bin", L"tar.txt", L"source.txt", L"locked.txt", L"large.txt"})
            fs::remove(output / name);
        fixture(zip, {{"folder/hello.txt", "Hello Phoneway"}, {"second.bin", std::string("\0\1\2", 3)}});
        auto before = read(zip);
        auto entries = list(zip);
        check("FU-01 ZIP list",
              entries.size() == 2 && entries[0].name == L"folder/hello.txt" && entries[0].size == 14);
        check("FM-01 archive files expose no invented source offset",!entries[0].partition&&!entries[0].sourceOffset&&!entries[1].sourceOffset);
        auto data = preview(zip, 0);
        check("FU-02 preview", std::string(data.begin(), data.end()) == "Hello Phoneway");
        uint64_t progress = 0;
        bool committedEvent=false;
        ExtractOptions observed;
        observed.entryComplete=[&](std::wstring_view name,bool directory){
            committedEvent=name==L"folder/hello.txt"&&!directory&&read(output/"hello.txt")=="Hello Phoneway";
        };
        check("FU-03 selected extraction", extract(zip, output, {0}, {},
                                                   [&](uint64_t n) {
                                                       progress = n;
                                                       return true;
                                                   },observed) == 1 &&
                                               read(output / "hello.txt") == "Hello Phoneway" &&
                                               !fs::exists(output / "second.bin"));
        check("FM-04 output completion event occurs after exact file commit",committedEvent);
        bool refusedEvent=false;
        observed.entryComplete=[&](std::wstring_view,bool){refusedEvent=true;};
        try{extract(zip,output,{1},{},[](uint64_t){return false;},observed);}catch(const std::exception&){}
        check("FM-05 cancelled output does not emit successful completion",!refusedEvent&&!fs::exists(output/"second.bin"));
        check("FU-04 actual progress", progress == 14);
        check("FU-05 original preserved", before == read(zip));
        expectError("FU-06 no overwrite", [&] { extract(zip, output, {0}, {}, {}); });
        fs::remove(output / "hello.txt");
        check("FU-07 extract all", extract(zip, output, {0, 1}, {}, {}) == 2 &&
                                       read(output / "second.bin") == std::string("\0\1\2", 3));
        fixture(tar, {{"tar.txt", "TAR reference"}}, true);
        check("FU-08 TAR", list(tar).size() == 1 && extract(tar, output, {0}, {}, {}) == 1 &&
                               read(output / "tar.txt") == "TAR reference");
        gzFile stream = gzopen(gz.string().c_str(), "wb");
        if (!stream)
            throw std::runtime_error("Cannot create gzip fixture");
        gzwrite(stream, "GZIP reference", 14);
        gzclose(stream);
        check("FU-09 GZIP", list(gz).size() == 1 && extract(gz, output, {0}, {}, {}) == 1 &&
                                read(output / "source.txt") == "GZIP reference");
        fixture(unsafe, {{"../escape.txt", "unsafe"}});
        expectError("FU-10 traversal", [&] { extract(unsafe, output, {0}, {}, {}); });
        check("FU-11 no escaped file", !fs::exists(root / "escape.txt"));
        for (const auto &name :
             {L"C:/evil", L"a/../evil", L"\\server\\evil", L"CON.txt", L"file:stream", L"trailing. "})
            expectError("FU-12 unsafe path", [&] { safeName(name); });
        auto corrupt = root / "bad.zip";
        std::ofstream(corrupt, std::ios::binary) << "not an archive";
        expectError("FU-13 invalid archive", [&] { list(corrupt); });
        expectError("FU-14 destination missing", [&] { extract(zip, root / "nonexistent", {0}, {}, {}); });
        expectError("FU-15 invalid selection", [&] { extract(zip, output, {999}, {}, {}); });
        fs::remove(output / "hello.txt");
        expectError("FU-16 cancel", [&] { extract(zip, output, {0}, {}, [](uint64_t) { return false; }); });
        check("FU-17 no cancelled payload", !fs::exists(output / "hello.txt"));
        fixture(locked, {{"locked.txt", "secret fixture"}}, false, true);
        expectError("FU-18 wrong password", [&] { extract(locked, output, {0}, "wrong", {}); });
        check("FU-19 password extraction", extract(locked, output, {0}, "phoneway-test", {}) == 1 &&
                                               read(output / "locked.txt") == "secret fixture");
        const auto large = root / "large.txt.gz";
        stream = gzopen(large.string().c_str(), "wb");
        if (!stream)
            throw std::runtime_error("Cannot create large fixture");
        std::string block(1024 * 1024, 'A');
        for (int i = 0; i < 110; ++i)
            if (gzwrite(stream, block.data(), static_cast<unsigned>(block.size())) !=
                static_cast<int>(block.size()))
                throw std::runtime_error("Large fixture failed");
        gzclose(stream);
        progress = 0;
        check("FU-20 110 MiB streaming", extract(large, output, {0}, {},
                                                 [&](uint64_t n) {
                                                     progress = n;
                                                     return true;
                                                 }) == 1 &&
                                             progress == 110ull * 1024 * 1024 &&
                                             fs::file_size(output / "large.txt") == progress);
        fs::remove(output / "large.txt");
        const auto stored = root / "stored.zip";
        fs::remove(output / "stored.txt");
        fixture(stored, {{"stored.txt", "stored-reference"}}, false, false, true);
        check("FU-21 stored ZIP",
              extract(stored, output, {0}, {}, {}) == 1 && read(output / "stored.txt") == "stored-reference");
        fs::remove(output / "stored.txt");
        auto damaged = read(stored);
        auto position = damaged.find("stored-reference");
        if (position == std::string::npos)
            throw std::runtime_error("Missing stored fixture payload");
        damaged[position] = 'X';
        const auto damagedZip = root / "damaged.zip";
        std::ofstream(damagedZip, std::ios::binary).write(damaged.data(), damaged.size());
        expectError("FU-22 damaged ZIP CRC", [&] { extract(damagedZip, output, {0}, {}, {}); });
        check("FU-23 no corrupt payload committed", !fs::exists(output / "stored.txt"));
        const auto compressedTar = root / "source.tar.gz";
        auto tarData = read(tar);
        stream = gzopen(compressedTar.string().c_str(), "wb");
        if (!stream)
            throw std::runtime_error("Cannot create TAR.GZ fixture");
        gzwrite(stream, tarData.data(), static_cast<unsigned>(tarData.size()));
        gzclose(stream);
        fs::remove(output / "tar.txt");
        check("FU-24 TAR.GZ", list(compressedTar).size() == 1 &&
                                  extract(compressedTar, output, {0}, {}, {}) == 1 &&
                                  read(output / "tar.txt") == "TAR reference");
        const auto aesZip = root / "aes.zip";
        fs::remove(output / "aes.txt");
        fixture(aesZip, {{"aes.txt", "AES fixture"}}, false, true, false, true);
        check("FU-25 AES encrypted ZIP", extract(aesZip, output, {0}, "phoneway-test", {}) == 1 &&
                                             read(output / "aes.txt") == "AES fixture");
        const auto huge = root / "huge.tar";
        std::array<unsigned char, 512> header{};
        std::memcpy(header.data(), "huge.bin", 8);
        std::memcpy(header.data() + 100, "0000644", 7);
        std::memcpy(header.data() + 108, "0000000", 7);
        std::memcpy(header.data() + 116, "0000000", 7);
        // GNU base-256 size just beyond available space, represented in a 512-byte test fixture.
        auto declaredSize = fs::space(output).available + 16ull * 1024 * 1024;
        header[124] = 0x80;
        for (int i = 135; i >= 128; --i) {
            header[i] = static_cast<unsigned char>(declaredSize & 255);
            declaredSize >>= 8;
        }
        std::memcpy(header.data() + 136, "00000000000", 11);
        std::fill(header.begin() + 148, header.begin() + 156, ' ');
        header[156] = '0';
        std::memcpy(header.data() + 257, "ustar", 5);
        std::memcpy(header.data() + 263, "00", 2);
        unsigned checksum = 0;
        for (auto byte : header)
            checksum += byte;
        char formatted[8]{};
        std::snprintf(formatted, sizeof(formatted), "%06o", checksum);
        std::memcpy(header.data() + 148, formatted, 7);
        header[155] = ' ';
        std::ofstream(huge, std::ios::binary)
            .write(reinterpret_cast<const char *>(header.data()), header.size());
        bool diskSpaceRejected = false;
        try {
            extract(huge, output, {0}, {}, {});
        } catch (const std::exception &exception) {
            diskSpaceRejected = std::string(exception.what()) == "Insufficient destination disk space.";
            if (!diskSpaceRejected)
                std::cout << exception.what() << '\n';
        }
        check("FU-26 insufficient disk space before writing",
              diskSpaceRejected && !fs::exists(output / "huge.bin"));
        check("FU-27 Unicode filename", safeName(L"folder/résumé.txt") == L"résumé.txt");
        const auto hierarchy = root / "hierarchy";
        fs::create_directories(hierarchy);
        fs::remove(hierarchy / "folder" / "hello.txt");
        check("FA-01 preserve folder hierarchy",
              extract(zip, hierarchy, {0}, {}, {}, {true}) == 1 &&
                  read(hierarchy / "folder" / "hello.txt") == "Hello Phoneway");
        fs::remove(hierarchy / "folder" / "hello.txt");
        expectError("FA-02 configured output limit",
                    [&] { extract(zip, hierarchy, {0}, {}, {}, {true, 10}); });
        check("FA-03 no oversized payload committed", !fs::exists(hierarchy / "folder" / "hello.txt"));
        const auto expected = "Phoneway independent format fixture";
        for (const auto &name :
             {L"zip64.txt", L"format.txt", L"file1", L"test.txt", L"helloworld.txt", L"test.bin"})
            fs::remove(output / name);
        check("FA-04 ZIP64", extract(root / "zip64.zip", output, {0}, {}, {}) == 1 &&
                                 read(output / "zip64.txt") == expected);
        for (const auto &[id, extension] : std::vector<std::pair<const char *, std::wstring>>{
                 {"FA-05 BZIP2", L"bz2"}, {"FA-06 XZ", L"xz"}, {"FA-07 Zstandard", L"zst"}}) {
            fs::remove(output / "format.txt");
            auto name = std::wstring(L"format.txt.") + extension;
            check(id, list(root / name).size() == 1 && extract(root / name, output, {0}, {}, {}) == 1 &&
                          read(output / "format.txt") == expected);
        }
        for (const auto &[id, extension] : std::vector<std::pair<const char *, std::wstring>>{
                 {"FA-08 TAR.BZ2", L"bz2"}, {"FA-09 TAR.XZ", L"xz"}, {"FA-10 TAR.ZST", L"zst"}}) {
            fs::remove(output / "format.txt");
            auto name = std::wstring(L"format.tar.") + extension;
            check(id, list(root / name).size() == 1 && extract(root / name, output, {0}, {}, {}) == 1 &&
                          read(output / "format.txt") == expected);
        }
        fs::remove(output / "format.txt");
        check("FA-11 TGZ", extract(root / "format.tgz", output, {0}, {}, {}) == 1 &&
                               read(output / "format.txt") == expected);
        auto sample = root / "test_read_format_7zip_copy.7z";
        check("FA-12 7z copy fixture",
              list(sample).size() == 1 && extract(sample, output, {0}, {}, {}) == 1 &&
                  read(output / "file1").size() == 60 && read(output / "file1").starts_with("    "));
        sample = root / "test_read_format_rar.rar";
        check("FA-13 RAR fixture", list(sample).size() == 5 && extract(sample, output, {0}, {}, {}) == 1 &&
                                       read(output / "test.txt") == "test text document\r\n");
        sample = root / "test_read_format_rar5_stored.rar";
        check("FA-14 RAR5 stored fixture",
              list(sample).size() == 1 && extract(sample, output, {0}, {}, {}) == 1 &&
                  read(output / "helloworld.txt") == "hello libarchive test suite!\n");
        sample = root / "test_read_format_rar5_compressed.rar";
        check("FA-15 RAR5 compressed fixture",
              list(sample).size() == 1 && extract(sample, output, {0}, {}, {}) == 1 &&
                  read(output / "test.bin") == read(root / "rar5-reference.bin"));
        const auto sparse = root / "android-sparse.img";
        fs::remove(output / "android-sparse.raw.img");
        const auto sparseEntries = list(sparse);
        check("FA-16 Android sparse header", sparseEntries.size() == 1 && sparseEntries[0].size == 12288);
        auto sparseBytes = preview(sparse, 0);
        check("FA-17 Android sparse preview", sparseBytes.size() == 4096 && sparseBytes[255] == 255);
        check("FA-18 Android sparse expansion",
              extract(sparse, output, {0}, {}, {}) == 1 &&
                  read(output / "android-sparse.raw.img") == read(root / "android-sparse-reference.bin"));
        fs::remove(output / "android-damaged.raw.img");
        expectError("FA-19 Android sparse CRC",
                    [&] { extract(root / "android-damaged.img", output, {0}, {}, {}); });
        check("FA-20 no damaged sparse file", !fs::exists(output / "android-damaged.raw.img"));
        fs::remove(output / "android-truncated.raw.img");
        expectError("FA-21 truncated sparse image",
                    [&] { extract(root / "android-truncated.img", output, {0}, {}, {}); });
        expectError("FA-22 proprietary OFP rejected", [&] { list(root / "unsupported.ofp"); });
        sample=root/"test_read_format_7zip_lzma1_lzma2.7z";auto sevenEntries=list(sample);auto selected=std::find_if(sevenEntries.begin(),sevenEntries.end(),[](const auto& item){return item.name==L"zfile4";});fs::remove(output/"zfile4");
        check("FA-23 7z LZMA compressed fixture",selected!=sevenEntries.end()&&extract(sample,output,{selected->index},{},{})==1&&read(output/"zfile4")=="aaaaaaaaaaaa\nbbbbbbbbbbbb\ncccccccccccc\ndddddddddddd\n");
        check("FV-01 ZIP integrity without extraction",verifyIntegrity(zip,{}, {},1024)==2);
        expectError("FV-02 damaged ZIP integrity",[&]{verifyIntegrity(damagedZip,{}, {},1024);});
        check("FV-03 encrypted ZIP integrity",verifyIntegrity(locked,"phoneway-test",{},1024)==1);
        expectError("FV-04 integrity output quota",[&]{verifyIntegrity(zip,{}, {},5);});
        check("FV-05 sparse integrity",verifyIntegrity(sparse,{}, {},12288)==1);
        expectError("FV-06 damaged sparse integrity",[&]{verifyIntegrity(root/"android-damaged.img",{}, {},12288);});
        OperationControl control;control.togglePause();
        auto pending=std::async(std::launch::async,[&]{return control.proceed();});
        check("FV-07 pause blocks processing",pending.wait_for(std::chrono::milliseconds(50))==std::future_status::timeout);
        control.togglePause();
        check("FV-08 resume releases processing",pending.get());
        control.togglePause();
        auto cancelled=std::async(std::launch::async,[&]{return control.proceed();});
        control.cancel();
        check("FV-09 cancel releases paused worker",!cancelled.get());
        auto super=root/"test-super.img";
        auto partitionEntries=list(super);
        check("FS-01 raw super metadata listing",partitionEntries.size()==2&&partitionEntries[0].name==L"system_a.img"&&partitionEntries[0].size==1536);
        const auto mislabeled=root/"mislabeled-super.ofp";
        fs::copy_file(super,mislabeled,fs::copy_options::overwrite_existing);
        expectError("FM-06 unsupported proprietary suffix is not treated as raw Super",[&]{list(mislabeled);});
        check("FM-02 raw super source offsets distinguish mapped from contiguous",partitionEntries[0].partition&&!partitionEntries[0].sourceOffset&&partitionEntries[1].partition&&partitionEntries[1].sourceOffset==36864);
        check("FS-02 super preview linear and zero extents",preview(super,0).size()==1536&&preview(super,0)[1200]==0);
        fs::remove(output/"system_a.img");fs::remove(output/"vendor_a.img");
        check("FS-03 raw super exact partition extraction",extract(super,output,{0,1},{},{})==2&&
          read(output/"system_a.img")==read(root/"super-system-reference.bin")&&read(output/"vendor_a.img")==read(root/"super-vendor-reference.bin"));
        check("FS-04 super metadata and readability verification",verifyIntegrity(super,{}, {},4096)==2);
        expectError("FS-05 super SHA-256 mismatch",[&]{list(root/"bad-super-metadata.img");});
        expectError("FS-06 out-of-bounds super extent",[&]{list(root/"bad-super-extent.img");});
        expectError("FS-07 super extraction quota",[&]{extract(super,output,{0,1},{},{},{false,100});});
        const auto encryptedSeven=root/"test_read_format_7zip_encryption.7z";
        auto encryptedEntries=list(encryptedSeven);
        check("FE-01 encrypted 7Z metadata",encryptedEntries.size()==1&&encryptedEntries[0].encrypted);
        expectError("FE-02 unsupported 7Z AES decoding even with fixture password",[&]{verifyIntegrity(encryptedSeven,"12345678",{},4096);});
        expectError("FE-03 unsupported encrypted RAR4 decoding",[&]{verifyIntegrity(root/"test_read_format_rar4_encrypted.rar","password",{},4096);});
        expectError("FE-04 unsupported encrypted RAR5 decoding",[&]{verifyIntegrity(root/"test_read_format_rar5_encrypted.rar","password",{},4096);});
        auto ota=root/"payload.bin";
        auto otaEntries=list(ota);
        check("FP-01 full OTA listing",otaEntries.size()==1&&otaEntries[0].name==L"system.img"&&otaEntries[0].size==16384);
        check("FM-03 OTA compressed partition exposes no single physical source offset",otaEntries[0].partition&&!otaEntries[0].sourceOffset);
        auto otaPreview=preview(ota,0);
        check("FP-02 full OTA preview",otaPreview.size()==4096&&otaPreview[255]==255);
        fs::remove(output/"system.img");
        check("FP-03 raw BZIP2 XZ ZERO OTA extraction",extract(ota,output,{0},{},{})==1&&
             read(output/"system.img")==read(root/"payload-system-reference.bin"));
        check("FP-04 OTA final partition integrity",verifyIntegrity(ota,{}, {},16384)==1);
        expectError("FP-05 corrupted OTA operation hash",[&]{verifyIntegrity(root/"payload-bad-operation.bin",{}, {},16384);});
        expectError("FP-06 OTA partition hash mismatch",[&]{verifyIntegrity(root/"payload-bad-partition.bin",{}, {},16384);});
        expectError("FP-07 delta OTA rejected",[&]{list(root/"payload-delta.bin");});
        expectError("FP-08 discontinuous destination extent rejected",[&]{list(root/"payload-bad-extent.bin");});
        fs::remove(output/"system.img");
        expectError("FP-09 failed OTA hash removes staging",[&]{extract(root/"payload-bad-partition.bin",output,{0},{},{});});
        check("FP-10 no unverified OTA image published",!fs::exists(output/"system.img"));
        expectError("FP-11 OTA output limit",[&]{extract(ota,output,{0},{},{},{false,4096});});

        const auto hashSample=root/"source-hash.ops";
        std::ofstream(hashSample,std::ios::binary)<<"abc";
        check("FH-01 source SHA-256",sourceSha256(hashSample,{})==L"BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD");
        expectError("FH-02 cancel source hash",[&]{sourceSha256(hashSample,[](uint64_t){return false;});});
        expectError("FH-03 unsupported OPS refused",[&]{list(hashSample);});
        fs::remove(hashSample);
        const auto ops=root/"test-plain.ops";
        const auto opsRows=list(ops);
        check("FX-01 OPS trailer and compatible XML",opsRows.size()==1&&opsRows.at(0).label==L"BOOT_A"&&opsRows.at(0).startAddress==L"0x0"&&opsRows.at(0).sourceOffset==512);
        fs::remove(output/"boot-test.bin");
        check("FX-02 OPS plaintext selected output",extract(ops,output,{0},{},{})==1&&read(output/"boot-test.bin")=="Phoneway partition reference");
        fs::remove(output/"boot-test.bin");
        expectError("FX-03 opaque OPS refused",[&]{list(root/"test-opaque.ops");});
        expectError("FX-04 invalid trailer refused",[&]{list(root/"test-invalid.ops");});
        expectError("FX-05 corrupt OPS rejected",[&]{extract(root/"test-bad.ops",output,{0},{},{});});
        check("FX-06 corrupt output withheld",!fs::exists(output/"boot-test.bin"));
        const auto wrapper=root/"ofp-wrapper.ofp", qc=root/"synthetic-qc.ofp",
                   plain=root/"synthetic-plain.ofp";
        auto wrapperEntries=list(wrapper);
        check("FO-01 genuine OFP ZIP wrapper listing",wrapperEntries.size()==1&&wrapperEntries[0].name==L"ofp-wrapper.txt");
        fs::remove(output/"ofp-wrapper.txt");
        check("FO-02 genuine OFP ZIP wrapper extraction",extract(wrapper,output,{0},{},{})==1&&
              read(output/"ofp-wrapper.txt")=="Independent OFP ZIP wrapper");
        check("FO-03 ZIP wrapper integrity",verifyIntegrity(wrapper,{},{},4096)==1);
        const auto credential=read(root/"ofp-qc-test-credential.txt");
        expectError("FO-04 encrypted manifest requires authorized credential",[&]{list(qc);});
        auto wrong=credential;wrong[3]=wrong[3]=='0'?'1':'0';
        expectError("FO-05 incorrect credential rejected",[&]{list(qc,wrong);});
        expectError("FO-06 malformed credential rejected",[&]{list(qc,"invalid");});
        auto qcEntries=list(qc,credential);
        check("FO-20 device address independent of source offset",qcEntries.at(0).label==L"SYSTEM_A"&&qcEntries.at(0).startAddress==L"0x100000000"&&qcEntries.at(0).sourceOffset==1024);
        check("FO-21 invalid optional address never guessed",qcEntries.at(1).startAddress.empty()&&qcEntries.at(1).label.empty());
        check("FO-07 native QC manifest and source offsets",qcEntries.size()==2&&qcEntries[0].name==L"ofp-system.img"&&qcEntries[0].sourceOffset==1024&&qcEntries[0].encrypted&&!qcEntries[1].encrypted);
        fs::remove(output/"ofp-system.img");fs::remove(output/"ofp-raw.bin");
        check("FO-08 native QC encrypted prefix and raw entry extraction",extract(qc,output,{0,1},credential,{})==2&&
             read(output/"ofp-system.img")==read(root/"ofp-system-reference.bin")&&read(output/"ofp-raw.bin")==read(root/"ofp-raw-reference.bin"));
        check("FO-09 full per-entry SHA-256 verification",verifyIntegrity(qc,credential,{},1024*1024)==2);
        fs::remove(output/"ofp-system.img");fs::remove(output/"ofp-raw.bin");
        expectError("FO-10 damaged QC data rejected",[&]{extract(root/"synthetic-damaged.ofp",output,{0},credential,{});});
        check("FO-11 damaged QC output not committed",!fs::exists(output/"ofp-system.img"));
        check("FO-12 plaintext QC exact extraction",extract(plain,output,{0,1},{},{})==2&&read(output/"ofp-system.img")==read(root/"ofp-system-reference.bin")&&read(output/"ofp-raw.bin")==read(root/"ofp-raw-reference.bin"));
        expectError("FO-13 QC out-of-bounds offset",[&]{list(root/"synthetic-bad-offset.ofp");});
        expectError("FO-14 QC traversal name",[&]{list(root/"synthetic-bad-name.ofp");});
        expectError("FO-15 QC full digest required",[&]{list(root/"synthetic-missing-hash.ofp");});
        const auto qc4096=root/"synthetic-qc-4096.ofp";
        auto bigPageEntries=list(qc4096,credential);
        check("FO-16 QC 4096-byte trailer listing",bigPageEntries.size()==2&&bigPageEntries[0].sourceOffset==8192);
        check("FO-17 QC 4096-byte trailer integrity",verifyIntegrity(qc4096,credential,{},1024*1024)==2);
        const auto lockedWrapper=root/"ofp-locked-wrapper.ofp";
        fs::copy_file(locked,lockedWrapper,fs::copy_options::overwrite_existing);
        expectError("FO-18 OFP ZIP wrapper incorrect password",[&]{verifyIntegrity(lockedWrapper,"wrong",{},4096);});
        check("FO-19 OFP ZIP wrapper authorized password",verifyIntegrity(lockedWrapper,"phoneway-test",{},4096)==1);
    } catch (const std::exception &error) {
        std::cerr << "Unexpected failure: " << error.what() << '\n';
        ++failed;
    }
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
