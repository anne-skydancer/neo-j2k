// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)
//
// nj2k_conformance: ISO/IEC 15444-4:2024 (ITU-T Rec. T.803, 02/2024) conformance qualification:
//   - class0:   Class 0 decoding, Profiles 0 and 1 (Tables C.4 and C.5, 26 test points across 23 streams)
//   - class1:   Class 1 decoding, Profiles 0 and 1 (Tables C.6 and C.7, 23 streams; plus 4T executor parity for neoj2k)
//   - class1hf: Class 1HF high-fidelity decoding (Table C.8, hifi_p1_02.j2k when present in --data; exit 77 when absent)
//   - jp2:      Annex G JP2 file-format reader qualification (file1.jp2 .. file9.jp2 box/codestream decode, cdef channel
//               mapping on file2.jp2, and Table G.1 pixel tolerances against jp2_1/4/6/9.tif for in-scope colourspaces)
//   - encoder:  Annex D Part 1 encoder qualification across the supported operating envelope (odd dimensions, 1..4
//               components, reversible 5/3 and multi-layer irreversible 9/7, 1T/4T byte identity, marker structure,
//               and reference-decoder interoperability)
//   - all:      Runs class0, class1, class1hf (skipped cleanly if absent), jp2, and encoder
//
//   nj2k_conformance [--a SPEC] [--data DIR] [--mode plain|strict|viewer] [--suite class1|class0|class1hf|jp2|encoder|all]
// Exit status: 0 all pass, 1 a failure, 77 the requested dataset files are missing (CTest reports a skip).
#include <neoj2k/neoj2k.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "common.h"
#include "decoder.h"
#include "j2k_scan.h"
#include "pgx.h"
#include "thread_pool.h"
#include "tiff_ref.h"

using namespace nj2k::test;

namespace {

struct Class1Case {
    const char* input;
    int reduce;
    const char* reference;  // <reference>_<c>.pgx
    std::vector<double> peak, mse;
};

struct Class0Case {
    const char* label;
    const char* input;
    int reduce;
    std::size_t comp;       // component index compared (0, except p0_13 where c0p0_13.pgx is component 1)
    const char* reference;  // <reference>.pgx
    double peak, mse;
};

// T.803 (02/2024) Class 1 limits (Tables C.6 & C.7). Where OpenJPEG's list differs, T.803 wins:
// c1p1_05 component 1 MSE limit is 9.716 (OpenJPEG lists 9.816), and p0_05 / p1_03 follow 2024 T.803.
const std::vector<Class1Case>& class1_cases()
{
    static const std::vector<Class1Case> c = {
        {"p0_01.j2k", 0, "c1p0_01", {0}, {0}},
        {"p0_02.j2k", 0, "c1p0_02", {0}, {0}},
        {"p0_03.j2k", 0, "c1p0_03", {0}, {0}},
        {"p0_04.j2k", 0, "c1p0_04", {5, 4, 6}, {0.776, 0.626, 1.070}},
        {"p0_05.j2k", 0, "c1p0_05", {2, 2, 2, 0}, {0.319, 0.323, 0.317, 0}},
        {"p0_06.j2k", 0, "c1p0_06", {635, 403, 378, 0}, {11287, 6124, 3968, 0}},
        {"p0_07.j2k", 0, "c1p0_07", {0, 0, 0}, {0, 0, 0}},
        {"p0_08.j2k", 1, "c1p0_08", {0, 0, 0}, {0, 0, 0}},
        {"p0_09.j2k", 0, "c1p0_09", {0}, {0}},
        {"p0_10.j2k", 0, "c1p0_10", {0, 0, 0}, {0, 0, 0}},
        {"p0_11.j2k", 0, "c1p0_11", {0}, {0}},
        {"p0_12.j2k", 0, "c1p0_12", {0}, {0}},
        {"p0_13.j2k", 0, "c1p0_13", {0, 0, 0, 0}, {0, 0, 0, 0}},
        {"p0_14.j2k", 0, "c1p0_14", {0, 0, 0}, {0, 0, 0}},
        {"p0_15.j2k", 0, "c1p0_15", {0}, {0}},
        {"p0_16.j2k", 0, "c1p0_16", {0}, {0}},
        {"p1_01.j2k", 0, "c1p1_01", {0}, {0}},
        {"p1_02.j2k", 0, "c1p1_02", {5, 4, 6}, {0.765, 0.616, 1.051}},
        {"p1_03.j2k", 0, "c1p1_03", {2, 2, 1, 0}, {0.311, 0.280, 0.267, 0}},
        {"p1_04.j2k", 0, "c1p1_04", {624}, {3080}},
        {"p1_05.j2k", 0, "c1p1_05", {40, 40, 40}, {8.458, 9.716, 10.154}},
        {"p1_06.j2k", 0, "c1p1_06", {2, 2, 2}, {0.6, 0.6, 0.6}},
        {"p1_07.j2k", 0, "c1p1_07", {0, 0}, {0, 0}},
    };
    return c;
}

// T.803 (02/2024) Class 0 limits (Tables C.4 & C.5).
// Class 0 decodes component 0 alone (no inverse MCT: Table A.1 caps Class 0 at 1 output component),
// compares the upper-left reference window (up to 128x128), and downshifts >8-bit components to 8 bits.
const std::vector<Class0Case>& class0_cases()
{
    static const std::vector<Class0Case> c = {
        {"c0p0_01",   "p0_01.j2k", 0, 0, "c0p0_01",   0,   0.0},
        {"c0p0_02",   "p0_02.j2k", 0, 0, "c0p0_02",   0,   0.0},
        {"c0p0_03r0", "p0_03.j2k", 0, 0, "c0p0_03r0", 0,   0.0},
        {"c0p0_03r1", "p0_03.j2k", 1, 0, "c0p0_03r1", 0,   0.0},
        {"c0p0_04",   "p0_04.j2k", 3, 0, "c0p0_04",   33,  55.8},
        {"c0p0_05",   "p0_05.j2k", 3, 0, "c0p0_05",   54,  68.0},
        {"c0p0_06",   "p0_06.j2k", 3, 0, "c0p0_06",   109, 743.0},
        {"c0p0_07",   "p0_07.j2k", 0, 0, "c0p0_07",   10,  0.34},
        {"c0p0_08",   "p0_08.j2k", 5, 0, "c0p0_08",   7,   6.72},
        {"c0p0_09",   "p0_09.j2k", 2, 0, "c0p0_09",   4,   1.47},
        {"c0p0_10",   "p0_10.j2k", 0, 0, "c0p0_10",   10,  2.84},
        {"c0p0_11",   "p0_11.j2k", 0, 0, "c0p0_11",   0,   0.0},
        {"c0p0_12",   "p0_12.j2k", 0, 0, "c0p0_12",   0,   0.0},
        {"c0p0_13",   "p0_13.j2k", 0, 0, "c0p0_13",   0,   0.0},
        {"c0p0_14",   "p0_14.j2k", 2, 0, "c0p0_14",   0,   0.0},
        {"c0p0_15r0", "p0_15.j2k", 0, 0, "c0p0_15r0", 0,   0.0},
        {"c0p0_15r1", "p0_15.j2k", 1, 0, "c0p0_15r1", 0,   0.0},
        {"c0p0_16",   "p0_16.j2k", 0, 0, "c0p0_16",   0,   0.0},
        {"c0p1_01",   "p1_01.j2k", 0, 0, "c0p1_01",   0,   0.0},
        {"c0p1_02",   "p1_02.j2k", 3, 0, "c0p1_02",   35,  74.0},
        {"c0p1_03",   "p1_03.j2k", 3, 0, "c0p1_03",   28,  18.8},
        {"c0p1_04r0", "p1_04.j2k", 0, 0, "c0p1_04r0", 2,   0.550},
        {"c0p1_04r3", "p1_04.j2k", 3, 0, "c0p1_04r3", 128, 2042.0},
        {"c0p1_05",   "p1_05.j2k", 4, 0, "c0p1_05",   128, 16384.0},
        {"c0p1_06",   "p1_06.j2k", 1, 0, "c0p1_06",   128, 16384.0},
        {"c0p1_07",   "p1_07.j2k", 0, 0, "c0p1_07",   0,   0.0},
    };
    return c;
}

// Native stream decode with an optional host executor (and optional dparameters flags), for 4T parity
// and raw-vs-cdef JP2 verification when testing neo-j2k.
struct NativeMem {
    const NJ2K_BYTE* data = nullptr;
    NJ2K_SIZE_T size = 0;
    NJ2K_OFF_T off = 0;
};

NJ2K_SIZE_T native_read(void* out, NJ2K_SIZE_T bytes, void* user)
{
    auto* m = static_cast<NativeMem*>(user);
    if (m->off < 0 || static_cast<NJ2K_SIZE_T>(m->off) >= m->size) {
        m->off = static_cast<NJ2K_OFF_T>(m->size);
        return static_cast<NJ2K_SIZE_T>(-1);
    }
    const NJ2K_SIZE_T left = m->size - static_cast<NJ2K_SIZE_T>(m->off);
    const NJ2K_SIZE_T n = bytes < left ? bytes : left;
    std::memcpy(out, m->data + m->off, n);
    m->off += static_cast<NJ2K_OFF_T>(n);
    return n;
}

NJ2K_OFF_T native_skip(NJ2K_OFF_T bytes, void* user)
{
    auto* m = static_cast<NativeMem*>(user);
    if (bytes < 0 && -bytes > m->off) {
        return -1;
    }
    m->off += bytes;
    if (static_cast<NJ2K_SIZE_T>(m->off) > m->size) {
        m->off = static_cast<NJ2K_OFF_T>(m->size);
    }
    return bytes;
}

NJ2K_BOOL native_seek(NJ2K_OFF_T pos, void* user)
{
    auto* m = static_cast<NativeMem*>(user);
    if (pos < 0 || static_cast<NJ2K_SIZE_T>(pos) > m->size) {
        return NJ2K_FALSE;
    }
    m->off = pos;
    return NJ2K_TRUE;
}

Outcome decode_native_neoj2k(const std::vector<std::uint8_t>& bytes, int reduce, bool jp2, Mode mode,
                             const nj2k_executor_t* exec, NJ2K_UINT32 dparam_flags = 0)
{
    Outcome out;
    nj2k_codec_t* codec = nj2k_create_decompress(jp2 ? NJ2K_CODEC_JP2 : NJ2K_CODEC_J2K);
    if (!codec) {
        out.stage = "codec";
        return out;
    }
    nj2k_dparameters_t p;
    nj2k_set_default_decoder_parameters(&p);
    p.cp_reduce = static_cast<NJ2K_UINT32>(reduce);
    p.flags |= dparam_flags;
    if (!nj2k_setup_decoder(codec, &p)) {
        nj2k_destroy_codec(codec);
        out.stage = "setup";
        return out;
    }
    nj2k_decoder_set_strict_mode(codec, mode == Mode::Strict ? NJ2K_TRUE : NJ2K_FALSE);
    if (exec && !nj2k_decoder_set_executor(codec, exec)) {
        nj2k_destroy_codec(codec);
        out.stage = "executor";
        return out;
    }
    NativeMem mem{bytes.data(), bytes.size(), 0};
    nj2k_stream_t* stream = nj2k_stream_create(NJ2K_J2K_STREAM_CHUNK_SIZE, NJ2K_TRUE);
    if (!stream) {
        nj2k_destroy_codec(codec);
        out.stage = "stream";
        return out;
    }
    nj2k_stream_set_user_data(stream, &mem, nullptr);
    nj2k_stream_set_user_data_length(stream, bytes.size());
    nj2k_stream_set_read_function(stream, native_read);
    nj2k_stream_set_skip_function(stream, native_skip);
    nj2k_stream_set_seek_function(stream, native_seek);

    nj2k_image_t* img = nullptr;
    if (!nj2k_read_header(stream, codec, &img)) {
        if (img) {
            nj2k_image_destroy(img);
        }
        nj2k_stream_destroy(stream);
        nj2k_destroy_codec(codec);
        out.stage = "header";
        return out;
    }
    if (!nj2k_decode(codec, stream, img)) {
        nj2k_image_destroy(img);
        nj2k_stream_destroy(stream);
        nj2k_destroy_codec(codec);
        out.stage = "decode";
        return out;
    }
    nj2k_end_decompress(codec, stream);

    out.ok = true;
    out.x0 = img->x0;
    out.y0 = img->y0;
    out.x1 = img->x1;
    out.y1 = img->y1;
    out.numcomps = img->numcomps;
    out.color_space = img->color_space;
    out.comps.resize(img->numcomps);
    out.planes.resize(img->numcomps);
    for (NJ2K_UINT32 c = 0; c < img->numcomps; ++c) {
        const auto& ic = img->comps[c];
        out.comps[c] = Component{ic.w, ic.h, ic.dx, ic.dy, ic.x0, ic.y0, ic.prec, ic.sgnd, ic.factor, ic.resno_decoded};
        const std::size_t n = std::size_t(ic.w) * std::size_t(ic.h);
        if (ic.data && n > 0) {
            out.planes[c].assign(ic.data, ic.data + n);
        }
    }
    nj2k_image_destroy(img);
    nj2k_stream_destroy(stream);
    nj2k_destroy_codec(codec);
    return out;
}

int run_class1(Backend& backend, const std::string& spec, const std::string& data, Mode mode)
{
    if (data.empty() || !read_file(join_path(data, "input/conformance/p0_01.j2k"))) {
        std::printf("nj2k_conformance: no conformance data under '%s' (run tools/fetch_testdata.py): skipped\n",
                    data.c_str());
        return 77;
    }
    const bool check_4t = (spec == "neoj2k" && mode != Mode::Viewer);
    ThreadPool pool(check_4t ? 3 : 0);
    const nj2k_executor_t exec = pool.executor(4);

    int pass = 0, fail = 0;
    for (const Class1Case& t : class1_cases()) {
        const auto bytes = read_file(join_path(data, std::string("input/conformance/") + t.input));
        if (!bytes) {
            std::printf("FAIL %s: input missing\n", t.input);
            ++fail;
            continue;
        }
        Request rq;
        rq.data = bytes->data();
        rq.size = bytes->size();
        rq.reduce = t.reduce;
        rq.mode = mode;
        rq.capture = true;
        const Outcome o = backend.decode(rq);
        if (!o.ok) {
            std::printf("FAIL %s r%d: not decoded (%s: %s)\n", t.input, t.reduce, o.stage.c_str(), o.last_error.c_str());
            ++fail;
            continue;
        }
        bool ok = true;
        if (check_4t) {
            const Outcome o4 = decode_native_neoj2k(*bytes, t.reduce, false, mode, &exec);
            if (!o4.ok || o4.planes != o.planes) {
                std::printf("FAIL %s r%d: 4T executor output differs from 1T\n", t.input, t.reduce);
                ok = false;
            }
        }
        for (std::size_t c = 0; c < t.peak.size(); ++c) {
            const std::string ref = join_path(data, std::string("baseline/conformance/") + t.reference + "_" +
                                                        std::to_string(c) + ".pgx");
            std::string why;
            const auto pgx = read_pgx(ref, &why);
            if (!pgx) {
                std::printf("FAIL %s c%zu: reference %s: %s\n", t.input, c, ref.c_str(), why.c_str());
                ok = false;
                continue;
            }
            if (c >= o.comps.size() || int(o.comps[c].w) != pgx->width || int(o.comps[c].h) != pgx->height) {
                std::printf("FAIL %s c%zu: decoded size differs from the reference %dx%d\n", t.input, c, pgx->width,
                            pgx->height);
                ok = false;
                continue;
            }
            long long peak = 0;
            double se = 0;
            const auto& plane = o.planes[c];
            for (std::size_t i = 0; i < plane.size(); ++i) {
                long long d = static_cast<long long>(plane[i]) - pgx->samples[i];
                d = d < 0 ? -d : d;
                peak = d > peak ? d : peak;
                se += double(d) * double(d);
            }
            const double mse = se / double(plane.size());
            const bool pass_c = double(peak) <= t.peak[c] && mse <= t.mse[c] + 1e-9;
            std::printf("%s %s c%zu: %ux%u peak %lld (limit %g) mse %.4f (limit %g)\n", pass_c ? "pass" : "FAIL",
                        t.input, c, o.comps[c].w, o.comps[c].h, peak, t.peak[c], mse, t.mse[c]);
            ok = ok && pass_c;
        }
        ok ? ++pass : ++fail;
    }
    std::printf("class 1 conformance, %s%s, %s mode: %d of %zu pass\n", backend.name().c_str(),
                check_4t ? " (1T+4T)" : "", mode_name(mode), pass, class1_cases().size());
    return fail ? 1 : 0;
}

int run_class0(Backend& backend, const std::string& data, Mode mode)
{
    if (data.empty() || !read_file(join_path(data, "baseline/conformance/c0p0_01.pgx"))) {
        std::printf("nj2k_conformance: no class 0 baseline data under '%s' (run tools/fetch_testdata.py): skipped\n",
                    data.c_str());
        return 77;
    }
    int pass = 0, fail = 0;
    for (const Class0Case& t : class0_cases()) {
        const auto bytes = read_file(join_path(data, std::string("input/conformance/") + t.input));
        if (!bytes) {
            std::printf("FAIL %s (%s): input missing\n", t.label, t.input);
            ++fail;
            continue;
        }
        Request rq;
        rq.data = bytes->data();
        rq.size = bytes->size();
        rq.reduce = t.reduce;
        rq.mode = mode;
        rq.capture = true;
        rq.single_component = static_cast<int>(t.comp);
        const Outcome o = backend.decode(rq);
        if (!o.ok) {
            std::printf("FAIL %s (%s r%d): not decoded (%s: %s)\n", t.label, t.input, t.reduce, o.stage.c_str(),
                        o.last_error.c_str());
            ++fail;
            continue;
        }
        const std::string ref = join_path(data, std::string("baseline/conformance/") + t.reference + ".pgx");
        std::string why;
        const auto pgx = read_pgx(ref, &why);
        if (!pgx) {
            std::printf("FAIL %s: reference %s: %s\n", t.label, ref.c_str(), why.c_str());
            ++fail;
            continue;
        }
        if (o.comps.empty() || int(o.comps[0].w) < pgx->width || int(o.comps[0].h) < pgx->height) {
            std::printf("FAIL %s: decoded component %zu is smaller than reference %dx%d\n", t.label, t.comp,
                        pgx->width, pgx->height);
            ++fail;
            continue;
        }
        const auto& comp = o.comps[0];
        const auto& plane = o.planes[0];
        const int shift = int(comp.prec) > pgx->depth ? (int(comp.prec) - pgx->depth) : 0;
        const std::int32_t low = pgx->is_signed ? -(1 << (pgx->depth - 1)) : 0;
        const std::int32_t high = pgx->is_signed ? ((1 << (pgx->depth - 1)) - 1) : ((1 << pgx->depth) - 1);

        long long peak = 0;
        double se = 0;
        for (int y = 0; y < pgx->height; ++y) {
            for (int x = 0; x < pgx->width; ++x) {
                std::int32_t s = plane[std::size_t(y) * comp.w + std::size_t(x)];
                if (shift > 0) {
                    s = std::clamp(s >> shift, low, high);
                }
                long long d = static_cast<long long>(s) - pgx->samples[std::size_t(y) * std::size_t(pgx->width) + std::size_t(x)];
                d = d < 0 ? -d : d;
                peak = d > peak ? d : peak;
                se += double(d) * double(d);
            }
        }
        const double mse = se / double(std::size_t(pgx->width) * std::size_t(pgx->height));
        const bool ok = double(peak) <= t.peak && mse <= t.mse + 1e-9;
        std::printf("%s %s (%s r%d c%zu): %dx%d peak %lld (limit %g) mse %.4f (limit %g)\n", ok ? "pass" : "FAIL",
                    t.label, t.input, t.reduce, t.comp, pgx->width, pgx->height, peak, t.peak, mse, t.mse);
        ok ? ++pass : ++fail;
    }
    std::printf("class 0 conformance, %s, %s mode: %d of %zu pass\n", backend.name().c_str(), mode_name(mode), pass,
                class0_cases().size());
    return fail ? 1 : 0;
}

int run_class1hf(Backend& backend, const std::string& spec, const std::string& data, Mode mode, bool allow_skip_zero)
{
    const std::string in_path = join_path(data, "input/conformance/hifi_p1_02.j2k");
    const auto bytes = data.empty() ? std::nullopt : read_file(in_path);
    if (!bytes) {
        std::printf("nj2k_conformance: optional Class 1HF stream '%s' not present: skipped\n", in_path.c_str());
        return allow_skip_zero ? 0 : 77;
    }
    Request rq;
    rq.data = bytes->data();
    rq.size = bytes->size();
    rq.reduce = 0;
    rq.mode = mode;
    rq.capture = true;
    const Outcome o = backend.decode(rq);
    if (!o.ok) {
        std::printf("FAIL hifi_p1_02.j2k: not decoded (%s: %s)\n", o.stage.c_str(), o.last_error.c_str());
        return 1;
    }
    bool ok = true;
    if (spec == "neoj2k" && mode != Mode::Viewer) {
        ThreadPool pool(3);
        const nj2k_executor_t exec = pool.executor(4);
        const Outcome o4 = decode_native_neoj2k(*bytes, 0, false, mode, &exec);
        if (!o4.ok || o4.planes != o.planes) {
            std::printf("FAIL hifi_p1_02.j2k: 4T executor output differs from 1T\n");
            ok = false;
        }
    }
    const double peak_lim[3] = {43.0, 33.0, 38.0};
    const double mse_lim[3] = {80.0, 62.0, 72.0};
    for (std::size_t c = 0; c < 3; ++c) {
        std::string ref = join_path(data, "baseline/conformance/hifi_02-" + std::to_string(c) + ".pgx");
        std::string why;
        auto pgx = read_pgx(ref, &why);
        if (!pgx) {
            ref = join_path(data, "baseline/conformance/hifi_02_" + std::to_string(c) + ".pgx");
            pgx = read_pgx(ref, &why);
        }
        if (!pgx) {
            std::printf("FAIL hifi_p1_02.j2k c%zu: reference missing (%s)\n", c, why.c_str());
            ok = false;
            continue;
        }
        if (c >= o.comps.size() || int(o.comps[c].w) != pgx->width || int(o.comps[c].h) != pgx->height) {
            std::printf("FAIL hifi_p1_02.j2k c%zu: decoded size differs from reference %dx%d\n", c, pgx->width,
                        pgx->height);
            ok = false;
            continue;
        }
        long long peak = 0;
        double se = 0;
        const auto& plane = o.planes[c];
        for (std::size_t i = 0; i < plane.size(); ++i) {
            long long d = static_cast<long long>(plane[i]) - pgx->samples[i];
            d = d < 0 ? -d : d;
            peak = d > peak ? d : peak;
            se += double(d) * double(d);
        }
        const double mse = se / double(plane.size());
        const bool pass_c = double(peak) <= peak_lim[c] && mse <= mse_lim[c] + 1e-9;
        std::printf("%s hifi_p1_02.j2k c%zu: %ux%u peak %lld (limit %g) mse %.4f (limit %g)\n", pass_c ? "pass" : "FAIL",
                    c, o.comps[c].w, o.comps[c].h, peak, peak_lim[c], mse, mse_lim[c]);
        ok = ok && pass_c;
    }
    std::printf("class 1HF conformance, %s: %s\n", backend.name().c_str(), ok ? "1 of 1 pass" : "FAIL");
    return ok ? 0 : 1;
}

struct Jp2Case {
    int id;
    std::uint32_t w, h, comps, prec;
    bool in_scope_pixels;  // true: direct sRGB/greyscale/palette pixel check vs jp2_<id>.tif; false: ICC/sYCC host colourspace
    const char* note;
};

int run_jp2(Backend& backend, const std::string& spec, const std::string& data, Mode mode)
{
    if (data.empty() || !read_file(join_path(data, "baseline/conformance/jp2_1.tif"))) {
        std::printf("nj2k_conformance: no Annex G JP2 baseline data under '%s' (run tools/fetch_testdata.py): skipped\n",
                    data.c_str());
        return 77;
    }
    static const Jp2Case cases[] = {
        {1, 768, 512, 3, 8,  true,  "enumcs=16 sRGB"},
        {2, 480, 640, 3, 8,  false, "enumcs=18 sYCC + cdef reordering (host colour conversion)"},
        {3, 480, 640, 3, 8,  false, "enumcs=18 sYCC (host colour conversion)"},
        {4, 768, 512, 1, 8,  true,  "enumcs=17 greyscale 8-bit"},
        {5, 768, 512, 3, 8,  false, "meth=2 Restricted ICC (host ICC conversion)"},
        {6, 768, 512, 1, 12, true,  "enumcs=17 greyscale 12-bit"},
        {7, 480, 640, 3, 16, false, "meth=2 Restricted ICC 16-bit (host ICC conversion)"},
        {8, 700, 400, 1, 8,  false, "meth=2 Restricted ICC mono + trailing xml (host ICC conversion)"},
        {9, 768, 512, 3, 8,  true,  "256-entry pclr+cmap palette -> 3-channel sRGB"},
    };
    const bool check_native = (spec == "neoj2k" && mode != Mode::Viewer);
    ThreadPool pool(check_native ? 3 : 0);
    const nj2k_executor_t exec = pool.executor(4);

    int pass = 0, fail = 0;
    for (const Jp2Case& t : cases) {
        const std::string name = "file" + std::to_string(t.id) + ".jp2";
        const auto bytes = read_file(join_path(data, "input/conformance/" + name));
        if (!bytes) {
            std::printf("FAIL %s: input missing\n", name.c_str());
            ++fail;
            continue;
        }
        Request rq;
        rq.data = bytes->data();
        rq.size = bytes->size();
        rq.reduce = 0;
        rq.mode = mode;
        rq.jp2 = true;
        rq.capture = true;
        const Outcome o = backend.decode(rq);
        if (!o.ok) {
            std::printf("FAIL %s: not decoded (%s: %s)\n", name.c_str(), o.stage.c_str(), o.last_error.c_str());
            ++fail;
            continue;
        }
        bool ok = (o.comps.size() == t.comps && o.comps[0].w == t.w && o.comps[0].h == t.h && o.comps[0].prec == t.prec);
        if (!ok) {
            std::printf("FAIL %s: geometry %ux%u c%zu prec %u (expected %ux%u c%u prec %u)\n", name.c_str(),
                        o.comps.empty() ? 0u : o.comps[0].w, o.comps.empty() ? 0u : o.comps[0].h, o.comps.size(),
                        o.comps.empty() ? 0u : o.comps[0].prec, t.w, t.h, t.comps, t.prec);
        }
        if (ok && check_native) {
            const Outcome o4 = decode_native_neoj2k(*bytes, 0, true, mode, &exec);
            if (!o4.ok || o4.planes != o.planes) {
                std::printf("FAIL %s: 4T executor output differs from 1T\n", name.c_str());
                ok = false;
            }
            if (t.id == 2) {
                // file2.jp2 carries cdef [(0->3),(1->2),(2->1)], reversing codestream plane order (2, 1, 0)
                const Outcome raw =
                    decode_native_neoj2k(*bytes, 0, true, mode, nullptr, NJ2K_DPARAMETERS_IGNORE_PCLR_CMAP_CDEF_FLAG);
                if (!raw.ok || raw.planes.size() != 3 || o.planes[0] != raw.planes[2] || o.planes[1] != raw.planes[1] ||
                    o.planes[2] != raw.planes[0]) {
                    std::printf("FAIL %s: cdef channel association reordering mismatch\n", name.c_str());
                    ok = false;
                }
            }
        }
        if (ok && t.in_scope_pixels) {
            const std::string tif_path =
                join_path(data, "baseline/conformance/jp2_" + std::to_string(t.id) + ".tif");
            std::string why;
            const auto tif = read_tiff_rgb8(tif_path, &why);
            if (!tif || tif->width != int(t.w) || tif->height != int(t.h)) {
                std::printf("FAIL %s: reference %s: %s\n", name.c_str(), tif_path.c_str(),
                            why.empty() ? "dimension mismatch" : why.c_str());
                ok = false;
            } else {
                const int shift = t.prec > 8 ? int(t.prec - 8) : 0;
                long long max_peak = 0;
                double max_mse = 0.0;
                for (std::size_t ch = 0; ch < 3; ++ch) {
                    const auto& plane = o.planes[t.comps == 1 ? 0 : ch];
                    long long peak = 0;
                    double se = 0.0;
                    for (std::size_t i = 0; i < plane.size(); ++i) {
                        std::int32_t s = plane[i];
                        if (shift > 0) {
                            s = std::clamp((s + (1 << (shift - 1))) >> shift, 0, 255);
                        }
                        long long d = static_cast<long long>(s) - tif->rgb[i * 3 + ch];
                        d = d < 0 ? -d : d;
                        peak = d > peak ? d : peak;
                        se += double(d) * double(d);
                    }
                    const double mse = se / double(plane.size());
                    max_peak = std::max(max_peak, peak);
                    max_mse = std::max(max_mse, mse);
                }
                // T.803 Annex G Table G.1 limits for file1, file4, file6, file9: peak <= 4, MSE <= 1.0
                const bool pix_ok = (max_peak <= 4 && max_mse <= 1.0 + 1e-9);
                std::printf("%s %s: %ux%u (%s) peak %lld (limit 4) mse %.4f (limit 1)\n", pix_ok ? "pass" : "FAIL",
                            name.c_str(), t.w, t.h, t.note, max_peak, max_mse);
                ok = ok && pix_ok;
            }
        } else if (ok) {
            std::printf("pass %s: %ux%u c%u %u-bit box+codestream decode verified (%s)\n", name.c_str(), t.w, t.h,
                        t.comps, t.prec, t.note);
        }
        ok ? ++pass : ++fail;
    }
    std::printf("Annex G JP2 conformance, %s: %d of %zu pass\n", backend.name().c_str(), pass, std::size(cases));
    return fail ? 1 : 0;
}

struct NativeWriteSink {
    std::vector<std::uint8_t>* out = nullptr;
    std::size_t pos = 0;
};

NJ2K_SIZE_T native_write(void* buf, NJ2K_SIZE_T n, void* user)
{
    auto* s = static_cast<NativeWriteSink*>(user);
    if (s->pos + n > s->out->size()) {
        s->out->resize(s->pos + n);
    }
    std::memcpy(s->out->data() + s->pos, buf, n);
    s->pos += n;
    return n;
}

NJ2K_OFF_T native_write_skip(NJ2K_OFF_T n, void* user)
{
    auto* s = static_cast<NativeWriteSink*>(user);
    const NJ2K_OFF_T to = static_cast<NJ2K_OFF_T>(s->pos) + n;
    if (to < 0) {
        return -1;
    }
    s->pos = static_cast<std::size_t>(to);
    if (s->pos > s->out->size()) {
        s->out->resize(s->pos);
    }
    return n;
}

NJ2K_BOOL native_write_seek(NJ2K_OFF_T to, void* user)
{
    auto* s = static_cast<NativeWriteSink*>(user);
    if (to < 0) {
        return NJ2K_FALSE;
    }
    s->pos = static_cast<std::size_t>(to);
    if (s->pos > s->out->size()) {
        s->out->resize(s->pos);
    }
    return NJ2K_TRUE;
}

bool encode_native_neoj2k(const std::uint8_t* top_down_interleaved, int w, int h, int comps, bool reversible,
                          int layers, const std::vector<float>& rates, int numres, const nj2k_executor_t* exec,
                          std::vector<std::uint8_t>& out)
{
    out.clear();
    nj2k_cparameters_t p;
    std::memset(&p, 0, sizeof(p));
    nj2k_set_default_encoder_parameters(&p);
    p.cod_format = NJ2K_CODEC_J2K;
    p.prog_order = NJ2K_RLCP;
    p.cp_disto_alloc = 1;
    p.irreversible = reversible ? 0 : 1;
    p.tcp_numlayers = layers;
    for (std::size_t i = 0; i < rates.size() && i < 100; ++i) {
        p.tcp_rates[i] = rates[i];
    }
    p.numresolution = numres;
    p.tcp_mct = comps >= 3 ? 1 : 0;

    std::vector<nj2k_image_cmptparm_t> cp(std::size_t(comps), nj2k_image_cmptparm_t{});
    for (auto& c : cp) {
        c.dx = 1;
        c.dy = 1;
        c.w = static_cast<NJ2K_UINT32>(w);
        c.h = static_cast<NJ2K_UINT32>(h);
        c.prec = 8;
        c.sgnd = 0;
    }
    nj2k_image_t* img =
        nj2k_image_create(static_cast<NJ2K_UINT32>(comps), cp.data(), comps >= 3 ? NJ2K_CLRSPC_SRGB : NJ2K_CLRSPC_GRAY);
    if (!img) {
        return false;
    }
    img->x1 = static_cast<NJ2K_UINT32>(w);
    img->y1 = static_cast<NJ2K_UINT32>(h);
    const std::size_t npix = std::size_t(w) * std::size_t(h);
    for (std::size_t i = 0; i < npix; ++i) {
        for (int c = 0; c < comps; ++c) {
            img->comps[c].data[i] = top_down_interleaved[i * std::size_t(comps) + std::size_t(c)];
        }
    }

    nj2k_codec_t* enc = nj2k_create_compress(NJ2K_CODEC_J2K);
    if (!enc) {
        nj2k_image_destroy(img);
        return false;
    }
    if (exec && !nj2k_encoder_set_executor(enc, exec)) {
        nj2k_destroy_codec(enc);
        nj2k_image_destroy(img);
        return false;
    }
    bool ok = nj2k_setup_encoder(enc, &p, img) == NJ2K_TRUE;
    nj2k_stream_t* st = ok ? nj2k_stream_create(NJ2K_J2K_STREAM_CHUNK_SIZE, NJ2K_FALSE) : nullptr;
    ok = ok && st != nullptr;
    NativeWriteSink sink{&out, 0};
    if (ok) {
        nj2k_stream_set_user_data(st, &sink, nullptr);
        nj2k_stream_set_write_function(st, native_write);
        nj2k_stream_set_skip_function(st, native_write_skip);
        nj2k_stream_set_seek_function(st, native_write_seek);
        ok = nj2k_start_compress(enc, img, st) == NJ2K_TRUE && nj2k_encode(enc, st) == NJ2K_TRUE &&
             nj2k_end_compress(enc, st) == NJ2K_TRUE;
    }
    if (st) {
        nj2k_stream_destroy(st);
    }
    nj2k_destroy_codec(enc);
    nj2k_image_destroy(img);
    if (ok) {
        out.resize(sink.pos);
    } else {
        out.clear();
    }
    return ok;
}

int max_resolutions_for_tile(int w, int h)
{
    const int min_side = std::min(w, h);
    int numres = 1;
    while (numres < 6 && (1 << numres) <= min_side) {
        ++numres;
    }
    return numres;
}

int run_encoder()
{
    auto oracle = make_oracle_backend();
    auto neo = make_neoj2k_backend();
    ThreadPool pool(3);
    nj2k_executor_t exec = pool.executor(4);
    std::mt19937 rng(0x15444u);

    struct Shape {
        int w, h;
    };
    static const Shape shapes[] = {
        {1, 1}, {3, 5}, {17, 37}, {61, 99}, {64, 64}, {128, 1}, {129, 129}, {257, 193}, {512, 512},
    };
    struct ModeCfg {
        bool reversible;
        int layers;
        std::vector<float> rates;
        double max_mse;
    };
    static const ModeCfg modes[] = {
        {true,  1, {},                   0.0},
        {false, 1, {0.0f},               15.0},
        {false, 3, {16.0f, 4.0f, 0.0f},  15.0},
    };

    int pass = 0, fail = 0;
    for (const Shape& s : shapes) {
        const int numres = max_resolutions_for_tile(s.w, s.h);
        for (const int comps : {1, 2, 3, 4}) {
            std::vector<std::uint8_t> raw(std::size_t(s.w) * std::size_t(s.h) * std::size_t(comps));
            for (int y = 0; y < s.h; ++y) {
                for (int x = 0; x < s.w; ++x) {
                    for (int c = 0; c < comps; ++c) {
                        const int grad = ((x * 13 + y * 7 + c * 53) & 0xFF);
                        const int noise = static_cast<int>(rng() % 19) - 9;
                        raw[(std::size_t(y) * std::size_t(s.w) + std::size_t(x)) * std::size_t(comps) + std::size_t(c)] =
                            static_cast<std::uint8_t>(std::clamp(grad + noise, 0, 255));
                    }
                }
            }
            for (const ModeCfg& mc : modes) {
                std::vector<std::uint8_t> cs1, cs4;
                if (!encode_native_neoj2k(raw.data(), s.w, s.h, comps, mc.reversible, mc.layers, mc.rates, numres,
                                          nullptr, cs1)) {
                    std::printf("FAIL encoder %dx%d c%d %s L%d: encode failed\n", s.w, s.h, comps,
                                mc.reversible ? "5/3" : "9/7", mc.layers);
                    ++fail;
                    continue;
                }
                if (!encode_native_neoj2k(raw.data(), s.w, s.h, comps, mc.reversible, mc.layers, mc.rates, numres, &exec,
                                          cs4) ||
                    cs4 != cs1) {
                    std::printf("FAIL encoder %dx%d c%d %s L%d: 4T codestream not byte-identical to 1T\n", s.w, s.h,
                                comps, mc.reversible ? "5/3" : "9/7", mc.layers);
                    ++fail;
                    continue;
                }
                // Part 1 codestream structure check: SOC .. SIZ/COD/QCD .. SOT/SOD .. EOC
                std::string why;
                const auto mh = parse_main_header(std::span<const std::uint8_t>(cs1.data(), cs1.size()), &why);
                const bool eoc_ok = cs1.size() >= 4 && cs1[cs1.size() - 2] == 0xFF && cs1[cs1.size() - 1] == 0xD9;
                if (!mh || !eoc_ok || mh->width() != std::uint64_t(s.w) || mh->height() != std::uint64_t(s.h) ||
                    mh->csiz != comps || mh->layers != mc.layers || mh->progression != 1 /* RLCP */) {
                    std::printf("FAIL encoder %dx%d c%d %s L%d: invalid T.800 main header or EOC (%s)\n", s.w, s.h,
                                comps, mc.reversible ? "5/3" : "9/7", mc.layers, why.c_str());
                    ++fail;
                    continue;
                }

                // Decode with ITU-T T.804 reference software (OpenJPEG 2.5.4) and with neo-j2k; both must agree
                // and reconstruct the source image (exact for 5/3, bounded MSE for 9/7).
                Request rq;
                rq.data = cs1.data();
                rq.size = cs1.size();
                rq.mode = Mode::Strict;
                rq.capture = true;
                const Outcome ref_dec = oracle->decode(rq);
                const Outcome neo_dec = neo->decode(rq);
                if (!ref_dec.ok || !neo_dec.ok || ref_dec.planes.size() != std::size_t(comps) ||
                    neo_dec.planes != ref_dec.planes) {
                    std::printf("FAIL encoder %dx%d c%d %s L%d: reference/neo-j2k decode mismatch\n", s.w, s.h, comps,
                                mc.reversible ? "5/3" : "9/7", mc.layers);
                    ++fail;
                    continue;
                }

                bool sample_ok = true;
                for (int c = 0; c < comps; ++c) {
                    long long peak = 0;
                    double se = 0.0;
                    for (int y = 0; y < s.h; ++y) {
                        for (int x = 0; x < s.w; ++x) {
                            const int expected =
                                raw[(std::size_t(y) * std::size_t(s.w) + std::size_t(x)) * std::size_t(comps) +
                                    std::size_t(c)];
                            const int got = ref_dec.planes[std::size_t(c)][std::size_t(y) * std::size_t(s.w) + std::size_t(x)];
                            const long long d = std::abs(got - expected);
                            peak = std::max(peak, d);
                            se += double(d) * double(d);
                        }
                    }
                    const double mse = se / double(std::size_t(s.w) * std::size_t(s.h));
                    if (mc.reversible ? (peak != 0) : (mse > mc.max_mse)) {
                        std::printf("FAIL encoder %dx%d c%d %s L%d comp %d: peak %lld mse %.4f\n", s.w, s.h, comps,
                                    mc.reversible ? "5/3" : "9/7", mc.layers, c, peak, mse);
                        sample_ok = false;
                    }
                }
                sample_ok ? ++pass : ++fail;
            }
        }
    }
    std::printf("Annex D encoder conformance, neoj2k (1T+4T -> OpenJPEG reference decoder): %d of %d pass\n", pass,
                pass + fail);
    return fail ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv)
{
    console_reports();
    std::string spec = "oracle", data, suite = "class1";
    Mode mode = Mode::Plain;
    for (int i = 1; i < argc; ++i) {
        const std::string k = argv[i];
        if (k == "--a" && i + 1 < argc) {
            spec = argv[++i];
        } else if (k == "--data") {
            data = (i + 1 < argc && argv[i + 1][0] != '-') ? argv[++i] : "";
        } else if (k == "--mode" && i + 1 < argc) {
            if (!parse_mode(argv[++i], mode)) {
                std::fprintf(stderr, "nj2k_conformance: unknown mode\n");
                return 2;
            }
        } else if (k == "--suite" && i + 1 < argc) {
            suite = argv[++i];
        } else {
            std::fprintf(stderr,
                         "usage: nj2k_conformance [--a SPEC] [--data DIR] [--mode plain|strict|viewer] "
                         "[--suite class1|class0|class1hf|jp2|encoder|all]\n");
            return 2;
        }
    }
    if (suite == "encoder") {
        return run_encoder();
    }
    std::string err;
    auto backend = make_backend(spec, &err);
    if (!backend) {
        std::fprintf(stderr, "nj2k_conformance: %s\n", err.c_str());
        return 2;
    }
    if (suite == "class1") {
        return run_class1(*backend, spec, data, mode);
    }
    if (suite == "class0") {
        return run_class0(*backend, data, mode);
    }
    if (suite == "class1hf") {
        return run_class1hf(*backend, spec, data, mode, false);
    }
    if (suite == "jp2") {
        return run_jp2(*backend, spec, data, mode);
    }
    if (suite == "all") {
        const int r0 = run_class0(*backend, data, mode);
        if (r0 == 77) {
            return 77;
        }
        const int r1 = run_class1(*backend, spec, data, mode);
        const int rhf = run_class1hf(*backend, spec, data, mode, true);
        const int rjp2 = run_jp2(*backend, spec, data, mode);
        const int renc = (spec == "neoj2k") ? run_encoder() : 0;
        return (r0 != 0 || r1 != 0 || rhf != 0 || rjp2 != 0 || renc != 0) ? 1 : 0;
    }
    std::fprintf(stderr, "nj2k_conformance: unknown suite '%s'\n", suite.c_str());
    return 2;
}
