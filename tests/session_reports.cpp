// No engine, no user profile. The Python harness supplies a disposable working directory.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Source/Dorbit/SessionMarker.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
using FlightReports::Notice;
using FlightReports::SessionMarker;

static std::string read(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    return std::string(std::istreambuf_iterator<char>(input), {});
}

int main()
{
    const auto base = fs::current_path() / "synthetic_reports";
    assert(fs::create_directory(base));
    const auto folder = base / "DorbitUE" / "Reports";
    const auto marker = folder / "Session.active", report = folder / "LastSession.txt";
    {
        SessionMarker skipped;
        assert(skipped.start(L"") == Notice::None);
        assert(skipped.start(L"relative") == Notice::None);
        assert(skipped.start(L"\\\\invalid\\network") == Notice::None);
        assert(!fs::exists(marker));
    }
    {
        SessionMarker first, other;
        assert(first.start(base.wstring()) == Notice::None && fs::exists(marker));
        assert(other.start(base.wstring()) == Notice::None);
        other.finish();
        first.finish();
        assert(!fs::exists(report) && !fs::file_size(marker));
    }
    const auto log = base / "Private.log";
    const std::string secret = "Fixture identity=example address=192.0.2.1 password=sample";
    std::ofstream(log, std::ios::binary) << secret;
    {
        SessionMarker abrupt, other;
        assert(abrupt.start(base.wstring()) == Notice::None);
        assert(other.start(base.wstring()) == Notice::None && !fs::exists(report));
        other.finish();
        // Simulate process teardown without a normal pre-exit callback.
    }
    assert(read(marker) == "Dorbit active 1\r\n");
    {
        SessionMarker restarted, other;
        assert(restarted.start(base.wstring()) == Notice::Saved);
        assert(other.start(base.wstring()) == Notice::None);
        restarted.finish();
    }
    const auto saved = read(report);
    assert(saved.size() < 320 && saved.find("Dorbit local session report 1\r\n") == 0);
    assert(saved.find("Started UTC") != std::string::npos && saved.find("Detected UTC") != std::string::npos);
    for (const auto* forbidden : {"192.0.2.1", "example", "password", "synthetic_reports", "\\", "/", "@"})
        assert(saved.find(forbidden) == std::string::npos);
    assert(read(log) == secret);
    {
        SessionMarker clean;
        assert(clean.start(base.wstring()) == Notice::None && read(report) == saved);
        clean.finish();
    }
    {
        SessionMarker next;
        assert(next.start(base.wstring()) == Notice::None);
    }
    {
        SessionMarker again;
        assert(again.start(base.wstring()) == Notice::Saved);
        // Leave an interrupted marker for the unwritable-report test.
    }
    fs::remove(report);
    fs::create_hard_link(log, report);
    {
        SessionMarker blocked;
        assert(blocked.start(base.wstring()) == Notice::Unsaved && read(log) == secret);
        blocked.finish();
    }
    fs::remove(report);
    fs::remove(marker);
    fs::create_hard_link(log, marker);
    {
        SessionMarker linked;
        assert(linked.start(base.wstring()) == Notice::None);
        linked.finish();
        assert(read(log) == secret);
    }
    fs::remove(marker);
    // No overwrite if another application placed an unrelated file here.
    std::ofstream(report, std::ios::binary) << secret;
    {
        SessionMarker unexpected;
        assert(unexpected.start(base.wstring()) == Notice::None);
    }
    {
        SessionMarker conflict;
        assert(conflict.start(base.wstring()) == Notice::Unsaved);
        conflict.finish();
    }
    assert(read(report) == secret);
    fs::remove(report);
    for (const std::string& data : {std::string("Dorbit fake   1\r\n"), std::string(4096, 'z')})
    {
        std::ofstream(marker, std::ios::binary) << data;
        SessionMarker invalid;
        assert(invalid.start(base.wstring()) == Notice::None);
        invalid.finish();
        assert(read(marker) == data && !fs::exists(report));
    }
}
