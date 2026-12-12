<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026, Anne Skydancer (neo-j2k) -->

# Standards Compliance Statement (ISO/IEC 15444-1 & 15444-4:2024)

This document serves as the Implementation Compliance Statement (ICS) and Test Results Summary for `neo-j2k` (version `0.1.3`), structured in accordance with **ISO/IEC 15444-4:2024 / ITU-T Rec. T.803 (02/2024)** Annexes E and F.

---

## 1. Applicable Standards

| Standard | Title | Status in `neo-j2k` 0.1.3 |
|---|---|---|
| **ISO/IEC 15444-1 / ITU-T Rec. T.800** | JPEG 2000 image coding system: Core coding system | **Implemented** (full Part 1 codestream decoder; specialised single-tile RLCP Part 1 encoder; Annex I JP2 file-format reader) |
| **ISO/IEC 15444-4:2024 / ITU-T Rec. T.803 (02/2024)** | Conformance testing | **Qualified** (Class 0 and Class 1, Profiles 0 and 1; in-scope Annex G JP2 reader; Annex D encoder operating envelope) |
| **ISO/IEC 15444-5 / ITU-T Rec. T.804** | Reference software | **Validated** against OpenJPEG 2.5.4 across corpus, conformance, non-regression, and fuzz suites |
| **ISO/IEC 15444-2 / ITU-T Rec. T.801** | Extensions | Outside scope (`0xFF70–0xFF7F` markers return `NJ2K_E_UNSUPPORTED`) |
| **ISO/IEC 15444-9 / ITU-T Rec. T.808** | JPIP interactivity tools, APIs and protocols | Outside scope (`NJ2K_CODEC_JPT` / `NJ2K_CODEC_JPP` return `NULL` / `NJ2K_E_UNSUPPORTED`) |
| **ISO/IEC 15444-15 / ITU-T Rec. T.814** | High-Throughput JPEG 2000 (HTJ2K) | Not yet implemented (HT code-blocks return `NJ2K_E_UNSUPPORTED`; headers parse cleanly) |

---

## 2. Decoder Implementation Compliance Statement (Annex E)

### 2.1 Claimed Compliance Classes and Profiles

When run without host-imposed decoder resource caps (the default codec state when `nj2k_decoder_set_limits` is not called, or when every limit field is `0`), `neo-j2k` satisfies:

- **ISO/IEC 15444-1 Decoder — Class 0, Profile 0 and Profile 1** (tested per ITU-T Rec. T.803:2024, Tables C.4 and C.5: **26 / 26 pass**)
- **ISO/IEC 15444-1 Decoder — Class 1, Profile 0 and Profile 1** (tested per ITU-T Rec. T.803:2024, Tables C.6 and C.7: **23 / 23 pass**, both single-threaded and with a 4-thread host executor)

### 2.2 Separation of Opt-In Application Resource Profiles

`neo-j2k` ships optional host security profiles (`NJ2K_DECODER_LIMITS_SL_TEXTURE` and `NJ2K_DECODER_LIMITS_OPENSIM_TEXTURE`) intended for untrusted virtual-world texture streaming. Those profiles intentionally restrict quality layers (`max_layers = 64`), component count (`max_components = 8`), decoded side (`2,048` or `16,384`), and working memory (`256 MiB`) below unrestricted Part 1 limits.

Standards conformance is evaluated and claimed in the **default unlimited decoder configuration**, which satisfies every ITU-T Rec. T.803 Table A.1 Class 0 and Class 1 resource guarantee (including `>= 2,048 × 2,048` dimensions, `>= 4` output components, `>= 255` quality layers, `>= 7` decomposition levels, `>= 12`-bit reversible precision, and `>= 15` decoded bit-planes).

### 2.3 Supported Part 1 Decoding Features

- **Wavelet transforms**: Reversible 5/3 integer lifting and irreversible 9/7 floating-point lifting (`-ffp-contract=off` / `/fp:precise`, round-to-nearest-even, identical between `SCALAR` `x86-64` and `AVX2` `x86-64-v3`).
- **Multiple-component transforms**: Reversible Colour Transform (RCT) and Irreversible Colour Transform (ICT), automatically disabled when a component subset is requested via `nj2k_set_decoded_components`.
- **Quantization**: Reversible (`no quantization`), scalar derived, and scalar expounded quantization (`QCD`, `QCC`) with strict sub-band step-count verification.
- **Entropy & Tier-1 coding**: Arithmetic MQ decoder and all six code-block style switches (`BYPASS`, `RESET`, `TERMALL`, `VSC`, `PTERM`, `SEGSYM`), plus Region of Interest max-shift (`RGN`).
- **Packet & Tier-2 coding**: All five progression orders (`LRCP`, `RLCP`, `RPCL`, `PCRL`, `CPRL`), main- and tile-header progression order changes (`POC`), custom precinct sizes, packed packet headers (`PPM`, `PPT`), `SOP` and `EPH` markers, multi-tile and multi-tile-part streams, subsampled components, and arbitrary non-zero reference-grid/tile/component origins.
- **Resolution, layer, and partial-stream scaling**: Reduced-resolution decoding (`cp_reduce` / `nj2k_set_decoded_resolution_factor`), quality-layer truncation (`cp_layer`), defined partial-codestream decoding (`NJ2K_TRUNCATED`), and zero-copy memory decoding into caller-owned planes (`nj2k_decode_memory`).
- **Deterministic parallelism**: Host-provided `nj2k_executor_t` produces bit-identical samples, statuses, and diagnostics at any concurrency (`1..=64`).

### 2.4 Class 1HF High-Fidelity Hook

`tests/tools/nj2k_conformance.cpp` (`--suite class1hf` / CTest `conformance_class1hf_neoj2k`) implements the ITU-T Rec. T.803 (02/2024) Table C.8 Class 1HF check (`hifi_p1_02.j2k` against `hifi_02-{0,1,2}.pgx`, peak limits `{43, 33, 38}`, MSE limits `{80.0, 62.0, 72.0}`). Because `uclouvain/openjpeg-data` does not redistribute the 2024 `hifi_p1_02` files, automated CI skips that target cleanly (`SKIP_RETURN_CODE 77`); dropping `hifi_p1_02.j2k` and its three `.pgx` baselines into `NJ2K_TESTDATA` enables full execution automatically.

---

## 3. Measured Decoder Conformance Results (Annex F)

### 3.1 Class 1, Profile 0 and Profile 1 (ITU-T Rec. T.803:2024, Tables C.6 & C.7)

All 23 codestreams (44 component planes) pass with wide margin. Single-threaded (`1T`) and 4-thread (`4T`) decodes are bit-identical on every plane. Where OpenJPEG's legacy test list differs from the 2024 edition of T.803 (for example `p1_05.j2k` component 1 MSE limit `9.716` vs OpenJPEG's `9.816`), `neo-j2k` enforces the stricter normative T.803:2024 limit.

| Stream | Reduce | Comp | Dimensions | Measured Peak | T.803 Peak Limit | Measured MSE | T.803 MSE Limit | Result |
|---|---:|---:|---|---:|---:|---:|---:|---|
| `p0_01.j2k` | 0 | 0 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_02.j2k` | 0 | 0 | 64 × 126 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_03.j2k` | 0 | 0 | 256 × 256 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_04.j2k` | 0 | 0 | 640 × 480 | 2 | 5 | 0.3151 | 0.776 | PASS |
| `p0_04.j2k` | 0 | 1 | 640 × 480 | 2 | 4 | 0.2468 | 0.626 | PASS |
| `p0_04.j2k` | 0 | 2 | 640 × 480 | 2 | 6 | 0.3870 | 1.070 | PASS |
| `p0_05.j2k` | 0 | 0 | 1024 × 1024 | 1 | 2 | 0.2336 | 0.319 | PASS |
| `p0_05.j2k` | 0 | 1 | 1024 × 1024 | 1 | 2 | 0.2376 | 0.323 | PASS |
| `p0_05.j2k` | 0 | 2 | 512 × 512 | 1 | 2 | 0.2295 | 0.317 | PASS |
| `p0_05.j2k` | 0 | 3 | 512 × 512 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_06.j2k` | 0 | 0 | 513 × 129 | 367 | 635 | 2645.8059 | 11287 | PASS |
| `p0_06.j2k` | 0 | 1 | 257 × 129 | 25 | 403 | 24.2794 | 6124 | PASS |
| `p0_06.j2k` | 0 | 2 | 513 × 65 | 186 | 378 | 43.7394 | 3968 | PASS |
| `p0_06.j2k` | 0 | 3 | 257 × 65 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_07.j2k` | 0 | 0..2 | 2048 × 2048 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_08.j2k` | 1 | 0..2 | 257 × 1536 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_09.j2k` | 0 | 0 | 17 × 37 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_10.j2k` | 0 | 0..2 | 64 × 64 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_11.j2k` | 0 | 0 | 128 × 1 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_12.j2k` | 0 | 0 | 3 × 5 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_13.j2k` | 0 | 0..3 | 1 × 1 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_14.j2k` | 0 | 0..2 | 49 × 49 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_15.j2k` | 0 | 0 | 256 × 256 | 0 | 0 | 0.0000 | 0 | PASS |
| `p0_16.j2k` | 0 | 0 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `p1_01.j2k` | 0 | 0 | 61 × 99 | 0 | 0 | 0.0000 | 0 | PASS |
| `p1_02.j2k` | 0 | 0 | 640 × 480 | 2 | 5 | 0.3107 | 0.765 | PASS |
| `p1_02.j2k` | 0 | 1 | 640 × 480 | 2 | 4 | 0.2423 | 0.616 | PASS |
| `p1_02.j2k` | 0 | 2 | 640 × 480 | 2 | 6 | 0.3886 | 1.051 | PASS |
| `p1_03.j2k` | 0 | 0 | 1024 × 1024 | 1 | 2 | 0.2252 | 0.311 | PASS |
| `p1_03.j2k` | 0 | 1 | 1024 × 1024 | 1 | 2 | 0.1942 | 0.280 | PASS |
| `p1_03.j2k` | 0 | 2 | 512 × 512 | 1 | 1 | 0.1798 | 0.267 | PASS |
| `p1_03.j2k` | 0 | 3 | 512 × 512 | 0 | 0 | 0.0000 | 0 | PASS |
| `p1_04.j2k` | 0 | 0 | 1024 × 1024 | 253 | 624 | 56.3212 | 3080 | PASS |
| `p1_05.j2k` | 0 | 0 | 512 × 512 | 11 | 40 | 0.6234 | 8.458 | PASS |
| `p1_05.j2k` | 0 | 1 | 512 × 512 | 7 | 40 | 0.7423 | 9.716 | PASS |
| `p1_05.j2k` | 0 | 2 | 512 × 512 | 15 | 40 | 0.8446 | 10.154 | PASS |
| `p1_06.j2k` | 0 | 0 | 12 × 12 | 1 | 2 | 0.0764 | 0.600 | PASS |
| `p1_06.j2k` | 0 | 1 | 12 × 12 | 1 | 2 | 0.0069 | 0.600 | PASS |
| `p1_06.j2k` | 0 | 2 | 12 × 12 | 1 | 2 | 0.0417 | 0.600 | PASS |
| `p1_07.j2k` | 0 | 0 | 2 × 12 | 0 | 0 | 0.0000 | 0 | PASS |
| `p1_07.j2k` | 0 | 1 | 8 × 12 | 0 | 0 | 0.0000 | 0 | PASS |

### 3.2 Class 0, Profile 0 and Profile 1 (ITU-T Rec. T.803:2024, Tables C.4 & C.5)

Per Table A.1 Class 0 rules (`1` output component, no inverse MCT, upper-left window up to `128 × 128`, `>8`-bit components right-shifted to 8-bit precision), all 26 normative test points pass:

| Reference | Input | Reduce | Window | Measured Peak | T.803 Peak Limit | Measured MSE | T.803 MSE Limit | Result |
|---|---|---:|---|---:|---:|---:|---:|---|
| `c0p0_01` | `p0_01.j2k` | 0 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_02` | `p0_02.j2k` | 0 | 64 × 126 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_03r0` | `p0_03.j2k` | 0 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_03r1` | `p0_03.j2k` | 1 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_04` | `p0_04.j2k` | 3 | 80 × 60 | 30 | 33 | 48.5681 | 55.8 | PASS |
| `c0p0_05` | `p0_05.j2k` | 3 | 128 × 128 | 3 | 54 | 0.3532 | 68.0 | PASS |
| `c0p0_06` | `p0_06.j2k` | 3 | 65 × 17 | 27 | 109 | 50.1629 | 743.0 | PASS |
| `c0p0_07` | `p0_07.j2k` | 0 | 128 × 128 | 0 | 10 | 0.0000 | 0.34 | PASS |
| `c0p0_08` | `p0_08.j2k` | 5 | 17 × 96 | 5 | 7 | 2.6078 | 6.72 | PASS |
| `c0p0_09` | `p0_09.j2k` | 2 | 5 × 10 | 1 | 4 | 0.0200 | 1.47 | PASS |
| `c0p0_10` | `p0_10.j2k` | 0 | 64 × 64 | 3 | 10 | 0.4597 | 2.84 | PASS |
| `c0p0_11` | `p0_11.j2k` | 0 | 128 × 1 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_12` | `p0_12.j2k` | 0 | 3 × 5 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_13` | `p0_13.j2k` | 0 | 1 × 1 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_14` | `p0_14.j2k` | 2 | 13 × 13 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_15r0` | `p0_15.j2k` | 0 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_15r1` | `p0_15.j2k` | 1 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p0_16` | `p0_16.j2k` | 0 | 128 × 128 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p1_01` | `p1_01.j2k` | 0 | 61 × 99 | 0 | 0 | 0.0000 | 0 | PASS |
| `c0p1_02` | `p1_02.j2k` | 3 | 80 × 60 | 28 | 35 | 40.6077 | 74.0 | PASS |
| `c0p1_03` | `p1_03.j2k` | 3 | 128 × 128 | 27 | 28 | 15.7197 | 18.8 | PASS |
| `c0p1_04r0` | `p1_04.j2k` | 0 | 128 × 128 | 1 | 2 | 0.0002 | 0.550 | PASS |
| `c0p1_04r3` | `p1_04.j2k` | 3 | 128 × 128 | 0 | 128 | 0.0000 | 2042.0 | PASS |
| `c0p1_05` | `p1_05.j2k` | 4 | 32 × 32 | 1 | 128 | 0.0996 | 16384.0 | PASS |
| `c0p1_06` | `p1_06.j2k` | 1 | 6 × 6 | 1 | 128 | 0.1389 | 16384.0 | PASS |
| `c0p1_07` | `p1_07.j2k` | 0 | 2 × 12 | 0 | 0 | 0.0000 | 0 | PASS |

---

## 4. Annex G JP2 File-Format Reader Compliance Statement

`neo-j2k` (`NJ2K_CODEC_JP2`) implements ISO/IEC 15444-1 Annex I JP2 box parsing, strict box-order validation (`jP  ` -> `ftyp` -> `jp2h`, DP-11), declared `jp2c` codestream box boundary enforcement (Annex I.5.4, DP-15), Image Header (`ihdr`), Bits Per Component (`bpcc`), Palette (`pclr`), Component Mapping (`cmap`), Channel Definition (`cdef`) channel reordering/alpha tagging, and Colour Specification (`colr`) parsing.

**Scope boundary for host colour management:** To keep the core codec self-contained with zero external runtime dependencies, `neo-j2k` exposes the parsed enumerated colourspace (`NJ2K_CLRSPC_SRGB`, `NJ2K_CLRSPC_GRAY`, `NJ2K_CLRSPC_SYCC`, `NJ2K_CLRSPC_EYCC`, `NJ2K_CLRSPC_CMYK`) and raw Restricted/Full ICC profile bytes (`icc_profile_buf`, `icc_profile_len`) on `nj2k_image_t`, leaving ICC profile evaluation (`meth = 2`) and `sYCC -> sRGB` display conversion (`enumcs = 18`) to the host application's colour pipeline.

| File | Geometry & Precision | JP2 Metadata Features | Qualification Scope & Measured Error vs `jp2_*.tif` | Result |
|---|---|---|---|---|
| `file1.jp2` | 768 × 512, 3ch, 8-bit | `colr(enumcs=16 sRGB)`, `xml` | Pixel comparison vs `jp2_1.tif`: **Peak 0** (limit 4), **MSE 0.0000** (limit 1.0) | PASS |
| `file2.jp2` | 480 × 640, 3ch, 8-bit | `colr(enumcs=18 sYCC)`, `cdef` reversed `(2,1,0)` | Box + codestream decode (`1T` & `4T`) + `cdef` plane reordering verified (`sYCC -> sRGB` is host scope) | PASS |
| `file3.jp2` | 480 × 640, 3ch, 8-bit | `colr(enumcs=18 sYCC)` | Box + codestream decode (`1T` & `4T`) verified (`sYCC -> sRGB` is host scope) | PASS |
| `file4.jp2` | 768 × 512, 1ch, 8-bit | `colr(enumcs=17 greyscale)` | Pixel comparison vs `jp2_4.tif`: **Peak 0** (limit 4), **MSE 0.0000** (limit 1.0) | PASS |
| `file5.jp2` | 768 × 512, 3ch, 8-bit | `rreq`, `colr(meth=2 Restricted ICC)` + trailing `colr` | Box + codestream decode (`1T` & `4T`), first `colr` precedence verified (ICC transform is host scope) | PASS |
| `file6.jp2` | 768 × 512, 1ch, 12-bit | `colr(enumcs=17 greyscale)` | 12-bit->8-bit pixel comparison vs `jp2_6.tif`: **Peak 0** (limit 4), **MSE 0.0000** (limit 1.0) | PASS |
| `file7.jp2` | 480 × 640, 3ch, 16-bit | `rreq`, `colr(meth=2 Restricted ICC)` + trailing `colr` | 16-bit box + codestream decode (`1T` & `4T`) verified (ICC transform is host scope) | PASS |
| `file8.jp2` | 700 × 400, 1ch, 8-bit | `colr(meth=2 Restricted ICC)` + trailing `xml` | Box + codestream decode (`1T` & `4T`) verified (ICC gamma transform is host scope) | PASS |
| `file9.jp2` | 768 × 512, 1->3ch, 8-bit | 256-entry `pclr` + `cmap` + `colr(enumcs=16 sRGB)` | Palette expansion vs `jp2_9.tif`: **Peak 0** (limit 4), **MSE 0.0000** (limit 1.0) | PASS |

---

## 5. Annex D Encoder Compliance Statement

Per **ITU-T Rec. T.803 (02/2024) Annex D**, an encoder is not required to implement every encoding mode of ISO/IEC 15444-1; encoder compliance requires that all codestreams produced within the encoder's supported operating envelope conform to ISO/IEC 15444-1 and decode within reconstruction bounds on a reference decoder.

### 5.1 Supported Encoder Operating Envelope

- **Output format**: Raw ISO/IEC 15444-1 codestream (`NJ2K_CODEC_J2K`: `SOC`, `SIZ`, `COD`, `QCD`, optional `COM`, `SOT`, `SOD`, packet stream, `EOC`).
- **Geometry & components**: Single tile at origin `(0, 0)`, single tile-part, `1..=8` components of matching dimensions up to `4,096 × 4,096` (`<= 67,108,864` total samples), unsigned 8-bit precision, no subsampling.
- **Coding parameters**: `RLCP` progression, `64 × 64` code-blocks, default `2^15 × 2^15` precincts, `1..=33` resolution levels (`2^(numres - 1) <= min(width, height)`), reversible `5/3` lossless or irreversible `9/7` with `1..=100` rate-allocated quality layers, optional standard RCT/ICT on the first three components (`numcomps >= 3`).
- **Unsupported modes**: Any request outside this envelope (multi-tile grids, non-RLCP progression, `POC`, mode switches, `ROI`, `SOP`/`EPH`/`PLT`/`TLM`, `>8`-bit precision, JP2 container writing) is cleanly refused with `NJ2K_E_UNSUPPORTED` or `NJ2K_E_ARGUMENT` before writing output.

### 5.2 Encoder Qualification Evidence

1. **Annex D Parameter Matrix (`conformance_encoder_neoj2k`, 108 / 108 pass)**: Tests 9 odd and power-of-two geometries (`1 × 1`, `3 × 5`, `17 × 37`, `61 × 99`, `64 × 64`, `128 × 1`, `129 × 129`, `257 × 193`, `512 × 512`) × `1..=4` components × 3 coding modes (`5/3` lossless, `9/7` 1-layer, `9/7` 3-layer), verifying `1T == 4T` byte identity, valid Annex A marker syntax, exact `Peak = 0` lossless round-trip, bounded lossy MSE, and sample-exact decoding in ITU-T T.804 reference software (OpenJPEG 2.5.4).
2. **Reference Byte-Identity (`encode_unit`, 3,172+ textures + corpus)**: Produces codestreams **byte-for-byte identical** to OpenJPEG 2.5.4 across the viewer upload configuration space.

---

## 6. Standards-Oriented Departures from OpenJPEG

Where OpenJPEG 2.5.4 diverges from ISO/IEC 15444-1 on edge-case syntax or malformed inputs, `neo-j2k` follows the standard. Full test references are catalogued in [doc/departures.md](departures.md):

- **DP-3**: Reconstructs valid packed-header (`PPM`/`PPT`) tiles whose packet bodies carry zero coded bytes to mid-level grey, per ISO/IEC 15444-1.
- **DP-5**: Enforces normative marker precedence (`tile COC > tile COD > main COC > main COD`, and `QCC`/`QCD`/`RGN` likewise) regardless of marker arrival order (ISO/IEC 15444-1 Annex A.6).
- **DP-6**: Rejects `QCD`/`QCC` segments providing fewer quantization step sizes than the component's sub-band count (`NJ2K_E_HEADER`).
- **DP-7**: Skips unknown marker segments by their declared 16-bit length in both main and tile-part headers (ISO/IEC 15444-1 Annex A.1) instead of scanning raw bytes.
- **DP-8**: Rejects reserved progression order codes and reserved quantization styles (`NJ2K_E_HEADER`).
- **DP-11**: Enforces normative JP2 box ordering (`jP  ` signature followed immediately by `ftyp` and `jp2h`, ISO/IEC 15444-1 Annex I.4 / I.5.3).
- **DP-12**: Replaces main-header `POC` tables with tile-header `POC` tables and bounds layers against the resolved tile layer count (ISO/IEC 15444-1 Annex A.6.6).
- **DP-15**: Ends JP2 codestream reads strictly at the declared `jp2c` box boundary (ISO/IEC 15444-1 Annex I.5.4).
- **DP-16 / DP-18**: Rejects out-of-range encoder input samples, `<3`-component MCT requests, and overflowing `COM` lengths (`>= 65,532` B) with `NJ2K_E_ARGUMENT`.

---

## 7. Reproducing the Conformance Suite

```sh
# 1. Fetch the pinned conformance dataset into .testdata/openjpeg-data (never committed)
python -I tools/fetch_testdata.py

# 2. Configure, build, and run all CTest conformance targets
cmake --preset windows-msvc
cmake --build --preset windows-msvc --target nj2k_conformance
ctest --preset windows-msvc -R "^conformance_" --output-on-failure

# Or run the standalone conformance runner directly across all suites:
build/windows-msvc/tests/Release/nj2k_conformance --a neoj2k --data .testdata/openjpeg-data --suite all
```
