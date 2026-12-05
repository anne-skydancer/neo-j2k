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
#pragma once

#include "tile.h"

namespace nj2k::detail {

// Resolve a zero-bitplane tag-tree value in one root-to-leaf walk. Repeated
// threshold queries cannot read a child until its ancestor's value is known:
// an unresolved ancestor passes the threshold itself down as the child's low.
// Completing each node directly therefore consumes the same bits and leaves
// the same values/lows, including the finite initial value on exhausted input.
// Inclusion trees still use threshold queries; only zero-bitplane values need
// to be resolved completely.
template <class BitReader>
std::uint32_t tag_tree_value(BitReader& bio, TagTree& t, std::uint32_t leafno) noexcept
{
    TagNode* stack[32];
    std::uint32_t depth = 0;
    std::uint32_t w = t.w, h = t.h;
    std::uint32_t x = leafno % w, y = leafno / w;
    std::size_t base = 0;
    for (;;) {
        stack[depth++] = &t.nodes[base + std::size_t(y) * w + x];
        const std::size_t n = std::size_t(w) * h;
        if (n <= 1) break;
        base += n;
        w = (w + 1) / 2;
        h = (h + 1) / 2;
        x >>= 1;
        y >>= 1;
    }
    std::int32_t low = 0;
    for (;;) {
        TagNode* node = stack[--depth];
        if (low < node->low) low = node->low;
        while (low < node->value) {
            if (bio.read(1)) node->value = low;
            else ++low;
        }
        node->low = low;
        if (!depth) return static_cast<std::uint32_t>(node->value);
    }
}

}  // namespace nj2k::detail
