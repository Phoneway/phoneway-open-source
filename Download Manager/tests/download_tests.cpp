#include "download.h"
#include "history.h"
#include "queue_store.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <chrono>

using namespace downloader;
namespace fs = std::filesystem;
int passed = 0, failed = 0;
void check(const char *id, bool success) {
    std::cout << id << (success ? " PASS\n" : " FAIL\n");
    success ? ++passed : ++failed;
}
void invalid(const char *id, const auto &operation) {
    bool error = false;
    try {
        operation();
    } catch (const std::exception &) {
        error = true;
    }
    check(id, error);
}
std::wstring wide(const char *text) {
    std::string value(text);
    return {value.begin(), value.end()};
}
int wmain(int argc, wchar_t **argv) {
    if (argc != 6)
        return 2;
    std::wstring base = argv[1], expected = argv[2];
    fs::path root = argv[3];
    fs::create_directories(root);
    auto task = [&](const wchar_t *endpoint, const wchar_t *output) {
        Task result;
        result.url = base + endpoint;
        result.destination = root / output;
        fs::remove(result.destination);
        return result;
    };
    try {
        auto parsed = parseUrl(L"https://example.com:443/folder/hello%20world.bin?q=1#fragment");
        check("DM-01 HTTPS URL", parsed.secure && parsed.host == L"example.com" &&
                                     parsed.target == L"/folder/hello%20world.bin?q=1" &&
                                     parsed.filename == L"hello world.bin");
        parsed = parseUrl(L"http://127.0.0.1:8080/test.bin");
        check("DM-02 HTTP URL", !parsed.secure && parsed.port == 8080 && parsed.filename == L"test.bin");
        invalid("DM-03 credentials rejected", [] { parseUrl(L"https://user:pass@example.com/file"); });
        invalid("DM-04 unsupported protocol", [] { parseUrl(L"ftp://example.com/file"); });
        invalid("DM-05 invalid URL", [] { parseUrl(L"not a URL"); });
        check("DM-06 filename sanitized", parseUrl(L"https://example.com/CON.txt").filename == L"_CON.txt");
        check("DM-07 invalid hash", !validHash(L"123") && validHash(expected));
        std::ofstream(root / "abc.txt", std::ios::binary) << "abc";
        check("DM-08 SHA-256 known answer",
              sha256(root / "abc.txt") ==
                  L"BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD");
        auto file = task(L"/range.bin", L"normal.bin");
        file.expectedHash = expected;
        uint64_t bytes = 0;
        auto result = run(file, [&](const Progress &p) {
            bytes = p.received;
            return Action::Continue;
        });
        check("DM-09 HTTP download", result.state == State::Completed &&
                                         fs::file_size(file.destination) == 1048576 &&
                                         file.actualHash == expected && bytes == 1048576);
        auto paused = task(L"/range.bin", L"resumed.bin");
        paused.expectedHash = expected;
        result = run(paused, [](const Progress &p) {
            return p.received >= 131072 ? Action::Pause : Action::Continue;
        });
        check("DM-10 pause preserves partial", result.state == State::Paused && paused.received >= 131072 &&
                                                   fs::exists(paused.partial) &&
                                                   !fs::exists(paused.destination));
        auto previous = paused.received;
        bool resumed = false;
        result = run(paused, [&](const Progress &p) {
            if (p.message == L"Resuming…" && p.received == previous)
                resumed = true;
            return Action::Continue;
        });
        check("DM-11 validated range resume",
              result.state == State::Completed && resumed && paused.actualHash == expected);
        auto ignored = task(L"/ignore.bin", L"ignored.bin");
        ignored.expectedHash = expected;
        result = run(ignored, [](const Progress &p) {
            return p.received >= 131072 ? Action::Pause : Action::Continue;
        });
        check("DM-12 no-range pause", result.state == State::Paused);
        result = run(ignored, {});
        check("DM-13 no-range restart", result.state == State::Completed && ignored.actualHash == expected &&
                                            fs::file_size(ignored.destination) == 1048576);
        auto interrupted = task(L"/interrupt.bin", L"interrupted.bin");
        interrupted.expectedHash = expected;
        result = run(interrupted, {});
        check("DM-14 interruption recovery",
              result.state == State::Completed && interrupted.actualHash == expected);
        auto cancelled = task(L"/range.bin", L"cancelled.bin");
        result = run(cancelled, [](const Progress &p) {
            return p.received >= 65536 ? Action::Cancel : Action::Continue;
        });
        check("DM-15 cancel removes partial", result.state == State::Cancelled && !cancelled.ownsPartial &&
                                                  !fs::exists(cancelled.destination));
        auto bad = task(L"/range.bin", L"bad.bin");
        bad.expectedHash = std::wstring(64, L'0');
        result = run(bad, {});
        check("DM-16 checksum mismatch",
              result.state == State::Failed && !bad.ownsPartial && !fs::exists(bad.destination));
        auto missing = task(L"/missing", L"missing.bin");
        result = run(missing, {});
        check("DM-17 HTTP error", result.state == State::Failed && !fs::exists(missing.destination));
        auto html = task(L"/html", L"page.html");
        result = run(html, {});
        check("DM-18 HTML rejected", result.state == State::Failed && !fs::exists(html.destination));
        auto unknown = task(L"/unknown.bin", L"unknown.bin");
        unknown.expectedHash = expected;
        result = run(unknown, {});
        check("DM-19 unknown length", result.state == State::Completed && unknown.actualHash == expected);
        auto zero = task(L"/zero.bin", L"zero.bin");
        result = run(zero, {});
        check("DM-20 empty file", result.state == State::Completed && fs::file_size(zero.destination) == 0);
        auto large = task(L"/large.bin", L"large.bin");
        result = run(large, {});
        check("DM-21 32 MiB streaming",
              result.state == State::Completed && fs::file_size(large.destination) == 32ull * 1048576);
        fs::remove(large.destination);
        auto occupied = task(L"/range.bin", L"occupied.bin");
        std::ofstream(occupied.destination) << "preserve";
        result = run(occupied, {});
        check("DM-22 no overwrite",
              result.state == State::Failed && fs::file_size(occupied.destination) == 8);
        auto unavailable = task(L"/range.bin", L"dummy.bin");
        unavailable.destination = root / "missing-folder" / "dummy.bin";
        result = run(unavailable, {});
        check("DM-23 destination failure", result.state == State::Failed && !unavailable.ownsPartial);
        auto malformed = task(L"/malformed.bin", L"malformed.bin");
        malformed.expectedHash = expected;
        result = run(malformed, [](const Progress &p) {
            return p.received >= 131072 ? Action::Pause : Action::Continue;
        });
        check("DM-24 malformed range setup", result.state == State::Paused);
        result = run(malformed, {});
        check("DM-25 invalid range restarts",
              result.state == State::Completed && malformed.actualHash == expected);
        auto redirected = task(L"/redirect.bin", L"redirected.bin");
        redirected.expectedHash = expected;
        result = run(redirected, {});
        check("DM-26 redirect", result.state == State::Completed && redirected.actualHash == expected);
        auto untrusted = task(L"/range.bin", L"untrusted.bin");
        untrusted.url = std::wstring(argv[4]) + L"/range.bin";
        result = run(untrusted, {});
        check("DM-27 untrusted TLS rejected",
              result.state == State::Failed && !fs::exists(untrusted.destination));
        auto changed = task(L"/change.bin", L"changed.bin");
        result = run(changed, [](const Progress &progress) {
            return progress.received >= 131072 ? Action::Pause : Action::Continue;
        });
        check("DM-28 changed validator setup", result.state == State::Paused);
        changed.expectedHash = argv[5];
        result = run(changed, {});
        check("DM-29 changed validator restarts safely",
              result.state == State::Completed && changed.actualHash == argv[5]);
        auto limited = task(L"/range.bin", L"limited.bin");
        limited.expectedHash = expected;
        limited.limitBytesPerSecond = 1048576;
        auto begin = std::chrono::steady_clock::now();
        result = run(limited, {});
        auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        check("DM-30 actual bandwidth limit",
              result.state == State::Completed && limited.actualHash == expected && elapsed >= .95);
        std::cout << "Bandwidth fixture elapsed seconds: " << elapsed << '\n';
        auto segments=task(L"/segment-success.bin",L"segments.bin");
        segments.expectedHash=expected;segments.connections=3;
        result=run(segments,{});
        check("DS-01 segmented exact SHA-256",result.state==State::Completed&&segments.actualHash==expected&&segments.received==1048576);
        auto fallback=task(L"/ignore.bin",L"segment-fallback.bin");
        fallback.expectedHash=expected;fallback.connections=3;
        check("DS-02 no-range fallback",run(fallback,{}).state==State::Completed&&fallback.actualHash==expected);
        auto invalidSegment=task(L"/segment-invalid.bin",L"segment-invalid.bin");
        invalidSegment.expectedHash=expected;invalidSegment.connections=3;
        check("DS-03 invalid segment safely restarts",run(invalidSegment,{}).state==State::Completed&&invalidSegment.actualHash==expected);
        auto pausedSegment=task(L"/segment-pause.bin",L"segment-pause.bin");
        pausedSegment.expectedHash=expected;pausedSegment.connections=2;
        result=run(pausedSegment,[](const Progress& progress){return progress.received>=65536?Action::Pause:Action::Continue;});
        check("DS-04 paused segmented stage discarded",result.state==State::Paused&&!pausedSegment.ownsPartial&&!fs::exists(pausedSegment.destination));
        check("DS-05 segmented restart after pause",run(pausedSegment,{}).state==State::Completed&&pausedSegment.actualHash==expected);
        auto history=root/"history.pth";
        phoneway_history::saveHistory(history,{L"report.pdf | 32 MiB",L"résumé.txt | 4 KiB"});
        check("DH-01 persistent Unicode download history",phoneway_history::loadHistory(history)==std::vector<std::wstring>{L"report.pdf | 32 MiB",L"résumé.txt | 4 KiB"});
        phoneway_history::saveHistory(history,{L"Replacement"});
        check("DH-02 history replacement",phoneway_history::loadHistory(history)==std::vector<std::wstring>{L"Replacement"});
        const auto protectedQueue=root/"protected.pdq";
        QueueRecord job;job.task=task(L"/persist.bin",L"persistent.bin");
        job.task.expectedHash=expected;job.task.connections=2;job.task.limitBytesPerSecond=1024;
        job.dueUnixMilliseconds=123456789;
        saveQueue(protectedQueue,{job});
        auto restored=loadQueue(protectedQueue);
        check("DQ-01 protected queue round trip",restored.size()==1&&restored[0].task.url==job.task.url&&
              restored[0].task.expectedHash==expected&&restored[0].task.connections==2&&restored[0].task.limitBytesPerSecond==1024&&
              restored[0].dueUnixMilliseconds==123456789);
        std::ifstream encrypted(protectedQueue,std::ios::binary);
        std::string ciphertext{std::istreambuf_iterator<char>(encrypted),std::istreambuf_iterator<char>()};
        check("DQ-02 protected queue has no plaintext URL",ciphertext.find("http://")==std::string::npos);
        encrypted.close();
        ciphertext[ciphertext.size()-1]^=1;std::ofstream(protectedQueue,std::ios::binary|std::ios::trunc).write(ciphertext.data(),ciphertext.size());
        invalid("DQ-03 tampered queue rejected",[&]{loadQueue(protectedQueue);});
        job.task.partial=root/".phoneway-download-fixture.part";job.task.received=3;job.task.ownsPartial=true;
        job.task.etag=L"\"fixture\"";job.task.effectiveUrl=job.task.url;
        std::ofstream(job.task.partial,std::ios::binary|std::ios::trunc)<<"abc";
        saveQueue(protectedQueue,{job});restored=loadQueue(protectedQueue);
        check("DQ-04 validated partial restored",restored[0].task.ownsPartial&&restored[0].task.received==3);
        std::ofstream(job.task.partial,std::ios::binary|std::ios::app)<<"x";
        restored=loadQueue(protectedQueue);
        check("DQ-05 changed partial safely restarts",!restored[0].task.ownsPartial&&restored[0].task.received==0&&std::filesystem::exists(job.task.partial));
    } catch (const std::exception &exception) {
        std::cerr << "Unexpected failure: " << exception.what() << '\n';
        ++failed;
    }
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
