// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)
#include "tiff_ref.h"

#include <algorithm>
#include <cstddef>

#include "common.h"

namespace nj2k::test {

namespace {

bool fail(std::string* why, const char* text)
{
    if (why) {
        *why = text;
    }
    return false;
}

std::uint16_t rd16(const std::vector<std::uint8_t>& b, std::size_t off, bool be) noexcept
{
    return be ? static_cast<std::uint16_t>((std::uint16_t(b[off]) << 8) | b[off + 1])
              : static_cast<std::uint16_t>(b[off] | (std::uint16_t(b[off + 1]) << 8));
}

std::uint32_t rd32(const std::vector<std::uint8_t>& b, std::size_t off, bool be) noexcept
{
    return be ? ((std::uint32_t(b[off]) << 24) | (std::uint32_t(b[off + 1]) << 16) |
                 (std::uint32_t(b[off + 2]) << 8) | std::uint32_t(b[off + 3]))
              : (std::uint32_t(b[off]) | (std::uint32_t(b[off + 1]) << 8) |
                 (std::uint32_t(b[off + 2]) << 16) | (std::uint32_t(b[off + 3]) << 24));
}

bool read_tag_u32s(const std::vector<std::uint8_t>& b, std::size_t entry_off, bool be,
                   std::vector<std::uint32_t>& out)
{
    const std::uint16_t type = rd16(b, entry_off + 2, be);
    const std::uint32_t count = rd32(b, entry_off + 4, be);
    const std::size_t elem_size = type == 1 ? 1 : type == 3 ? 2 : type == 4 ? 4 : 0;
    if (elem_size == 0 || count == 0 || count > (1u << 20)) {
        return false;
    }
    const std::size_t total = elem_size * std::size_t(count);
    const std::size_t val_off = total <= 4 ? (entry_off + 8) : std::size_t(rd32(b, entry_off + 8, be));
    if (val_off > b.size() || b.size() - val_off < total) {
        return false;
    }
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t p = val_off + std::size_t(i) * elem_size;
        out[i] = elem_size == 1 ? b[p] : elem_size == 2 ? rd16(b, p, be) : rd32(b, p, be);
    }
    return true;
}

bool decode_tiff_lzw(const std::uint8_t* src, std::size_t src_len, std::size_t expected_len,
                     std::vector<std::uint8_t>& out)
{
    out.clear();
    out.reserve(expected_len);

    std::vector<std::vector<std::uint8_t>> table;
    table.reserve(4096);
    auto reset_table = [&] {
        table.clear();
        for (int i = 0; i < 256; ++i) {
            table.push_back({static_cast<std::uint8_t>(i)});
        }
        table.emplace_back();  // 256: CLEAR
        table.emplace_back();  // 257: EOI
    };
    reset_table();

    std::size_t pos = 0;
    std::uint32_t bit_buf = 0;
    unsigned bit_cnt = 0;
    unsigned code_bits = 9;
    std::vector<std::uint8_t> old_seq;
    bool have_old = false;

    while (out.size() < expected_len) {
        while (bit_cnt < code_bits && pos < src_len) {
            bit_buf = (bit_buf << 8) | src[pos++];
            bit_cnt += 8;
        }
        if (bit_cnt < code_bits) {
            break;
        }
        bit_cnt -= code_bits;
        const std::uint32_t code = (bit_buf >> bit_cnt) & ((1u << code_bits) - 1u);
        if (code == 257u) {
            break;
        }
        if (code == 256u) {
            reset_table();
            code_bits = 9;
            old_seq.clear();
            have_old = false;
            continue;
        }
        if (!have_old) {
            if (code >= table.size()) {
                return false;
            }
            old_seq = table[code];
            out.insert(out.end(), old_seq.begin(), old_seq.end());
            have_old = true;
            continue;
        }
        std::vector<std::uint8_t> seq;
        if (code < table.size()) {
            seq = table[code];
            out.insert(out.end(), seq.begin(), seq.end());
            if (table.size() < 4096 && !seq.empty()) {
                std::vector<std::uint8_t> entry = old_seq;
                entry.push_back(seq[0]);
                table.push_back(std::move(entry));
            }
        } else if (code == table.size() && !old_seq.empty()) {
            seq = old_seq;
            seq.push_back(old_seq[0]);
            out.insert(out.end(), seq.begin(), seq.end());
            if (table.size() < 4096) {
                table.push_back(seq);
            }
        } else {
            return false;
        }
        old_seq = std::move(seq);
        if (table.size() == 511) {
            code_bits = 10;
        } else if (table.size() == 1023) {
            code_bits = 11;
        } else if (table.size() == 2047) {
            code_bits = 12;
        }
    }
    if (out.size() < expected_len) {
        return false;
    }
    out.resize(expected_len);
    return true;
}

}  // namespace

std::optional<TiffRgb8> read_tiff_rgb8(const std::string& path, std::string* why)
{
    const auto bytes = read_file(path);
    if (!bytes) {
        fail(why, "cannot read the file");
        return std::nullopt;
    }
    const auto& b = *bytes;
    if (b.size() < 8) {
        fail(why, "not a TIFF file");
        return std::nullopt;
    }
    const bool be = b[0] == 'M' && b[1] == 'M';
    if (!be && !(b[0] == 'I' && b[1] == 'I')) {
        fail(why, "bad TIFF byte order");
        return std::nullopt;
    }
    if (rd16(b, 2, be) != 42u) {
        fail(why, "bad TIFF magic");
        return std::nullopt;
    }
    const std::size_t ifd = rd32(b, 4, be);
    if (ifd > b.size() || b.size() - ifd < 2) {
        fail(why, "IFD out of bounds");
        return std::nullopt;
    }
    const std::uint16_t num_entries = rd16(b, ifd, be);
    if (b.size() - (ifd + 2) < std::size_t(num_entries) * 12) {
        fail(why, "IFD entries truncated");
        return std::nullopt;
    }

    std::uint32_t width = 0, height = 0, compression = 1, photo = 0, spp = 1, rps = 0, planar = 1, predictor = 1;
    std::vector<std::uint32_t> bps, strip_offsets, strip_counts;
    for (std::uint16_t i = 0; i < num_entries; ++i) {
        const std::size_t e = ifd + 2 + std::size_t(i) * 12;
        const std::uint16_t tag = rd16(b, e, be);
        std::vector<std::uint32_t> vals;
        if (!read_tag_u32s(b, e, be, vals)) {
            continue;
        }
        switch (tag) {
        case 256: width = vals[0]; break;
        case 257: height = vals[0]; break;
        case 258: bps = std::move(vals); break;
        case 259: compression = vals[0]; break;
        case 262: photo = vals[0]; break;
        case 273: strip_offsets = std::move(vals); break;
        case 277: spp = vals[0]; break;
        case 278: rps = vals[0]; break;
        case 279: strip_counts = std::move(vals); break;
        case 284: planar = vals[0]; break;
        case 317: predictor = vals[0]; break;
        default: break;
        }
    }
    if (width == 0 || height == 0 || width > 16384 || height > 16384) {
        fail(why, "invalid TIFF dimensions");
        return std::nullopt;
    }
    if (photo != 2 || spp != 3 || planar != 1 || bps.size() != 3 || bps[0] != 8 || bps[1] != 8 || bps[2] != 8) {
        fail(why, "unsupported TIFF pixel layout (expected 8-bit chunky RGB)");
        return std::nullopt;
    }
    if ((compression != 1 && compression != 5) || (predictor != 1 && predictor != 2)) {
        fail(why, "unsupported TIFF compression or predictor");
        return std::nullopt;
    }
    if (rps == 0) {
        rps = height;
    }
    if (strip_offsets.empty() || strip_offsets.size() != strip_counts.size()) {
        fail(why, "missing TIFF strip tables");
        return std::nullopt;
    }

    TiffRgb8 out;
    out.width = static_cast<int>(width);
    out.height = static_cast<int>(height);
    out.rgb.reserve(std::size_t(width) * std::size_t(height) * 3);

    std::vector<std::uint8_t> strip;
    for (std::size_t s = 0; s < strip_offsets.size(); ++s) {
        const std::uint32_t row0 = static_cast<std::uint32_t>(s) * rps;
        if (row0 >= height) {
            break;
        }
        const std::uint32_t rows = std::min(rps, height - row0);
        const std::size_t raw_len = std::size_t(rows) * std::size_t(width) * 3;
        const std::size_t off = strip_offsets[s];
        const std::size_t cnt = strip_counts[s];
        if (off > b.size() || b.size() - off < cnt) {
            fail(why, "TIFF strip out of bounds");
            return std::nullopt;
        }
        if (compression == 1) {
            if (cnt < raw_len) {
                fail(why, "uncompressed TIFF strip truncated");
                return std::nullopt;
            }
            strip.assign(b.begin() + static_cast<std::ptrdiff_t>(off),
                         b.begin() + static_cast<std::ptrdiff_t>(off + raw_len));
        } else if (!decode_tiff_lzw(b.data() + off, cnt, raw_len, strip)) {
            fail(why, "TIFF LZW decode failed");
            return std::nullopt;
        }
        if (predictor == 2) {
            const std::size_t row_bytes = std::size_t(width) * 3;
            for (std::uint32_t r = 0; r < rows; ++r) {
                std::uint8_t* row = strip.data() + std::size_t(r) * row_bytes;
                for (std::size_t x = 3; x < row_bytes; ++x) {
                    row[x] = static_cast<std::uint8_t>((row[x] + row[x - 3]) & 0xFFu);
                }
            }
        }
        out.rgb.insert(out.rgb.end(), strip.begin(), strip.end());
    }
    if (out.rgb.size() != std::size_t(width) * std::size_t(height) * 3) {
        fail(why, "TIFF decoded row count mismatch");
        return std::nullopt;
    }
    return out;
}

}  // namespace nj2k::test
