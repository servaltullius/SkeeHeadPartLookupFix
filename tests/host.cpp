#include "lookup.h"

#include <RE/Offsets.h>
#include <SKSE/Interfaces.h>

#include <Windows.h>
#include <ShlObj.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

extern "C" void MakeSculptName(std::string* storage, const char* name)
{
    std::construct_at(storage, name);
}

extern "C" void DestroySculptName(std::string* name)
{
    std::destroy_at(name);
}

extern "C" std::uint32_t CallSculptStub(const void* stub, const char* name, const void* handler, std::size_t nameOffset);

namespace
{
    namespace fs = std::filesystem;
    using Messaging = SKSE::MessagingInterface;
    static_assert(Messaging::kPostLoad == 0 && Messaging::kDataLoaded == 8 &&
                  Messaging::kPreLoadGame == 2 && Messaging::kPostLoadGame == 3);

    void Check(bool ok, const std::string& message)
    {
        if (!ok) {
            throw std::runtime_error(message);
        }
    }

    // The test owns these mapped pages. Restore the section protection after each write.
    template <class T>
    void WriteMappedValue(T* target, T value)
    {
        DWORD old{};
        Check(::VirtualProtect(target, sizeof(value), PAGE_READWRITE, &old) != 0, "VirtualProtect failed");
        std::memcpy(target, &value, sizeof(value));
        DWORD unused{};
        Check(::VirtualProtect(target, sizeof(value), old, &unused) != 0, "could not restore page protection");
        Check(::FlushInstructionCache(::GetCurrentProcess(), target, sizeof(value)) != 0, "FlushInstructionCache failed");
    }

    IMAGE_NT_HEADERS64* Headers(std::uintptr_t base)
    {
        return reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    }

    fs::path g_documents;
    bool g_dialogShown = false;

    HRESULT WINAPI TestDocuments(REFKNOWNFOLDERID id, DWORD, HANDLE, PWSTR* path)
    {
        if (id != FOLDERID_Documents || !path) {
            return E_INVALIDARG;
        }
        const auto bytes = (g_documents.native().size() + 1) * sizeof(wchar_t);
        *path = static_cast<PWSTR>(::CoTaskMemAlloc(bytes));
        if (!*path) {
            return E_OUTOFMEMORY;
        }
        std::memcpy(*path, g_documents.c_str(), bytes);
        return S_OK;
    }

    int WINAPI TestMessageBox(HWND, LPCWSTR message, LPCWSTR, UINT)
    {
        g_dialogShown = true;
        std::fprintf(stderr, "Unexpected MessageBoxW: %ls\n", message);
        return IDOK;
    }

    BOOL WINAPI TestTerminate(HANDLE, UINT code)
    {
        std::fprintf(stderr, "Unexpected TerminateProcess(%u)\n", code);
        std::fflush(stderr);
        ::ExitProcess(91);
    }

    // Redirect the plugin's imports only. The test and Windows keep their normal APIs.
    void RedirectPluginImports(HMODULE plugin)
    {
        const auto base = reinterpret_cast<std::uintptr_t>(plugin);
        const auto& imports = Headers(base)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        unsigned replaced = 0;
        for (auto* dll = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); dll->Name; ++dll) {
            const auto* name = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + dll->OriginalFirstThunk);
            auto* entry = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + dll->FirstThunk);
            for (; name->u1.AddressOfData; ++name, ++entry) {
                if (IMAGE_SNAP_BY_ORDINAL64(name->u1.Ordinal)) {
                    continue;
                }
                const auto* symbol = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData);
                const std::string_view api(symbol->Name);
                if (api == "SHGetKnownFolderPath") {
                    WriteMappedValue(&entry->u1.Function, reinterpret_cast<ULONGLONG>(&TestDocuments));
                    replaced |= 1;
                } else if (api == "MessageBoxW") {
                    WriteMappedValue(&entry->u1.Function, reinterpret_cast<ULONGLONG>(&TestMessageBox));
                    replaced |= 2;
                } else if (api == "TerminateProcess") {
                    WriteMappedValue(&entry->u1.Function, reinterpret_cast<ULONGLONG>(&TestTerminate));
                    replaced |= 4;
                }
            }
        }
        Check(replaced == 7, "missing Documents, MessageBoxW or TerminateProcess import");
    }

    constexpr SKSE::PluginHandle kHandle = 37;
    Messaging::EventCallback* g_listener = nullptr;
    bool g_queriedOtherInterface = false;

    bool Register(SKSE::PluginHandle handle, const char* sender, void* callback)
    {
        if (handle != kHandle || !sender || std::string_view(sender) != "SKSE" || !callback || g_listener) {
            return false;
        }
        g_listener = reinterpret_cast<Messaging::EventCallback*>(callback);
        return true;
    }

    void* Query(std::uint32_t id)
    {
        static SKSE::detail::SKSEMessagingInterface messaging{
            Messaging::kVersion, Register, nullptr, [](std::uint32_t) -> void* { return nullptr; }
        };
        if (id == SKSE::LoadInterface::kMessaging) {
            return &messaging;
        }
        g_queriedOtherInterface = true;
        return nullptr;
    }

    void Send(std::uint32_t type)
    {
        Messaging::Message message{ "SKSE", type, 0, nullptr };
        g_listener(&message);
    }

    struct Site
    {
        std::uint32_t rva;
        std::uint32_t length;
        std::uint8_t opcode;
    };

    struct Build
    {
        std::wstring_view key;
        const char* name;
        std::uint32_t stamp;
        std::uint32_t size;
        std::vector<Site> sites;
    };

    const Build kBuilds[]{
        { L"beta", "RaceMenu 0.5.0.0-beta (AE)", 0x6AE156A2, 0x7DC000, { { 0xF5560, 5, 0xE9 } } },
        { L"steam", "RaceMenu 0.4.20.0 (AE, Steam)", 0x69E40A71, 0x274000, { { 0xBDDF4, 12, 0xE8 }, { 0x582C0, 5, 0xE9 } } },
        { L"gog", "RaceMenu 0.4.20.0 (AE, GOG)", 0x69E40B69, 0x274000, { { 0xBE0B9, 7, 0xE8 }, { 0x58290, 5, 0xE9 } } },
        { L"ae", "RaceMenu 0.4.19.16 (AE)", 0x65B4092C, 0x26C000, { { 0xBA165, 11, 0xE8 }, { 0x57F00, 5, 0xE9 } } },
        { L"se", "RaceMenu 0.4.16 (SE 1.5.97)", 0x5F799CB1, 0x1E4000, { { 0x34BE0, 5, 0xE9 } } },
    };

    std::span<const std::uint8_t> Code(std::uintptr_t base)
    {
        const auto* nt = Headers(base);
        const auto* section = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (std::memcmp(section->Name, ".text\0\0\0", IMAGE_SIZEOF_SHORT_NAME) == 0) {
                return { reinterpret_cast<const std::uint8_t*>(base + section->VirtualAddress), section->Misc.VirtualSize };
            }
        }
        throw std::runtime_error("missing .text");
    }

    struct LegacyPart
    {
        std::byte beforeName[0x118]{};
        const char* name{};
    };

    struct LegacyHandler
    {
        std::byte beforeEntries[0x130]{};
        LegacyPart** entries{};
        std::uint64_t padding{};
        std::uint32_t count{};
    };
    static_assert(offsetof(LegacyPart, name) == 0x118 && offsetof(LegacyHandler, entries) == 0x130 &&
                  offsetof(LegacyHandler, count) == 0x140);

    // The Address Library resolves the legacy singleton to a slot relative to SkyrimSE.exe.
    void SupplyLegacyDataHandler(const LegacyHandler* handler)
    {
        const auto slot = RE::Offset::TESDataHandler::Singleton.address();
        SYSTEM_INFO info{};
        ::GetSystemInfo(&info);
        const auto chunk = slot - slot % info.dwAllocationGranularity;
        Check(::VirtualAlloc(reinterpret_cast<void*>(chunk), info.dwAllocationGranularity,
                  MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) != nullptr, "could not map the test DataHandler slot");
        std::memcpy(reinterpret_cast<void*>(slot), &handler, sizeof(handler));
    }

    void CheckLegacyLookups(std::uintptr_t base, const Build& build, const LegacyHandler& handler)
    {
        struct QueryCase
        {
            const char* name;
            std::uint32_t index;
        };
        const QueryCase queries[]{ { "Face", 0 }, { "DuPlIcAtE", 1 }, { "TAIL", 3 }, { "Missing", handler.count } };
        for (const auto& site : build.sites) {
            const auto entry = base + site.rva;
            for (const auto& query : queries) {
                if (site.opcode == 0xE9) {
                    using Lookup = const LegacyPart* (*)(const std::string*);
                    const std::string name(query.name);
                    const auto* expected = query.index < handler.count ? handler.entries[query.index] : nullptr;
                    Check(reinterpret_cast<Lookup>(entry)(&name) == expected,
                        std::format("legacy GetHeadPartByName disagrees for {}", query.name));
                } else {
                    std::int32_t rel{};
                    std::memcpy(&rel, reinterpret_cast<void*>(entry + 1), sizeof(rel));
                    const auto* stub = reinterpret_cast<void*>(entry + 5 + rel);
                    const auto nameOffset = build.key == L"steam" ? 0x78 : 0x68;
                    Check(CallSculptStub(stub, query.name, &handler, nameOffset) == query.index,
                        std::format("legacy sculpt stub returned the wrong EBX for {}", query.name));
                }
            }
        }
    }

    void Run(int argc, wchar_t** argv)
    {
        Check(argc == 4 || argc == 5, "usage: SkyrimSE.exe <plugin.dll> <skee64.dll> <case> [address-library-bin]");
        const auto pluginPath = fs::absolute(argv[1]);
        const auto skeePath = fs::absolute(argv[2]);
        const std::wstring_view scenario(argv[3]);
        const bool betaRejection = scenario == L"tampered" || scenario == L"unknown";
        const bool legacyRejection = scenario == L"legacy-runtime";
        const bool skipPatch = betaRejection || legacyRejection;
        const auto fixtureKey = legacyRejection ? L"steam" : betaRejection ? L"beta" : scenario;
        const auto build = std::ranges::find(kBuilds, fixtureKey, &Build::key);
        Check(build != std::end(kBuilds), "unknown case");
        const auto bin = argc == 5 ? fs::absolute(argv[4]) : fs::path{};

        // CommonLib reads SkyrimSE.exe's version resource and the Address Library relative to the working directory.
        wchar_t exe[32768]{};
        const auto length = ::GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
        Check(length && length < std::size(exe), "cannot locate host");
        const fs::path exeDir = fs::path(exe).parent_path();
        fs::current_path(exeDir);
        const auto runtime = REL::get_file_version(exe);
        Check(runtime.has_value(), "host has no ProductVersion resource");
        const bool legacyRuntime = runtime->minor() == 5 || runtime->minor() == 6;
        Check(legacyRuntime == !bin.empty(), "supply the matching Address Library bin only for legacy runtimes");
        if (legacyRuntime) {
            const auto directory = exeDir / L"Data/SKSE/Plugins";
            fs::create_directories(directory);
            const auto expectedBin = std::format("{}{}.bin", runtime->minor() == 5 ? "version-" : "versionlib-", runtime->string());
            Check(bin.filename() == expectedBin, "Address Library filename does not match host version");
            fs::copy_file(bin, directory / expectedBin, fs::copy_options::overwrite_existing);
        }
        g_documents = exeDir / L"results" / scenario;
        const auto game = fs::exists(exeDir / L"steam_api64.dll") ? L"Skyrim Special Edition" : L"Skyrim Special Edition GOG";
        const auto logPath = g_documents / L"My Games" / game / L"SKSE/SkeeHeadPartLookupFix.log";
        fs::remove(logPath);  // A missing log must fail even on a rerun.

        const auto image = ::LoadLibraryExW(skeePath.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
        Check(image && ::GetModuleHandleW(L"skee64.dll") == image, "could not map the original skee64.dll");
        const auto base = reinterpret_cast<std::uintptr_t>(image);
        auto* nt = Headers(base);
        Check(nt->FileHeader.TimeDateStamp == build->stamp && nt->OptionalHeader.SizeOfImage == build->size,
            "skee64.dll does not match the selected fixture");
        if (scenario == L"tampered") {
            // Change cmp byte ptr [rdi+1Ah],0Ch without disturbing the patch site.
            auto* instruction = reinterpret_cast<std::uint8_t*>(base + 0xF55CB);
            Check(*instruction == 0x0C, "fixture form type comparison changed");
            WriteMappedValue(instruction, static_cast<std::uint8_t>(*instruction ^ 1));
        } else if (scenario == L"unknown") {
            WriteMappedValue(&nt->FileHeader.TimeDateStamp, nt->FileHeader.TimeDateStamp ^ 1UL);
        }
        const auto code = Code(base);
        std::vector expected(code.begin(), code.end());

        const auto plugin = ::LoadLibraryW(pluginPath.c_str());
        Check(plugin != nullptr, std::format("could not load plugin (Win32 {})", ::GetLastError()));
        RedirectPluginImports(plugin);
        using Load = bool (*)(const SKSE::LoadInterface*);
        const auto load = reinterpret_cast<Load>(::GetProcAddress(plugin, "SKSEPlugin_Load"));
        Check(load != nullptr, "no SKSEPlugin_Load export");
        const SKSE::detail::SKSEInterface skse{
            0, runtime->pack(), 0, 0, Query, [] { return kHandle; }, [] { return 0u; }, nullptr
        };
        Check(load(reinterpret_cast<const SKSE::LoadInterface*>(&skse)) && g_listener, "SKSE listener registration failed");
        Check(legacyRuntime == g_queriedOtherInterface, "unexpected SKSE interface initialization path");
        Check(std::ranges::equal(expected, code), "skee64 was patched before kPostLoad");
        if (scenario == L"beta") {
            TestLookup(base, Send);
        } else {
            Send(Messaging::kPostLoad);
            LegacyPart parts[]{ { {}, "Face" }, { {}, "Duplicate" }, { {}, "duplicate" }, { {}, "Tail" } };
            LegacyPart* entries[]{ &parts[0], &parts[1], &parts[2], &parts[3] };
            const LegacyHandler handler{ {}, entries, 0, static_cast<std::uint32_t>(std::size(entries)) };
            if (!skipPatch) {
                for (const auto& site : build->sites) {
                    Check(*reinterpret_cast<const std::uint8_t*>(base + site.rva) == site.opcode, "missing patch at kPostLoad");
                }
                SupplyLegacyDataHandler(&handler);
            } else {
                Check(std::ranges::equal(expected, code), "rejected build patched at kPostLoad");
            }
            Send(Messaging::kDataLoaded);
            Send(Messaging::kPreLoadGame);
            if (!skipPatch) {
                CheckLegacyLookups(base, *build, handler);
            }
            Send(Messaging::kPostLoadGame);
        }

        std::ifstream stream(logPath, std::ios::binary);
        Check(stream.is_open(), "plugin log was not redirected into the test folder");
        const std::string log{ std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
        if (skipPatch) {
            const char* reason = legacyRejection ? "requires a 1.5.x or 1.6.x game runtime" :
                scenario == L"tampered" ? "differs from the expected build" : "This skee64.dll build is not supported";
            Check(log.contains(reason) && log.contains("Nothing patched; lookup cache not built") && !log.contains("patched skee64+"),
                "missing rejection reason or cache built after rejection");
        } else {
            for (const auto& site : build->sites) {
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(base + site.rva);
                Check(bytes[0] == site.opcode && std::all_of(bytes + 5, bytes + site.length, [](auto b) { return b == 0x90; }),
                    std::format("missing patch at skee64+{:X}", site.rva));
                const auto offset = bytes - code.data();
                Check(offset >= 0 && static_cast<std::size_t>(offset) + site.length <= code.size(), "patch outside .text");
                std::copy_n(bytes, site.length, expected.begin() + offset);
                Check(log.contains(std::format("{}: patched skee64+{:X} ({}) -> ", build->name, site.rva,
                          site.opcode == 0xE8 ? "sculpt head part lookup" : "GetHeadPartByName")), "missing patch diagnostic");
            }
            const char* cache = scenario == L"beta" ? "Lookup cache built: " :
                "Lookup cache built: 4 head parts, 4 named, 3 unique names (1 duplicate names keep their first slot, "
                "0 non-ASCII names use the original scan)";
            Check(log.contains(cache), "unexpected kDataLoaded cache diagnostic");
        }
        Check(std::ranges::equal(expected, code), "unexpected change elsewhere in skee64 .text");
        Check(!g_dialogShown, "plugin attempted to display an error dialog");
        std::printf("PASS %ls on %s (%zu patch sites)\n", argv[3], runtime->string(".").c_str(), skipPatch ? 0 : build->sites.size());
    }
}

int wmain(int argc, wchar_t** argv)
{
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    try {
        Run(argc, argv);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
