// Stand-alone test for AsaApi's crash diagnostics (AsaApi/Core/Private/CrashDiagnostics.cpp).
// Builds that one file with a fake hook installer and checks what it writes for a simulated crash.
// Run it with Run-CrashDiagnostics.ps1 from a Developer PowerShell for VS.

#include "CrashDiagnostics.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

namespace Diagnostics = API::CrashDiagnostics;
using CrashHandler = int (*)(EXCEPTION_POINTERS*);

namespace
{
    bool hook_installs = true;
    int original_calls = 0;
    EXCEPTION_POINTERS* forwarded = nullptr;
    CrashHandler installed = nullptr;

    void Check(bool passed, const char* message)
    {
        if (!passed)
        {
            std::cerr << "FAILED: " << message << "\n";
            std::exit(1);
        }
    }

    // Stands in for the engine's ReportCrash
    int Original(EXCEPTION_POINTERS* pointers)
    {
        ++original_calls;
        forwarded = pointers;
        return 73;
    }

    bool Install(LPVOID detour, LPVOID* original)
    {
        if (!hook_installs)
            return false;
        *original = reinterpret_cast<LPVOID>(&Original);
        installed = reinterpret_cast<CrashHandler>(detour);
        return true;
    }

    // Plays the part of a plugin's hook detour that crashes
    __declspec(noinline) void TestDetour()
    {
        CONTEXT context{};
        RtlCaptureContext(&context);
        EXCEPTION_RECORD record{};
        record.ExceptionCode = 0xe0000001;
        record.ExceptionAddress = reinterpret_cast<void*>(context.Rip);
        EXCEPTION_POINTERS pointers{&record, &context};
        Check(installed(&pointers) == 73 && forwarded == &pointers, "ReportCrash return value or pointer changed");
    }

    std::string ReadLog(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
}

int main(int argc, char** argv)
{
    Check(argc == 3, "usage: CrashDiagnosticsTests.exe <empty scratch folder> <enabled|disabled|missing|attach-failed>");
    const std::filesystem::path dir = argv[1];
    const std::string mode = argv[2];
    hook_installs = mode != "attach-failed";
    const auto path = dir / "logs" / "AsaApiCrashContext.log";
    Check(!std::filesystem::exists(path), "Use a fresh scratch folder for the test log");

    const auto status = Diagnostics::Initialize(mode != "disabled", mode != "missing", path, &Install);
    const HMODULE module = GetModuleHandleW(nullptr);

    if (mode != "enabled")
    {
        const auto expected = mode == "disabled" ? Diagnostics::Status::Disabled
            : mode == "missing" ? Diagnostics::Status::MissingSymbol : Diagnostics::Status::HookFailed;
        Check(status == expected, "Wrong status for a missing prerequisite");
        Check(installed == nullptr, "Installed the crash hook without its prerequisites");
        Check(!std::filesystem::exists(path) || ReadLog(path).empty(), "Wrote a report without its prerequisites");
        Check(Diagnostics::TrackDetour(reinterpret_cast<LPVOID>(&TestDetour), module, "Test.Target") == -1,
              "Tracked a detour while disabled");
        std::cout << mode << " passed\n";
        return 0;
    }

    Check(status == Diagnostics::Status::Enabled && installed != nullptr, "Crash hook was not installed");
    Check(Diagnostics::Activity::Current() == nullptr, "An activity was already set");
    const int slot = Diagnostics::TrackDetour(reinterpret_cast<LPVOID>(&TestDetour), module, "Test.Target");
    Check(slot >= 0, "Could not register the test detour");
    {
        const Diagnostics::Activity outer("tick callback", module, "OuterPlugin", "MainTick");
        {
            const Diagnostics::Activity inner("plugin init", module, "TestPlugin", "Nested\nName", 42);
            std::thread other([] { Check(Diagnostics::Activity::Current() == nullptr, "Activity leaked to another thread"); });
            other.join();
            TestDetour();
        }
        Check(Diagnostics::Activity::Current() == &outer, "Nested activity was not restored");
    }
    Check(Diagnostics::Activity::Current() == nullptr, "Activity was not cleared");

    const auto exe = std::filesystem::path(argv[0]).stem().string();
    const auto first = ReadLog(path);
    Check(first.find("AsaApi crash context UTC") != std::string::npos, "Missing report header");
    Check(first.find("Active plugin init plugin=TestPlugin") != std::string::npos, "Missing active step");
    Check(first.find("callback=Nested?Name id=42") != std::string::npos, "Missing cleaned-up callback label or id");
    Check(first.find("nested in tick callback plugin=OuterPlugin") != std::string::npos, "Missing outer step");
    Check(first.find("Exception code=0xe0000001") != std::string::npos, "Missing exception code");
    Check(first.find("  #1 pc=") != std::string::npos, "Stack did not unwind past the first frame");
    Check(first.find("registered detour plugin=" + exe + " target=Test.Target") != std::string::npos,
          "Crashing frame not labelled with the detour's module and target");

    Diagnostics::UntrackDetour(slot);
    TestDetour();
    const auto second = ReadLog(path).substr(first.size());
    Check(second.find("Exception code=0xe0000001") != std::string::npos, "Second report was not appended");
    Check(second.find("registered detour") == std::string::npos, "Removed detour still labelled");
    Check(second.find("Active ") == std::string::npos, "Finished step still reported");
    Check(installed(nullptr) == 73 && forwarded == nullptr && original_calls == 3, "Crash without context not passed on");
    std::cout << "enabled passed\n";
    return 0;
}
