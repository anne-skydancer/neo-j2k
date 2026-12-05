// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)
// WorkArena's observable storage, accounting, failure and reuse contracts.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "../../src/work_arena.h"

using nj2k::detail::Allocator;
using nj2k::detail::WorkArena;
namespace {
struct Heap {
    Allocator system = Allocator::system();
    std::map<void*, std::size_t> live;
    std::size_t attempts = 0, allocations = 0, frees = 0;
    bool fail = false, bad_free = false;
    static void* allocate(void* user, std::size_t size, std::size_t alignment) {
        auto& h = *static_cast<Heap*>(user);
        ++h.attempts;
        void* p = h.fail ? nullptr : h.system.allocate(size, alignment);
        if (p) { h.live[p] = size; ++h.allocations; }
        return p;
    }
    static void release(void* user, void* p, std::size_t size) {
        auto& h = *static_cast<Heap*>(user);
        const auto i = h.live.find(p);
        if (i == h.live.end()) { h.bad_free = true; return; }
        if (i->second != size) h.bad_free = true;
        h.system.release(p, i->second);
        h.live.erase(i);
        ++h.frees;
    }
};
struct Span { std::uint8_t* p; std::size_t n; std::uint8_t value; };
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
}
int main()
{
    Heap heap;
    const Allocator hook{Heap::allocate, Heap::release, &heap};
    {
        WorkArena a; a.init(&hook);
        std::vector<Span> spans;
        for (std::size_t alignment = 1; alignment <= 64; alignment *= 2) {
            const std::size_t n = alignment + 7;
            auto* p = static_cast<std::uint8_t*>(a.allocate(n, alignment));
            CHECK(p && reinterpret_cast<std::uintptr_t>(p) % alignment == 0);
            for (const auto& s : spans) {
                const auto x = reinterpret_cast<std::uintptr_t>(p), y = reinterpret_cast<std::uintptr_t>(s.p);
                CHECK(x + n <= y || y + s.n <= x);
            }
            if (spans.empty()) { // Account for storage before the user's bytes, without assuming its size.
                const auto base = reinterpret_cast<std::uintptr_t>(heap.live.begin()->first);
                CHECK(a.high_water() == reinterpret_cast<std::uintptr_t>(p) + n - base);
            }
            const auto value = static_cast<std::uint8_t>(alignment);
            std::memset(p, value, n); spans.push_back({p, n, value});
        }
        const auto mark = a.mark();
        void* q = a.allocate(73, 32); CHECK(q);
        void* large = a.allocate(50000, 64); CHECK(large);
        const auto peak = a.high_water(), attempts = heap.attempts;
        CHECK(peak >= 50073 && peak <= a.reserved());
        a.rewind(mark);
        CHECK(a.high_water() == peak && a.allocate(73, 32) == q);
        CHECK(a.allocate(50000, 64) == large && heap.attempts == attempts && a.high_water() == peak);
        for (const auto& s : spans) for (std::size_t i = 0; i < s.n; ++i) CHECK(s.p[i] == s.value);
        a.reset(SIZE_MAX); CHECK(a.high_water() == 0 && a.reserved() != 0);
        const auto kept = heap.attempts;
        CHECK(a.allocate(128, 64) && heap.attempts == kept);
        for (std::size_t bad : {std::size_t(0), std::size_t(3), std::size_t(128)}) {
            CHECK(!a.allocate(8, bad) && a.budget_failed());
            a.clear_failure(); CHECK(!a.budget_failed());
        }
        CHECK(!a.allocate(SIZE_MAX / 2 + 1) && a.budget_failed() && heap.attempts == kept);
        a.reset(SIZE_MAX); CHECK(!a.budget_failed() && a.allocate(16));
        a.reset(0); CHECK(a.reserved() == 0 && a.high_water() == 0 && heap.live.empty());
    }
    {
        WorkArena a; a.init(&hook); heap.fail = true;
        CHECK(!a.allocate(64) && !a.budget_failed() && heap.live.empty());
        heap.fail = false;
        auto* p = static_cast<std::uint8_t*>(a.allocate(64)); CHECK(p); std::memset(p, 0x76, 64);
        heap.fail = true;
        const std::size_t grow = static_cast<std::size_t>(a.reserved()) + 1;
        CHECK(!a.allocate(grow) && !a.budget_failed());
        for (std::size_t i = 0; i < 64; ++i) CHECK(p[i] == 0x76);
        heap.fail = false; CHECK(a.allocate(grow));
    }
    CHECK(heap.live.empty());
    {
        WorkArena a; a.init(&hook); a.set_budget(1);
        const auto calls = heap.attempts;
        CHECK(!a.allocate(16) && a.budget_failed() && heap.attempts == calls);
        a.clear_failure(); a.set_budget(0); CHECK(a.allocate(16));
        a.set_budget(a.reserved());
        const auto before = heap.attempts;
        CHECK(!a.allocate(static_cast<std::size_t>(a.reserved()) + 1) && a.budget_failed() && heap.attempts == before);
        a.release_all(); CHECK(!a.budget_failed() && a.reserved() == 0 && a.high_water() == 0);
    }
    CHECK(!heap.bad_free && heap.live.empty() && heap.allocations == heap.frees);
    std::printf("work arena: storage, reuse, accounting and failure contracts passed\n");
    return 0;
}
