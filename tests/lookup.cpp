#include "lookup.h"

#include <SKSE/Interfaces.h>
#include <intrin.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <deque>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" unsigned long _tls_index;

namespace
{
    struct HeadPart
    {
        std::byte prefix[0x1A]{};
        std::uint8_t formType = 0x0C;
        std::byte body[0x118 - 0x1B]{};
        const char* name = nullptr;
    };

    struct DataHandler
    {
        std::byte prefix[0x130]{};
        HeadPart* const* entries = nullptr;
        std::byte arrayFields[8]{};
        std::uint32_t count = 0;
    };

    static_assert(offsetof(HeadPart, formType) == 0x1A && offsetof(HeadPart, name) == 0x118);
    static_assert(offsetof(DataHandler, entries) == 0x130 && offsetof(DataHandler, count) == 0x140);
    using Lookup = HeadPart* (*)(std::string&);

    class StringPool
    {
    public:
        const char* Intern(std::string_view text)
        {
            std::string folded(text);
            for (auto& c : folded) {
                if (c >= 'A' && c <= 'Z') {
                    c = static_cast<char>(c + ('a' - 'A'));
                }
            }
            auto [it, inserted] = _entries.try_emplace(std::move(folded));
            if (inserted) {
                constexpr std::size_t header = 0x18;
                auto entry = std::make_unique<char[]>(header + text.size() + 1);
                auto* data = entry.get() + header;
                const auto lengthAndFlags = 0xA5000000u | static_cast<std::uint32_t>(text.size());
                std::memcpy(data - 8, &lengthAndFlags, sizeof(lengthAndFlags));
                std::memcpy(data, text.data(), text.size());
                it->second = std::move(entry);
            }
            return it->second.get() + 0x18;
        }

    private:
        std::unordered_map<std::string, std::unique_ptr<char[]>> _entries;
    };

    struct CallState
    {
        StringPool* pool;
        const char* input;
        const char* interned;
        std::size_t creates;
        std::size_t releases;
        std::byte tlsSpace[0x38];  // skee reads its thread epoch at TLS block + 0x38
    };
    constinit thread_local CallState g_call{};

    const char** Construct(const char** string, const char* text)
    {
        ++g_call.creates;
        *string = text == g_call.input ? g_call.interned : g_call.pool->Intern(text);
        return string;
    }

    void Release(const char** string)
    {
        ++g_call.releases;
        *string = nullptr;
    }

    void BindGameData(std::uintptr_t base, DataHandler** singleton)
    {
        // The unresolved image has no loader-managed TLS. Borrow the host's valid block on this thread.
        const auto slots = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
        const auto block = slots[_tls_index];
        const auto call = reinterpret_cast<std::uintptr_t>(&g_call);
        if (!block || call < block || call + sizeof(g_call) < block + 0x3C) {
            throw std::runtime_error("Host TLS block does not cover the RaceMenu epoch");
        }
        *reinterpret_cast<unsigned long*>(base + 0x776428) = _tls_index;

        // The guards compare signed epochs. INT_MIN always selects the initialized branch.
        for (auto rva : { 0x777890, 0x7778A0, 0x779220 }) {
            *reinterpret_cast<int*>(base + rva) = (std::numeric_limits<int>::min)();
        }
        *reinterpret_cast<decltype(&Construct)*>(base + 0x777898) = &Construct;
        *reinterpret_cast<decltype(&Release)*>(base + 0x7778A8) = &Release;
        *reinterpret_cast<DataHandler***>(base + 0x779228) = singleton;
    }

    struct Observation
    {
        HeadPart* part;
        std::size_t poolPairs;
    };

    Observation Observe(Lookup lookup, StringPool& pool, std::string& key, bool nullEmpty = false)
    {
        g_call.pool = &pool;
        g_call.input = key.c_str();
        g_call.interned = nullEmpty && key.empty() ? nullptr : pool.Intern(key.c_str());
        g_call.creates = 0;
        g_call.releases = 0;
        auto* part = lookup(key);
        if (g_call.creates != g_call.releases) {
            throw std::runtime_error("Unbalanced BSFixedString create/release for " + key);
        }
        return { part, g_call.creates };
    }

    void Check(std::string_view description, Observation actual, Observation original, bool expectScan)
    {
        if (actual.part != original.part) {
            throw std::runtime_error("Different head part from original for " + std::string(description));
        }
        if (actual.poolPairs != (expectScan ? original.poolPairs : 0)) {
            throw std::runtime_error("Unexpected original scan count for " + std::string(description) +
                                     " (pool pairs: " + std::to_string(actual.poolPairs) +
                                     ", original: " + std::to_string(original.poolPairs) + ")");
        }
    }

    struct Fixture
    {
        StringPool pool;
        std::deque<HeadPart> forms;
        std::vector<HeadPart*> entries;
        DataHandler handler;
        DataHandler* singleton = &handler;
        std::vector<std::string> keys;
        HeadPart* firstDuplicate;
        HeadPart* nullName;

        HeadPart* Add(const char* text, std::uint8_t formType = 0x0C)
        {
            auto& part = forms.emplace_back();
            part.formType = formType;
            part.name = text ? pool.Intern(text) : nullptr;
            entries.push_back(&part);
            return &part;
        }

        Fixture()
        {
            entries.push_back(nullptr);
            Add("Duplicate", 0x01);
            Add("OnlyWrongType", 0x01);
            nullName = Add(nullptr);
            Add("");
            firstDuplicate = Add("Duplicate");
            Add("dUPLICATE");
            Add("Duplicate");
            Add("Face_\xC3\xA9");
            keys = { "Duplicate", "dUPLICATE", "OnlyWrongType", "", "Face_\xC3\xA9", "Missing_\xC3\xA9",
                     "Missing", std::string("Duplicate\0suffix", 16), std::string("\0suffix", 7),
                     std::string(512, 'L') };
            Add(keys.back().c_str());
            for (std::uint32_t i = 0; i < 10000; ++i) {
                keys.push_back("HeadPart_" + std::to_string(i));
                Add(keys.back().c_str());
            }
            handler.entries = entries.data();
            handler.count = static_cast<std::uint32_t>(entries.size());
        }

        std::vector<Observation> ChangedLists(Lookup lookup)
        {
            std::vector<Observation> result;
            std::string key = "Duplicate";
            auto query = [&] { result.push_back(Observe(lookup, pool, key)); };

            --handler.count;
            query();
            ++handler.count;

            auto otherEntries = entries;
            handler.entries = otherEntries.data();
            query();
            handler.entries = entries.data();

            auto otherHandler = handler;
            singleton = &otherHandler;
            query();
            singleton = &handler;

            firstDuplicate->formType = 0x01;
            query();
            firstDuplicate->formType = 0x0C;

            const auto* originalName = firstDuplicate->name;
            firstDuplicate->name = pool.Intern("Renamed");
            query();
            firstDuplicate->name = originalName;

            // Empty pool entry and null key compare equal in the other direction too.
            key.clear();
            nullName->formType = 0x01;
            result.push_back(Observe(lookup, pool, key, true));
            nullName->formType = 0x0C;

            singleton = nullptr;
            query();
            singleton = &handler;
            return result;
        }
    };
}

void TestLookup(std::uintptr_t imageBase, void (*sendMessage)(std::uint32_t))
{
    Fixture fixture;
    BindGameData(imageBase, &fixture.singleton);
    const auto entry = imageBase + 0xF5560;
    const auto lookup = reinterpret_cast<Lookup>(entry);
    std::vector<Observation> originals;
    originals.reserve(fixture.keys.size());
    for (auto& key : fixture.keys) {
        originals.push_back(Observe(lookup, fixture.pool, key));
    }
    if (originals.front().part != fixture.firstDuplicate || originals.front().poolPairs == 0 ||
        originals[3].part != fixture.nullName) {
        throw std::runtime_error("Original lookup did not return the first eligible form");
    }
    const auto changed = fixture.ChangedLists(lookup);

    sendMessage(SKSE::MessagingInterface::kPostLoad);
    if (*reinterpret_cast<const std::uint8_t*>(entry) != 0xE9) {
        throw std::runtime_error("GetHeadPartByName was not patched at kPostLoad");
    }
    Check("cache not built", Observe(lookup, fixture.pool, fixture.keys.front()), originals.front(), true);
    sendMessage(SKSE::MessagingInterface::kDataLoaded);
    sendMessage(SKSE::MessagingInterface::kPreLoadGame);
    std::size_t scans = 0;
    for (std::size_t i = 0; i < fixture.keys.size(); ++i) {
        auto& key = fixture.keys[i];
        const std::string_view text(key.c_str());
        const bool scan = text.empty() || std::any_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x80; });
        Check(key, Observe(lookup, fixture.pool, key), originals[i], scan);
        scans += scan;
    }
    const auto actual = fixture.ChangedLists(lookup);
    constexpr const char* changes[] = { "changed count", "changed array", "changed handler", "changed form type",
                                        "renamed slot", "null key and empty entry", "null handler" };
    if (actual.size() != std::size(changes) || changed.size() != std::size(changes)) {
        throw std::runtime_error("Changed-list cases do not match their expected results");
    }
    for (std::size_t i = 0; i < std::size(changes); ++i) {
        Check(changes[i], actual[i], changed[i], true);
    }
    sendMessage(SKSE::MessagingInterface::kPostLoadGame);
    std::cout << fixture.handler.count << " head parts, " << fixture.keys.size() << " queries matched the original ("
              << fixture.keys.size() - scans << " cached, " << scans << " original scans); "
              << std::size(changes) << " changed-list and empty/null cases passed\n";
}
