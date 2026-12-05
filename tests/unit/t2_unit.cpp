// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)

/*
 * The copyright in this software is being made available under the 2-clauses
 * BSD License, included below. This software may be subject to other third
 * party and contributor rights, including patent rights, and no such rights
 * are granted under this license.
 *
 * Copyright (c) 2002-2014, Universite catholique de Louvain (UCL), Belgium
 * Copyright (c) 2002-2014, Professor Benoit Macq
 * Copyright (c) 2001-2003, David Janssens
 * Copyright (c) 2002-2003, Yannick Verschueren
 * Copyright (c) 2003-2007, Francois-Olivier Devaux
 * Copyright (c) 2003-2014, Antonin Descampe
 * Copyright (c) 2005, Herve Drolon, FreeImage Team
 * Copyright (c) 2006-2007, Parvatha Elangovan
 * Copyright (c) 2008, 2011-2012, Centre National d'Etudes Spatiales (CNES), FR
 * Copyright (c) 2012, CS Systemes d'Information, France
 * Copyright (c) 2017, IntoPIX SA <support@intopix.com>
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS `AS IS'
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */
//
// Zero-bit-plane tag-tree value decoding against the frozen threshold decoder from main
// 0b5283d. Compare every node and the complete packet bit-reader state after each leaf,
// including shared ancestors, repeat visits, byte stuffing, alignment, and reads beyond EOF.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "../../src/t2_tags.h"

namespace {
using nj2k::detail::TagNode;
using nj2k::detail::TagTree;

// Frozen production Bio; bit_calls observes the read sequence without changing its logic.
struct Bio {
    const std::uint8_t* start;
    const std::uint8_t* end;
    const std::uint8_t* bp;
    std::uint32_t buf, ct;
    bool overrun;
    std::uint64_t bit_calls = 0;  // instrumentation only; all reader logic is frozen

    void init(const std::uint8_t* p, std::uint32_t len) noexcept
    {
        start = bp = p;
        end = p + len;
        buf = 0;
        ct = 0;
        overrun = false;
    }
    bool bytein() noexcept
    {
        buf = (buf << 8) & 0xffff;
        ct = buf == 0xff00 ? 7 : 8;
        if (bp >= end) {
            overrun = true;
            return false;
        }
        buf |= *bp++;
        return true;
    }
    std::uint32_t getbit() noexcept
    {
        ++bit_calls;
        if (ct == 0) {
            bytein();
        }
        ct--;
        return (buf >> ct) & 1;
    }
    std::uint32_t read(std::uint32_t n) noexcept
    {
        std::uint32_t v = 0;
        for (std::int32_t i = static_cast<std::int32_t>(n) - 1; i >= 0; i--) {
            v |= getbit() << i;
        }
        return v;
    }
    bool inalign() noexcept
    {
        if ((buf & 0xff) == 0xff) {
            if (!bytein()) {
                return false;
            }
        }
        ct = 0;
        return true;
    }
    std::ptrdiff_t numbytes() const noexcept { return bp - start; }
};

std::uint32_t frozen_tgt_decode(Bio& bio, TagTree& t, std::uint32_t leafno, std::int32_t threshold) noexcept
{
    TagNode* stk[32];
    std::uint32_t depth = 0;
    std::uint32_t w = t.w, h = t.h;
    std::uint32_t x = leafno % t.w, y = leafno / t.w;
    std::size_t base = 0;
    for (;;) {
        TagNode* node = &t.nodes[base + std::size_t(y) * w + x];
        stk[depth++] = node;
        const std::size_t n = std::size_t(w) * h;
        if (n <= 1) {
            break;
        }
        base += n;
        w = (w + 1) / 2;
        h = (h + 1) / 2;
        x >>= 1;
        y >>= 1;
    }
    // stk[0] is the leaf, stk[depth - 1] the root
    TagNode* node = stk[--depth];
    std::int32_t low = 0;
    for (;;) {
        if (low > node->low) {
            node->low = low;
        } else {
            low = node->low;
        }
        while (low < threshold && low < node->value) {
            if (bio.read(1)) {
                node->value = low;
            } else {
                ++low;
            }
        }
        node->low = low;
        if (depth == 0) {
            break;
        }
        node = stk[--depth];
    }
    return (node->value < threshold) ? 1 : 0;
}


std::uint32_t next(std::uint32_t& state) noexcept
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

std::vector<TagNode> nodes_for(std::uint32_t w, std::uint32_t h)
{
    std::size_t n = 0;
    for (;;) {
        n += std::size_t(w) * h;
        if (w * h <= 1) break;
        w = (w + 1) / 2;
        h = (h + 1) / 2;
    }
    return std::vector<TagNode>(n, TagNode{999, 0});
}

bool equal_bio(const Bio& a, const Bio& b) noexcept
{
    return a.start == b.start && a.end == b.end && a.bp == b.bp && a.buf == b.buf &&
           a.ct == b.ct && a.overrun == b.overrun && a.bit_calls == b.bit_calls;
}

bool equal_nodes(const std::vector<TagNode>& a, const std::vector<TagNode>& b) noexcept
{
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].value != b[i].value || a[i].low != b[i].low) return false;
    }
    return true;
}
}  // namespace

int main()
{
    constexpr std::pair<std::uint32_t, std::uint32_t> shapes[] = {
        {1, 1}, {1, 2}, {2, 1}, {3, 5}, {7, 9}, {16, 16}, {33, 17},
        {1, 1024}, {1024, 1}, {65, 3}, {3, 65}, {129, 127}};
    std::uint32_t random = 0x9e3779b9u;
    std::size_t checks = 0;
    for (std::uint32_t trial = 0; trial < 1024; ++trial) {
        const auto shape = trial < 96 ? shapes[trial % 12] :
            std::pair<std::uint32_t, std::uint32_t>{1 + next(random) % 32, 1 + next(random) % 32};
        const auto [w, h] = shape;
        const std::uint32_t mode = trial % 8;
        const std::uint32_t length = mode == 0 ? 0 : mode == 1 ? 256 : next(random) % 512;
        std::vector<std::uint8_t> bytes(std::max<std::size_t>(1, length));
        for (std::uint32_t i = 0; i < length; ++i) {
            bytes[i] = mode == 1 ? 0 : mode == 2 ? 0xff : mode == 3 ? (i & 1 ? 0 : 0xff) :
                       static_cast<std::uint8_t>(next(random));
        }
        auto a = nodes_for(w, h), b = a;
        TagTree old_tree{a.data(), w, h}, new_tree{b.data(), w, h};
        Bio old_bio{}, new_bio{};
        old_bio.init(bytes.data(), length);
        new_bio.init(bytes.data(), length);
        const std::uint32_t prefix = next(random) % 24;
        (void)old_bio.read(prefix);
        (void)new_bio.read(prefix);
        const std::uint32_t visits = std::min<std::uint32_t>(w * h + 8, 48);
        for (std::uint32_t visit = 0; visit < visits; ++visit) {
            const std::uint32_t leaf = visit % 4 == 0 ? 0 : visit % 4 == 1 ? w * h - 1 :
                                       visit % 4 == 2 ? visit % (w * h) : next(random) % (w * h);
            std::uint32_t threshold = 0;
            while (!frozen_tgt_decode(old_bio, old_tree, leaf, static_cast<std::int32_t>(threshold))) {
                ++threshold;
            }
            const std::uint32_t value = nj2k::detail::tag_tree_value(new_bio, new_tree, leaf);
            ++checks;
            if (threshold != value + 1 || !equal_bio(old_bio, new_bio) || !equal_nodes(a, b)) {
                std::fprintf(stderr, "tag tree mismatch trial %u shape %ux%u leaf %u mode %u length %u: threshold %u value %u\n",
                             trial, w, h, leaf, mode, length, threshold, value);
                return 1;
            }
            // Packet alignment can change byte stuffing and the cursor used by later leaves.
            if (visit % 11 == 10) {
                const bool aligned_old = old_bio.inalign(), aligned_new = new_bio.inalign();
                ++checks;
                if (aligned_old != aligned_new || !equal_bio(old_bio, new_bio)) {
                    std::fprintf(stderr, "tag tree alignment mismatch trial %u leaf %u\n", trial, leaf);
                    return 1;
                }
            }
        }
    }
    std::printf("tag tree: %zu exact value/node/Bio checks, 0 failures\n", checks);
    return 0;
}
