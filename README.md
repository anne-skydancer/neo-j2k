<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026, Anne Skydancer (neo-j2k) -->

# neo-j2k

A JPEG 2000 codec library in C++20: Part 1 decode and encode, lossless 5/3 and lossy 9/7, built as a static
library or as a shared library (`neoj2k.dll`, `libneoj2k.so`).

- The API is OpenJPEG's, under `nj2k_` names, with a compile-time `opj_*` compatibility header, so code written
  for OpenJPEG builds against neo-j2k unchanged (`doc/api.md`).
- Decodes are bit-identical to OpenJPEG 2.5.4 where stated below ("Identical output"), and qualified directly
  against ISO/IEC 15444-4:2024 / ITU-T Rec. T.803:2024 Class 0, Class 1, Annex G JP2, and Annex D encoder suites
  (`doc/compliance.md`). Where OpenJPEG departs from the standard, neo-j2k follows the standard and lists the
  departure with its test (`doc/departures.md`).
- Resources are bounded: decoder limits cap the work and the memory a codestream can ask for, checked from its
  headers before anything is allocated.
- The library starts no threads. A host lends it an executor when it has idle cores (`doc/api.md`).
- A [native Rust crate](https://github.com/anne-skydancer/neoj2k-rust) implements the same core codec and
  compares its output against this library.

Licence: BSD-2-Clause (`LICENSE`). Code ported from OpenJPEG keeps its own BSD-2-Clause notices (`NOTICE.md`,
`LICENSE.OpenJPEG`).

## What it covers

- **Decoding**: whole and partial codestreams, at every reduce level and every cut point, through OpenJPEG's API
  or from memory into the caller's buffers (`nj2k_read_header_memory`, `nj2k_decode_memory`: one decoder per
  thread, the main header parsed once, the caller's bytes read in place and never written, no heap call once
  warmed up for images up to 256 x 256). Decoding by tile and decode areas come later.
- **Encoding**: RLCP, 64 x 64 code-blocks, 5/3 lossless or 9/7 with rate layers, the colour transform, 8-bit
  components of up to 4,096 samples a side, through OpenJPEG's encoder API, with codestreams byte for byte
  OpenJPEG's (`encode_unit`, the encode fuzz target). The rest of OpenJPEG's encoder gives `NJ2K_E_UNSUPPORTED`
  (the j2k-extra module). From 128 x 128 it parallelizes DC level-shift/colour transform, component wavelets and
  dynamic work-stealing Tier-1 code-blocks when the host lends an executor; smaller uploads remain serial.
  Codestream bytes are identical at every concurrency (`doc/api.md`, `doc/bench.md`).
- **Bounded resources**: the decoder limits bound the work and the memory a codestream can ask for, checked from
  its headers before anything is allocated. A decoder has none unless it is given some: without them it
  decodes any size the format allows. The profiles are in `doc/api.md`; "Example implementations" lists the
  ones that ship.
- **Threads**: the library starts no thread; a host lends it an executor (`nj2k_decoder_set_executor` or
  `nj2k_encoder_set_executor`), and a tile whose largest component has 2^18 samples (512 x 512) or more — or 2^14
  samples (128 x 128) with at least 16 KiB of coded bytes at full resolution — is split across it, with the same
  output at any thread count. The host lends only when it has idle cores (stage 5b, `doc/api.md`).
- **Small images and defined partial decodes**: everything around the arithmetic is rebuilt for them; the
  arithmetic itself is OpenJPEG 2.5.4's.
- **Rust**: the [native Rust crate](https://github.com/anne-skydancer/neoj2k-rust) implements the same core
  codec and compares its output against this library. It uses the version of the C++ library it was tested
  against.

## Build and test

### C++

```
cmake --preset windows-msvc          # also windows-clang-cl, windows-msvc-asan, windows-clang-cl-asan,
cmake --build --preset windows-msvc  # linux-gcc, linux-gcc-scalar, linux-clang, linux-clang-asan-ubsan,
                                     # linux-clang-tsan, linux-clang-fuzz
python -I tools/fetch_testdata.py    # ISO 15444-4 class 0, class 1 & JP2 conformance data
ctest --preset windows-msvc
```

CMake 3.25+ (4.2+ for the Visual Studio 18 2026 generator of the Windows presets), a C++20 compiler (VS 2026,
GCC 14+, Clang), Python 3 for the checks. The library needs nothing else.

Options, given at configure time (`-D<option>=<value>`):

| Option | Default | What |
|---|---|---|
| `NJ2K_BUILD_STATIC` | `ON` | the static library |
| `NJ2K_BUILD_SHARED` | `ON` | the shared library, `neoj2k.dll` or `libneoj2k.so` (exports `nj2k_*` only) |
| `NJ2K_SIMD` | `AVX2` | `AVX2` (x86-64-v3) or `SCALAR` (x86-64). Both give identical output |
| `NJ2K_MSVC_STATIC_RUNTIME` | `OFF` | link the static C runtime (`/MT`) instead of `/MD` |
| `NJ2K_PROFILE_OPENSIM` | `ON` | the OpenSim decoder limit profile (see "Example implementations") |
| `NJ2K_MODULE_OPENJP2` | `ON` | the openjp2 module: OpenJPEG's API over neo-j2k, as `openjp2.dll` / `libopenjp2.so.7` (see "Example implementations"); set it OFF for a build without it |
| `NJ2K_WERROR` | `OFF` | treat warnings in neo-j2k's own code as errors |
| `NJ2K_INSTALL` | on as the top-level project | generate install rules |
| `NJ2K_BUILD_TESTS`, `NJ2K_BUILD_BENCH`, `NJ2K_BUILD_TOOLS` | on as the top-level project | tests, oracle and harness; the bench; the tools |
| `NJ2K_BUILD_FUZZERS` | `OFF` | libFuzzer targets (Clang, or MSVC with `/fsanitize=fuzzer`) |
| `NJ2K_BUILD_RUST_SHIM` | `OFF` | the test-only C interface supplied by the separate Rust oracle crate; requires `NJ2K_RUST_SHIM_SOURCE` and is never installed |

The benches are in `bench/`, with their commands in `doc/bench.md`. Run compiled tests with `TEMP`/`TMP`
(Windows) or `TMPDIR` (POSIX) pointing at a folder your antivirus excludes.

### Rust

The maintained native Rust codec now lives in the separate
[neoj2k-rust repository](https://github.com/anne-skydancer/neoj2k-rust). It decodes J2K, JP2 and JPH
Part 1 codestreams and provides reversible 5/3 and irreversible 9/7 encoding. Its test-only oracle
supplies `NJ2K_RUST_SHIM_SOURCE` when it builds this C++ repository for differential tests.

## Layout

| Folder | What |
|---|---|
| `include/neoj2k/` | `neoj2k.h` (C API), `neoj2k_openjpeg.h` (OpenJPEG names), `neoj2k.hpp` (C++ wrapper), `compat/` |
| `src/` | the library |
| `modules/` | the modules the core does not depend on: `openjp2`, OpenJPEG's API as `openjp2.dll` / `libopenjp2.so.7` with neo-j2k inside (`doc/api.md`) |
| `oracle/` | OpenJPEG at the pinned fork commit (the head of the stage 1a hotfix branch, as the package `v2.5.4-cpu-avx2.5` builds it) and any patches `oracle/PIN` lists, built as the test oracle (`doc/oracle.md`) |
| `tests/` | the runner (`nj2k_diff`), conformance, unit tests, the shared harness (`tests/common`) |
| `corpus/generated/` | the generated corpus and the oracle's reference tables |
| `fuzz/` | libFuzzer targets, dictionary, regression inputs |
| `bench/` | the bench (`nj2k_bench`, `doc/bench.md`) |
| `tools/` | corpus generator, oracle sync, compatibility-header generator, export, object and header checks |
| `abi/` | the shared library's export list |
| `doc/` | API, compliance statement (`doc/compliance.md`), oracle, testing, bench, departures, stages |

## Standards conformity

`neo-j2k` conforms to **ISO/IEC 15444-1 / ITU-T Rec. T.800** (JPEG 2000 Part 1 core coding system) within its
declared scope, qualified directly under the procedures and tolerances of **ISO/IEC 15444-4:2024 / ITU-T Rec.
T.803 (02/2024)** (`nj2k_conformance`, `doc/compliance.md`):

| Area | Standard / Clause | Conformity status |
|---|---|---|
| **Part 1 Decoder — Class 0** | ISO/IEC 15444-1; T.803:2024 Tables A.1, C.4 & C.5 | **Conforming — Profile 0 & Profile 1** (`26 / 26` test points pass) |
| **Part 1 Decoder — Class 1** | ISO/IEC 15444-1; T.803:2024 Tables A.1, C.6 & C.7 | **Conforming — Profile 0 & Profile 1** (`23 / 23` codestreams, 44 planes pass; `1T == 4T` bit-exact) |
| **JP2 File-Format Reader** | ISO/IEC 15444-1 Annex I; T.803:2024 Annex G | **Conforming within declared scope** (`9 / 9` `file1..file9.jp2` box/codestream checks; `Peak = 0, MSE = 0.0000` vs Table G.1 limits `Peak <= 4, MSE <= 1.0` on sRGB, 8/12-bit greyscale & `pclr`/`cmap` palette; `cdef` channel mapping; raw ICC/`sYCC` metadata surfaced to the host colour pipeline) |
| **Part 1 Encoder** | ISO/IEC 15444-1; T.803:2024 Annex D | **Conforming within declared operating envelope** (single-tile RLCP, `64 × 64` code-blocks, 8-bit unsigned `1..=8` components up to `4,096 × 4,096`, reversible `5/3` & multi-layer irreversible `9/7`, RCT/ICT; `108 / 108` Annex D matrix + `3,172+` OpenJPEG 2.5.4 byte-identity checks, `1T == 4T` byte-exact) |
| **Parts 2, 9 & 15 (Extensions, JPIP, HTJ2K)** | ISO/IEC 15444-2 / -9 / -15 | Outside current scope (cleanly refused with `NJ2K_E_UNSUPPORTED`) |

- **Resource profiles**: Conformity is evaluated and claimed in the default unlimited decoder state (no
  `nj2k_decoder_set_limits` cap), satisfying all T.803 Table A.1 Class 0 and Class 1 guarantees (`>= 2,048 × 2,048`,
  `>= 4` output components, `>= 255` quality layers, `>= 7` decomposition levels, `>= 12`-bit reversible precision,
  `>= 15` decoded bit-planes). Opt-in host profiles (`NJ2K_DECODER_LIMITS_SL_TEXTURE`,
  `NJ2K_DECODER_LIMITS_OPENSIM_TEXTURE`) are application security caps for untrusted texture streaming and are kept
  separate from standards qualification.
- **Full ICS & measured error tables**: See `doc/compliance.md` for the Annex E/F Implementation Compliance Statement,
  per-stream Class 0/1/Annex G Peak and MSE measurements, optional Class 1HF (`hifi_p1_02.j2k`) hook, and
  standards-oriented departures from OpenJPEG (`doc/departures.md`).

## Identical output

Decodes are bit-identical to OpenJPEG 2.5.4 on conforming codestreams. The exact reference is x86-64 through
OpenJPEG's SSE 9/7 path (`opj_includes.h` defines `__SSE__` on x86-64; its scalar path, which AArch64 takes, may
be fused into FMA by GCC and Clang), both built and compared without floating-point contraction
(`-ffp-contract=off`; MSVC `/fp:precise` without `/fp:contract`), lossy 9/7 included. Encodes are byte for byte
OpenJPEG's for the supported settings. Where OpenJPEG departs from the standard, refusing valid input or
accepting invalid input, neo-j2k follows the standard and lists the departure with its test
(`doc/departures.md`). The evidence (`doc/testing.md`):
- the generated corpus and its reference tables at every reduce level and cut point;
- OpenJPEG's conformance and non-regression data;
- 3,172 generated upload textures plus the corpus images for the encoder;
- identity at 1, 2, 4, 8, 16 and 64 threads;
- ASan, UBSan, ThreadSanitizer and MemorySanitizer builds;
- libFuzzer targets under ClusterFuzzLite on every PR and nightly.

## December 12 benchmark snapshot

Measured on **2026-12-12** on an AMD Ryzen 9 9950X3D (Windows x64) across 1-thread (`1T`) and
4-thread (`4T`) execution:
- **`neo-j2k` C++** (`813408c`, v0.1.3): MSVC Release (`/O2 /arch:AVX2`), tested both natively
  (`neoj2k_static.lib`, `nj2k_*` API into preallocated planar `U8` buffers with a persistent
  4-thread executor) and through the drop-in **`openjp2.dll` compatibility module** (`opj_*` API
  using Win32 `TP_WORK` / POSIX `SharedPool`).
- **`neoj2k-rust`** (`fc35c8f`, v0.1.3): `#![forbid(unsafe_code)]`, `rustc 1.100.0` Release
  (`target-cpu=x86-64-v3`, `lto = "fat"`, `codegen-units = 1`), `Decoder::decode_into` (`U8` planes)
  with a persistent 4-thread `rayon` executor.
- **`OpenJPEG 2.5.4`**: pinned reference build (`nj2k_oracle.lib`, MSVC `/O2 /arch:AVX2`,
  `opj_codec_set_threads`).
- **`KDU 8.6.1`**: embedded Kakadu 8.6.1 (`set_fast` viewer path) recovered from upstream
  Firestorm 81788 (`LLImageJ2CKDU`). Upstream Firestorm runs single-threaded per image (`1T` only),
  so `4T` speedups vs KDU compare 4-thread `neo-j2k` / `neoj2k-rust` against KDU's `1T` per-image
  time.

All timings are **median milliseconds** across 5 timed batched rounds (3 rounds at `2,048²`–`4,096²`)
in persistent worker processes with rotated codec execution order per bucket; fresh codec instances
are created and destroyed on every iteration. Lower is faster.

### Decode — Synthetic RGBA (`strict = false`, planar `U8`)

| Input | Threads | OpenJPEG 2.5.4 | KDU 8.6.1 (1T) | neo-j2k (native) | neo-j2k (`openjp2.dll`) | neoj2k-rust | Native vs OPJ / KDU |
|---|---:|---:|---:|---:|---:|---:|---:|
| 32 × 32 RGBA, 9/7 (20:1) | 1T | 0.0382 | 0.109 | **0.0167** | 0.0152 | **0.0148** | 2.29× / 6.53× |
| 64 × 64 RGBA, 9/7 (20:1) | 1T | 0.0829 | 0.139 | **0.0491** | 0.0535 | 0.0550 | 1.69× / 2.84× |
| 256 × 256 RGBA, 9/7 (20:1) | 1T | 1.949 | 1.595 | **1.154** | 1.214 | 1.304 | 1.69× / 1.38× |
| 1,024 × 1,024 RGBA, 9/7 (20:1) | 1T | 35.66 | 22.21 | **18.81** | 20.58 | 20.33 | 1.90× / 1.18× |
| 4,096 × 4,096 RGBA, 9/7 (20:1) | 1T | 625.48 | **338.53** | 352.72 | 392.94 | 340.34 | 1.77× / 0.96× |
| 512 × 512 RGBA, 9/7 (20:1) | 4T | 5.129 | 6.090 | **1.955** | 2.476 | 2.206 | 2.62× / 3.12× |
| 1,024 × 1,024 RGBA, 9/7 (20:1) | 4T | 17.77 | 22.21 | **6.500** | 8.932 | 8.247 | 2.73× / 3.42× |
| 2,048 × 2,048 RGBA, 9/7 (20:1) | 4T | 74.60 | 85.99 | **28.60** | 37.84 | 31.76 | 2.61× / 3.01× |
| 4,096 × 4,096 RGBA, 9/7 (20:1) | 4T | 305.90 | 338.53 | **127.55** | 163.63 | 139.53 | 2.40× / 2.65× |
| 128 × 128 RGBA, 5/3 lossless | 1T | 3.614 | 3.602 | **2.249** | 2.295 | 2.488 | 1.61× / 1.60× |
| 1,024 × 1,024 RGBA, 5/3 lossless | 1T | 195.08 | 188.69 | **122.86** | 126.30 | 134.22 | 1.59× / 1.54× |
| 128 × 128 RGBA, 5/3 lossless | 4T | 1.689 | 3.602 | **0.722** | 0.796 | 0.888 | 2.34× / 4.99× |
| 256 × 256 RGBA, 5/3 lossless | 4T | 4.577 | 12.99 | **2.462** | 2.563 | 3.108 | 1.86× / 5.28× |
| 1,024 × 1,024 RGBA, 5/3 lossless | 4T | 54.48 | 188.69 | **33.60** | 36.73 | 41.04 | 1.62× / 5.62× |
| 4,096 × 4,096 RGBA, 5/3 lossless | 4T | 885.07 | 2,849.25 | **557.30** | 582.02 | 635.12 | 1.59× / 5.11× |

### Decode — Public Domain / CC0 RGBA (*Venus globe*, 9/7 @ 20:1) & Viewer Cache

Public RGBA corpus scaled from Wikimedia Commons *Venus globe - transparent background* (`4,096 × 4,096`
RGBA, NASA public domain, SHA-256 `894aa18eda6c…`), plus geometric-mean timings across percentile-sampled
RGBA textures from a local Second Life viewer cache:

| Corpus & Bucket | Threads | OpenJPEG 2.5.4 | KDU 8.6.1 (1T) | neo-j2k (native) | neo-j2k (`openjp2.dll`) | neoj2k-rust | Native vs OPJ / KDU |
|---|---:|---:|---:|---:|---:|---:|---:|
| CC0 64 × 64 RGBA, 9/7 | 1T | 0.0832 | 0.133 | **0.0437** | 0.0531 | 0.0441 | 1.90× / 3.05× |
| CC0 256 × 256 RGBA, 9/7 | 1T | 2.314 | 1.840 | **1.314** | 1.379 | 1.357 | 1.76× / 1.40× |
| CC0 1,024 × 1,024 RGBA, 9/7 | 1T | 40.17 | 25.83 | **19.23** | 21.86 | 21.81 | 2.09× / 1.34× |
| CC0 4,096 × 4,096 RGBA, 9/7 | 1T | 688.50 | 394.98 | 352.98 | 398.88 | **347.06** | 1.95× / 1.12× |
| CC0 1,024 × 1,024 RGBA, 9/7 | 4T | 18.43 | 25.83 | **6.368** | 8.872 | 9.231 | 2.89× / 4.06× |
| CC0 4,096 × 4,096 RGBA, 9/7 | 4T | 311.83 | 394.98 | **119.87** | 159.98 | 147.57 | 2.60× / 3.29× |
| Viewer cache 256 × 256 RGBA | 1T / 4T | 2.118 / 1.656 | 1.551 | **1.265 / 0.931** | 1.314 / 0.966 | 1.283 / **0.886** | 1.78× / 1.67× (4T) |
| Viewer cache 512 × 512 RGBA | 1T / 4T | 9.633 / 5.534 | 5.934 | **4.992 / 2.017** | 5.781 / 2.671 | 5.427 / 2.420 | 2.74× / 2.94× (4T) |
| Viewer cache 1,024 × 1,024 RGBA | 1T / 4T | 43.35 / 19.71 | 25.84 | **20.21 / 6.810** | 23.10 / 9.377 | 22.84 / 9.844 | 2.89× / 3.79× (4T) |
| Viewer cache 2,048 × 2,048 RGBA | 1T / 4T | 277.66 / 88.89 | 116.59 | 113.84 / **36.92** | 119.42 / 45.48 | **107.00** / 55.16 | 2.41× / 3.16× (4T) |

### Encode — Synthetic & Public CC0 RGBA (RLCP, 64 × 64 code-blocks, MCT, 1 layer)

`neo-j2k` C++, `openjp2.dll`, `neoj2k-rust`, and OpenJPEG 2.5.4 produce byte-identical codestreams.

| Input | Threads | OpenJPEG 2.5.4 | KDU 8.6.1 (1T) | neo-j2k C++ | neoj2k-rust | C++ vs OPJ / KDU | Rust vs OPJ / KDU |
|---|---:|---:|---:|---:|---:|---:|---:|
| Synthetic 64 × 64 RGBA, 9/7 (20:1) | 1T | 1.469 | 1.350 | 0.888 | **0.744** | 1.66× / 1.52× | 1.97× / 1.81× |
| Synthetic 256 × 256 RGBA, 9/7 (20:1) | 1T | 13.85 | 11.50 | 8.668 | **8.095** | 1.60× / 1.33× | 1.71× / 1.42× |
| Synthetic 1,024 × 1,024 RGBA, 9/7 (20:1) | 1T | 201.50 | 163.81 | 134.10 | **122.12** | 1.50× / 1.22× | 1.65× / 1.34× |
| Synthetic 1,024 × 1,024 RGBA, 9/7 (20:1) | 4T | 58.06 | 163.81 | 38.43 | **35.11** | 1.51× / 4.26× | 1.65× / 4.67× |
| Synthetic 4,096 × 4,096 RGBA, 9/7 (20:1) | 4T | 920.74 | 2,405.80 | 601.77 | **553.92** | 1.53× / 4.00× | 1.66× / 4.34× |
| Synthetic 1,024 × 1,024 RGBA, 5/3 lossless | 1T | 207.88 | 172.94 | 135.51 | **128.32** | 1.53× / 1.28× | 1.62× / 1.35× |
| Synthetic 1,024 × 1,024 RGBA, 5/3 lossless | 4T | 58.41 | 172.94 | 38.48 | **36.54** | 1.52× / 4.49× | 1.60× / 4.73× |
| CC0 1,024 × 1,024 RGBA, 9/7 (20:1) | 1T | 112.49 | 84.25 | 84.46 | **73.96** | 1.33× / 1.00× | 1.52× / 1.14× |
| CC0 1,024 × 1,024 RGBA, 9/7 (20:1) | 4T | 35.40 | 84.25 | 26.96 | **22.80** | 1.31× / 3.12× | 1.55× / 3.70× |
| CC0 4,096 × 4,096 RGBA, 9/7 (20:1) | 4T | 421.92 | 736.41 | 315.84 | **265.86** | 1.34× / 2.33× | 1.59× / 2.77× |

Earlier Linux single-thread / strict-mode measurements and drivers remain in the
[November 27 benchmark report](doc/benchmarks/2026-11-27-strict-modes/README.md) and under
`doc/benchmarks/`.

## Historical performance

All numbers are measured, against OpenJPEG 2.5.4 at the oracle pin (`doc/oracle.md`), built with the same flags.
Every decode and encode in these tables gives the oracle's output. The machine is a Ryzen 9 9950X3D (8 cores, 8
threads used), Windows, MSVC 14.51 RelWithDebInfo, AVX2. It was not quiet: other jobs shared it, so the ratios
are more reliable than the milliseconds. Each section names its load. The full tables, with every run and how
to reproduce them, are in `doc/bench.md`. The tables of the viewers' request mixes and texture cache are under
"Example implementations", "Performance". Columns and tables headed "Linux" were added on 2026-11-24: the same machine under Linux (Arch in WSL2, GCC 16.2, AVX2, 8 logical CPUs), local runs, three rounds or runs each. `doc/local-linux-bench-2026-11-24.md` has their load, their raw rows and what was not repeated on Linux (the small-image tables and the viewer's request mixes).

### OpenJPEG 2.5.4 versus neo-j2k C++

This is the short comparison for readers looking for “OpenJPEG2000 versus neo-j2k.” OpenJPEG is the upstream
JPEG 2000 implementation; neo-j2k C++ is measured against the pinned OpenJPEG 2.5.4 oracle with identical
outputs. Times are medians from the detailed tables (in this section and under "Example implementations",
"Performance"); lower is faster. The change is neo-j2k C++'s time against OpenJPEG's (minus is faster).

| Operation | Threads | OpenJPEG | neo-j2k C++ | Change vs OpenJPEG | Faster | Change on Linux |
|---|---:|---:|---:|---:|---|---:|
| Decode 64² whole | 1 | 373 µs | 316 µs | -15.0 % | Yes | - |
| Decode 1,024² whole | 1 | 37.176 ms | 26.158 ms | -30.0 % | Yes | - |
| Decode 4,096², one-tile 9/7 | 1 | 405.6 ms | 229.4 ms | -43.4 % | Yes | -42.3 % |
| Decode 4,096², one-tile 9/7 | 8 | 154.7 ms | 47.7 ms | -69.2 % | Yes | -70.7 % |
| Encode 1,024² RGB, lossy | 1 | 242.4 ms | 162.8 ms | -32.8 % | Yes | -36.5 % |
| Encode 1,024² RGB, lossless | 1 | 256.3 ms | 158.8 ms | -38.2 % | Yes | -38.3 % |

The two 4,096² decode rows were measured again on 2026-11-23 on the code of v0.1.3, which has the MQ-NG decoder and decoder step D2 (five rounds, medians, the decoded samples identical to OpenJPEG's in every run; `doc/bench.md`, "Decode against OpenJPEG 2.5.4 on v0.1.3"). The 64² and 1,024² decode rows are from before the MQ-NG decoder and D2 and have not been measured again: their inputs, a corpus of real textures, were not available for the new run, so both rows understate the decoder. The
encode rows were measured on 2026-11-23 on the code after the MQ coder redesign and encoder steps E1 to E3, one thread,
three repetitions, the encoded bytes identical to OpenJPEG's in every run ("The upload encode, one thread" under "Example
implementations" has the other sizes, the peak memory and the eight-thread runs; `doc/bench.md`, "Encode against OpenJPEG 2.5.4 after E1 to E3").

### Large images, threads lent by the host (stage 5)

Time (change: minus is faster) and peak memory against OpenJPEG `opj_codec_set_threads(N)`, from memory. Three rounds (two for 16,384²),
medians and the highest peak. Load 26 % mean.

| Image | N | OpenJPEG ms / MB | neo-j2k ms / MB | Change | Change on Linux |
|---|---|---|---|---|---|
| 4,096², one tile, 9/7 | 1 | 392 / 205 | 234 / 200 | -40.0 % | -42.3 % |
| | 8 | 136 / 207 | 46 / 201 | -66.0 % | -70.7 % |
| 4,096², 16 tiles, 5/3 | 1 | 3,203 / 248 | 2,948 / 244 | -8.0 % | -36.1 % |
| | 8 | 488 / 249 | 418 / 245 | -14.0 % | -42.6 % |
| 8,192², one tile, 9/7 | 1 | 1,584 / 813 | 946 / 792 | -40.0 % | -43.0 % |
| | 8 | 567 / 817 | 238 / 793 | -58.0 % | -64.3 % |
| 16,384², 256 tiles, 9/7 | 1 | 5,731 / 3,134 | 3,615 / 3,131 | -37.0 % | -45.1 % |
| | 8 | 2,002 / 3,135 | 747 / 3,131 | -63.0 % | -69.6 % |

neo-j2k is faster at every thread count and needs no more memory. One exception: the stream API's peak on
multi-tile images is higher, 238 MB against 209 at 4,096² in 16 tiles and 3,131 against 3,096 at 16,384² in
256 tiles. The j2k-tile module's low-memory stream closes that. The memory API is not affected.

The Linux column is from the local Linux runs of 2026-11-24 (load 21 % to 24 % mean, three rounds): neo-j2k is faster on every
row, with equal or lower peak memory (201 against 208 MB at 4,096², 791 against 813 at 8,192², 3,127 against 3,132 at 16,384²).
At 4 threads, which the Windows table does not have: -72.7 % (4,096², one tile), -43.0 % (4,096², 16 tiles), -71.5 % (8,192²),
-70.7 % (16,384²). The 16-tile 5/3 image gains much more on Linux than on Windows (-36 % and -43 % against -8 % and -14 %); OpenJPEG's own
time on that image is about the same on both systems (3,386 ms against 3,203), so the gain is on neo-j2k's side, and its cause is not known.

### Lending threads to a decode

The library starts no threads of its own. An application can lend it a pool of threads (an executor) before a decode. Lend it only
when the machine has idle cores. An image is split across the lent threads only when its largest component has at least 2^18 samples
(512 x 512), or 2^14 samples (128 x 128) with at least 16 KiB of coded bytes at full resolution, so tiny or sparse images pay no dispatch overhead.

One thread decoding the same RGB 9/7 image again and again. Figures are decodes a second; in brackets the change in time per decode
(minus is faster) and the speed-up factor.

**Idle machine** (Linux, WSL2, 2026-11-24, nothing else running; `doc/local-linux-bench-2026-11-24.md`):

| Image | No threads lent | 4 lent | 8 lent |
|---|---:|---:|---:|
| 512² | 192.6 | 250.8 (-23.1 %, 1.30x) | 249.7 (-23.0 %, 1.30x) |
| 1,024² | 48.3 | 70.8 (-31.6 %, 1.46x) | 75.3 (-36.1 %, 1.56x) |
| 2,048² | 12.0 | 19.1 (-37.2 %, 1.59x) | 21.0 (-43.0 %, 1.75x) |

**Under load** (same machine, with other jobs saturating the CPU, so some runs were disturbed):

| Image | No threads lent | 4 lent | 8 lent |
|---|---:|---:|---:|
| 512² | 174.2 | 254.6 (-31.5 %, 1.46x) | 278.5 (-37.5 %, 1.60x) |
| 1,024² | 43.7 | too noisy to claim | 74.8 (-41.5 %, 1.71x) |
| 2,048² | 9.7 | 15.5 (-37.5 %, 1.60x) | 19.0 (-49.0 %, 1.96x) |

### Stage history

The stage-by-stage speedups below were measured relative to the two applications that use the library, Firestorm
and an app using this library (see "Example implementations"): the requests, textures and upload settings are theirs. The
plan, the owner's decisions and the stage table are in `doc/stages.md`; the full tables are in `doc/bench.md`.

Stage 0, the skeleton: the build, the draft API (OpenJPEG's API under `nj2k_` names, with a compile-time `opj_*`
compatibility header), CI, the test oracle, the corpus and its reference tables, the differential, cut-point,
layer and conformance harness, fuzz targets and the bench.

Stage 1b, the header and the limits: streams, the main and tile-part header model and the JP2/JPH box reader,
the decoder limits (the Second Life profile built in, an OpenSim module), statuses, the allocator hook, the
reduce policy and the decoded dimensions.

Stage 1c, the decoder: whole and partial codestreams decode bit-identical to the oracle at every reduce level and
every cut point (the stage 1a semantics: every complete codeword segment kept), through OpenJPEG's API or from
memory into the caller's buffers (`nj2k_read_header_memory`, `nj2k_decode_memory`: one decoder per thread, the
main header parsed once, the caller's bytes read in place and never written, no heap call once warmed up for
images up to 256 x 256). Large images decode too, on one thread as fast as OpenJPEG or faster (`doc/bench.md`).
Decoding by tile and decode areas come later.

Stages 2-4, speed on one thread with the same output: the colour transform, DC shift and copy into the
caller's buffers fused into one pass (the viewer's 8-bit image in registers); the inverse wavelet row-wise on
large levels, its vertical steps in one sweep; the MQ decoder's renormalisation by count-leading-zeros; no
heap call once warmed up, from the first repeat of a request on (`doc/bench.md`).

Stage 5, threads in one image: the library starts no thread; a host lends it an executor
(`nj2k_decoder_set_executor` or `nj2k_encoder_set_executor`), and a tile whose largest component has 2^18 samples or more is split across it,
with the same output at any thread count. The host lends only when it has idle cores (stage 5b,
`doc/api.md`).

Stage 6d, the MQ decoder (MQ-NG), with the same coefficients: a context's state as one 32-bit word, the decision by
selects with the renormalisation always run, and the cleanup pass's runs of empty columns taken at once. One-thread
Tier-1 time changes (minus is faster) by -29.0 % to -28.0 % lossless and -22.0 % to -15.0 % lossy with MSVC (-23.0 % and -19.0 % to -16.0 % with clang-cl),
the whole decode -29.0 % to -27.0 % lossless and -20.0 % to -12.0 % lossy (MSVC AVX2; MSVC SCALAR -28.0 % to -26.0 % and -18.0 % to -12.0 %,
clang-cl -24.0 % to -23.0 % and -19.0 % to -14.0 %; `doc/bench.md`, "Stage 6d").

Stage 6h (D2), a step on the decoder's Tier-1 passes (not on the MQ coder), with the same coefficients: the refinement pass driven
by the flag-word mask, a newly significant sample's sign kept out of the significance flag until it is read, and the zero-coding
table pointer held in a local. One-thread Tier-1 time against the MQ-NG decoder: -3.2 % to -6.6 % with MSVC AVX2 and SCALAR on
the six dumps of the synthetic texture (`tests/vectors/t1_bench`); on six Linux builds (GCC 14, GCC 15, Clang, AVX2 and SCALAR) every cell is faster, -0.4 % to -5.4 %, 21 of 36 at -3.0 % or better; and the code 1 % smaller with MSVC and 4 % with clang-cl (0.5 % larger with GCC -O2) (`doc/bench.md`, "Stage 6h (D2)").

The encoder (stages 6a-6b, with 6c, 6e and 6f): the settings of "What it covers", byte for byte OpenJPEG's; its
speed is in the OpenJPEG versus neo-j2k table above and in "The upload encode, one thread" under "Example
implementations".

## Example implementations

Viewers are the first applications that use the library: Firestorm and an app using this library, which load OpenJPEG for
Second Life and OpenSim textures. The openjp2 module, the decoder limit profiles and the encoder settings below
are the ones they use, and the stage history above was measured against them.

### The openjp2 module

OpenJPEG's API as the library a viewer already loads (`openjp2.dll`, `libopenjp2.so.7`), neo-j2k
inside, so a viewer that talks to OpenJPEG takes neo-j2k with nothing recompiled or relinked: the 55 functions of
OpenJPEG 2.5.4's header, the threads `opj_codec_set_threads` starts, and `opj_version()` saying "nj2k" (the five characters a viewer's texture cache header has room for) (`doc/api.md`, build option `NJ2K_MODULE_OPENJP2`). The library goes into a viewer's folder under the name `openjp2.dll`, which is only the name the viewer asks for:
it is neo-j2k, not OpenJPEG, and its file properties say so. It is packaged as a zip
(`neoj2k-viewer-<version>-win-x64.zip`, named for neo-j2k) with its
own install instructions (`modules/openjp2/INSTALL.md`, `tools/package_openjp2.py`); an installer is planned.

Version: 0.1.0 is the first release; 0.1.1 adds the floating-point hotfix (the output no longer depends on the host's
floating-point environment) and the openjp2 module; 0.1.2 fixes the module's `opj_version()`, whose 0.1.1 string was too long
for Firestorm's texture cache header and stopped the viewer at start.

### Decoder limit profiles

The profiles (`doc/api.md`) are Second Life textures (1,024 tiles, 8 components, 64 layers, 2,048
px a side at the decoded resolution, 256 MiB of working memory), built in, and, as a build module
(`NJ2K_PROFILE_OPENSIM`), OpenSim textures (the same with 16,384 px a side).

### Encoder settings

The encoder takes the settings the Second Life viewer encodes with (RLCP, 64 x 64 code-blocks, 5/3 lossless or
9/7 with rate layers, the colour transform, 8-bit components of up to 4,096 samples a side), through OpenJPEG's
encoder API, with codestreams byte for byte OpenJPEG's (`encode_unit`, the encode fuzz target).

### Performance

The viewers' request mixes, and an example run scenario: an app using this library.

#### Small images, one thread (stages 2-4)

The Second Life viewer's requests, the median per file, then over each class. 1,437 configurations, load 4 %
mean. "Change" is neo-j2k's time against OpenJPEG's (minus is faster).

| Request | OpenJPEG µs | neo-j2k µs | Change |
|---|---|---|---|
| 32² whole | 34.1 | 8.1 | -76.0 % |
| 64² whole | 373 | 316 | -15.0 % |
| 128² whole | 614 | 491 | -20.0 % |
| 256² whole | 2,227 | 1,839 | -17.0 % |
| 512² whole | 11,376 | 8,966 | -21.0 % |
| 1,024² whole | 37,176 | 26,158 | -30.0 % |
| 1,024² at reduce 3 | 1,552 | 1,360 | -12.0 % |
| 128² at reduce 5 | 27.2 | 6.54 | -76.0 % |
| 1,024², first 600 bytes | 68.3 | 24.4 | -64.0 % |
| 64², first 600 bytes | 24.2 | 4.41 | -82.0 % |

Requests whose output is a few pixels (the 1x1 floor, high reduce levels, the first 600 bytes) are 66.7 % to 85.7 % faster
than OpenJPEG (3-7x). They are also 1-3 % slower than stage 1c, a fixed cost of 0.05-0.17 µs on requests of 3-25 µs.
Its cause was narrowed down but not found (`doc/bench.md`). After warm-up, no request up to 512 x 512 calls
the allocator.

#### The upload encode, one thread

The Second Life viewer's upload settings (RLCP, 64 x 64 code-blocks, 5/3 lossless or 9/7 lossy with layers, three components), the same bytes as OpenJPEG 2.5.4's, measured on 2026-11-23 on the code after the MQ coder redesign and encoder steps E1 to E3
(Ryzen 9 9950X3D, Windows, MSVC 14.51 RelWithDebInfo, AVX2, OpenJPEG built with the same flags). Three repetitions of a fresh process each, median; the three agree within 1.1 points in every row. Other load on the machine: median 8 %, up to 20 % in
a few runs, mostly the small sizes. Change is neo-j2k's time against OpenJPEG's (minus is faster).

| Size | Mode | OpenJPEG ms | neo-j2k ms | Change | Faster | Peak MB, OpenJPEG / neo-j2k | Change on Linux |
|---|---|---:|---:|---:|---|---|---:|
| 64² | lossy | 1.3 | 0.7 | -41.5 % | Yes | 0.7 / 0.3 | -40.0 % |
| 256² | lossy | 12.9 | 8.6 | -33.5 % | Yes | 2.8 / 2.4 | -37.4 % |
| 512² | lossy | 59.8 | 39.7 | -33.6 % | Yes | 9.9 / 9.4 | -37.6 % |
| 1,024² | lossy | 242.4 | 162.8 | -32.8 % | Yes | 38.9 / 37.2 | -36.5 % |
| 1,024² | lossless | 256.3 | 158.8 | -38.2 % | Yes | 38.9 / 37.5 | -38.3 % |
| 2,048² | lossy | 978.7 | 664.6 | -32.1 % | Yes | 153.9 / 148.0 | -36.8 % |

The Linux column: the same sizes and modes on Linux (2026-11-24, one thread, a fresh process for each library, three runs, the median of
the runs' own changes, the same bytes as OpenJPEG's in every run); every size from 64² to 2,048², lossy and lossless, is -35 % to -44 %
(`doc/local-linux-bench-2026-11-24.md`). Its peak memory is lower up to 1,024² and higher at 2,048² (122 against 113 MB lossy).

The encoded bytes were identical to OpenJPEG's in every cell. The 2,048² runs each did only 3 to 4 encodes, so their medians rest on few samples. A second batch of five repetitions gave the same rows within 1 point (-37.5 % to -31.8 %); the 64² row, an encode of about 1 ms, varies by about 5 points between runs (-41.2 % to -35.8 %), so read it as about -38 %.

With eight threads (the adaptive setting; below 256² the encode stays on one thread), against OpenJPEG on one thread and against neo-j2k on one thread:

| Size | Mode | neo-j2k ms, 8 threads | Change vs OpenJPEG, 1 thread | Change vs neo-j2k, 1 thread | Faster than OpenJPEG |
|---|---|---:|---:|---:|---|
| 64² | lossy | 0.7 | -41.7 % | -0.3 % | Yes |
| 256² | lossy | 3.0 | -77.1 % | -65.7 % | Yes |
| 512² | lossy | 11.2 | -81.3 % | -71.8 % | Yes |
| 1,024² | lossy | 42.4 | -82.5 % | -73.9 % | Yes |
| 1,024² | lossless | 32.5 | -87.4 % | -79.5 % | Yes |
| 2,048² | lossy | 175.4 | -82.1 % | -73.6 % | Yes |

The 64² row's eight-thread change is noise: the encode of a small image does not use the pool. `doc/bench.md` records the runs, the earlier tables and the crossover.

The two eight-thread tables above compare neo-j2k on eight threads with OpenJPEG on one. Against OpenJPEG on its own eight-thread pool, through the shipped DLL, the encode gain is smaller: -7.4 % (1,024² lossy) to -19.5 % (4,096² lossless), and the decode gain stays large, -61.2 % to -68.7 % (`doc/bench.md`, "Results: the shipped 0.1.3 DLL against OpenJPEG 2.5.4").

#### Example run scenario: an app using this library

1,200 real Second Life textures from a viewer cache, decoded through the app's own code with its 8-worker
decode pool. RelWithDebInfo, one run each, about 15 % run-to-run noise. Mean ms per request:

| Class | OpenJPEG | neo-j2k, one thread | neo-j2k, idle pool lent |
|---|---|---|---|
| All 1,200 | 30.5 | 22.7 | 11.1 |
| 512 (228 textures) | 8.1 | 6.8 | 5.8 |
| 1,024 (803 textures) | 32.3 | 23.7 | 11.8 |
| 2,048 (59 textures) | 147.6 | 110.1 | 37.4 |

With the pool saturated (nothing lent), wall time per decode is 4.59 ms with OpenJPEG and 3.03 ms with
neo-j2k. Across 14,400 decodes of those textures, whole and cut at every level, the size, result and pixels
were identical to OpenJPEG's in every case.


## Scope and roadmap

Part 1 is the core today. Other parts of JPEG 2000 arrive bit by bit as build modules, compiled in or out and
selected with `NJ2K_MODULE_<NAME>` CMake options that default to OFF. The one exception is
`NJ2K_MODULE_OPENJP2`, the existing module, which defaults to ON: the library's purpose is to replace OpenJPEG's.
HTJ2K (Part 15) is a candidate first spec module. A default build carries none of an off module's code; a function of a module that is not built gives `NJ2K_E_UNSUPPORTED` (`doc/stages.md`).
