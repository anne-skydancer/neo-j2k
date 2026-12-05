// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)
// Header arena storage, failure classification, retention and large-block contracts.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "../../src/arena.h"
using nj2k::detail::Allocator;
using nj2k::detail::Arena;
namespace {
struct Heap {
    Allocator system = Allocator::system();
    std::map<void*, std::size_t> live;
    std::size_t calls = 0, allocations = 0, frees = 0;
    bool fail = false, bad_free = false;
    static void* allocate(void* user, std::size_t size, std::size_t alignment) {
        auto& h = *static_cast<Heap*>(user); ++h.calls;
        void* p = h.fail ? nullptr : h.system.allocate(size, alignment);
        if (p) { h.live[p] = size; ++h.allocations; }
        return p;
    }
    static void release(void* user, void* p, std::size_t size) {
        auto& h = *static_cast<Heap*>(user); const auto i = h.live.find(p);
        if (i == h.live.end()) { h.bad_free = true; return; }
        if (i->second != size) h.bad_free = true;
        h.system.release(p, i->second); h.live.erase(i); ++h.frees;
    }
};
struct Span { std::uint8_t* p; std::size_t n; std::uint8_t value; };
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
}
int main()
{
    Heap heap; const Allocator hook{Heap::allocate, Heap::release, &heap};
    {
        Arena a; a.init(&hook);
        CHECK(!a.allocate(0, 0) && a.failure() == Arena::Failure::none && heap.calls == 0);
        auto* first = static_cast<std::uint8_t*>(a.allocate(32, 16)); CHECK(first);
        auto* large = static_cast<std::uint8_t*>(a.allocate(100000, 64)); CHECK(large);
        const auto after_large = heap.calls;
        auto* small = static_cast<std::uint8_t*>(a.allocate(16, 16));
        CHECK(small == first + 32 && heap.calls == after_large);
        std::memset(first, 0x33, 32); std::memset(large, 0x4d, 100000); std::memset(small, 0x16, 16);
        std::vector<Span> spans{{first, 32, 0x33}, {large, 100000, 0x4d}, {small, 16, 0x16}};
        for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2) {
            const std::size_t n = alignment + 7;
            auto* p = static_cast<std::uint8_t*>(a.allocate(n, alignment));
            CHECK(p && reinterpret_cast<std::uintptr_t>(p) % alignment == 0);
            for (const auto& s : spans) {
                const auto x = reinterpret_cast<std::uintptr_t>(p), y = reinterpret_cast<std::uintptr_t>(s.p);
                CHECK(x + n <= y || y + s.n <= x);
            }
            const auto v = static_cast<std::uint8_t>(alignment + 3);
            std::memset(p, v, n); spans.push_back({p, n, v});
        }
        for (const auto& s : spans) for (std::size_t i = 0; i < s.n; ++i) CHECK(s.p[i] == s.value);
        const std::uint8_t input[] = {7, 0, 255, 42};
        const auto* copy = a.copy_bytes(input, sizeof(input));
        CHECK(copy && copy != input && std::memcmp(copy, input, sizeof(input)) == 0);
        const auto* zero = a.make_array<std::uint32_t>(7); CHECK(zero);
        for (std::size_t i = 0; i < 7; ++i) CHECK(zero[i] == 0);
        a.reset(SIZE_MAX); CHECK(a.failure() == Arena::Failure::none && a.reserved() != 0);
        const auto retained = heap.calls; CHECK(a.allocate(32) && heap.calls == retained);
        for (std::size_t bad : {std::size_t(0), std::size_t(3), std::size_t(8192)}) {
            CHECK(!a.allocate(8, bad) && a.failure() == Arena::Failure::memory);
            CHECK(!a.allocate(0) && a.failure() == Arena::Failure::memory && heap.calls == retained);
            a.reset(SIZE_MAX); CHECK(a.failure() == Arena::Failure::none);
        }
        CHECK(!a.allocate(SIZE_MAX) && a.failure() == Arena::Failure::budget && heap.calls == retained);
        a.reset(0); CHECK(a.reserved() == 0 && a.failure() == Arena::Failure::none && heap.live.empty());
    }
    {
        Arena a; a.init(&hook); heap.fail = true;
        CHECK(!a.allocate(64) && a.failure() == Arena::Failure::memory && heap.live.empty());
        heap.fail = false; a.reset(SIZE_MAX);
        auto* p = static_cast<std::uint8_t*>(a.allocate(64)); CHECK(p); std::memset(p, 0x76, 64);
        heap.fail = true; const std::size_t grow = static_cast<std::size_t>(a.reserved()) + 10000;
        CHECK(!a.allocate(grow) && a.failure() == Arena::Failure::memory);
        for (std::size_t i = 0; i < 64; ++i) CHECK(p[i] == 0x76);
        heap.fail = false; CHECK(a.allocate(grow)); // A successful retry does not clear a prior failure.
        CHECK(a.failure() == Arena::Failure::memory);
    }
    CHECK(heap.live.empty());
    {
        Arena a; a.init(&hook); a.set_budget(1); const auto before = heap.calls;
        CHECK(!a.allocate(16) && a.failure() == Arena::Failure::budget && heap.calls == before);
        a.reset(SIZE_MAX); a.set_budget(0); CHECK(a.allocate(16));
        a.set_budget(a.reserved()); const auto calls = heap.calls;
        CHECK(!a.allocate(static_cast<std::size_t>(a.reserved()) + 1) &&
              a.failure() == Arena::Failure::budget && heap.calls == calls);
        a.release_all(); CHECK(a.reserved() == 0 && a.failure() == Arena::Failure::none);
    }
    CHECK(!heap.bad_free && heap.live.empty() && heap.allocations == heap.frees);
    std::printf("header arena: storage, reuse and failure contracts passed\n");
    return 0;
}
