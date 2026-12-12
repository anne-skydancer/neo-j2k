// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)
//
// Minimal baseline TIFF reader for the ISO/IEC 15444-4 Annex G JP2 reference images
// (openjpeg-data baseline/conformance/jp2_1.tif .. jp2_9.tif): 8-bit chunky RGB strips,
// big- or little-endian ('MM'/'II'), uncompressed (Compression = 1) or MSB-first TIFF LZW
// (Compression = 5) with optional horizontal differencing (Predictor = 2).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace nj2k::test {

struct TiffRgb8 {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;  // width * height * 3 interleaved RGB bytes, top row first
};

std::optional<TiffRgb8> read_tiff_rgb8(const std::string& path, std::string* why = nullptr);

}  // namespace nj2k::test
