<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026, Anne Skydancer (neo-j2k) -->

# Partial-request decode corrections — 2026-12-05

Baseline: main `0b5283d`, including PRs #41 and #42. This follows the earlier
[decode audit](decode-logic-bench-2026-12-05.md) and its `a83b6f0` candidate.
Acceptance requires at least 1.5% lower median latency in **every successful
size/request-kind/reduce bucket**, with full-decode gains preserved. An overall
median alone is insufficient.

**Result:** the final two clean builds exceed the 1.5–2% bucket target in
both APIs, with matching outputs/statuses and unchanged native allocation
counts. Full-decode gains against main are preserved.

## Partial-request corrections

- Specialize the existing significance, refinement and cleanup passes for
  16×16 code-blocks, retaining both VSC variants and the original RAW path.
  These dimensions occur naturally in reduced-resolution images. Refinement
  handles its four fixed rows explicitly, removing the bit-scan and variable
  row-index calculation used by the general sparse loop. The arithmetic,
  sample order, context order and resulting flags are unchanged. The existing
  64×64 kernels remain in place.
- Skip Delta_b calculations for reversible bands and discarded resolutions.
  Keep each band's exponent and bit-plane count for packet parsing.
- For LL-only reconstruction, skip rectangle preparation and calls into the
  wavelet transform and scratch estimator that would immediately return.
  Color-transform validation and output still run.
- Allocate fully assigned tile/component/resolution/precinct structures
  without an initial redundant zeroing pass. Decoded code-block state remains
  zero initialized at every resolution.
- Inline retained-block allocation in the header and working arenas, keeping
  their original growth, budgets, failure classification and retention paths.
  WorkArena high-water accounting still includes block headers. No fields,
  cache, allocation or instruction-set requirement is added.
- Handle unit sampling divisors directly and make the small quantization-step
  accessor available for inlining without link-time optimization.

## Partial-request performance check

Both clean builds exceed **2% in every one of the 79 successful buckets**
for each API. The second build has identical executable `.text` sections;
its benchmark uses a different DLL load order. All 553 configurations complete
in each sweep, with 536 native successes plus 17 identical guard refusals,
and 553 compatibility successes. Hashes/statuses match throughout. Native
allocation/free counts and allocation-byte totals match main throughout.

| API / clean build | Smallest bucket gain | Median configuration gain |
|---|---:|---:|
| Native 1 | 3.13% | 15.45% |
| Native 2 | 3.30% | 15.39% |
| Compatibility 1 | 4.11% | 11.51% |
| Compatibility 2 | 4.22% | 11.35% |

The formerly regressing 512-pixel reduce-5 partial buckets:

| API | Budget request gain, both builds | First request gain, both builds |
|---|---:|---:|
| Native | 6.20–6.43% | 6.29–6.30% |
| Compatibility | 4.90–5.46% | 4.44–5.15% |

[All 316 per-trial bucket results](decode-partial-bench-2026-12-05.csv)
include controls and every full/budget/first/reduce combination. Acceptance
is applied to each bucket, not only the medians above. The final analysis
also passes `--min-improvement 2`.

Individual requests still have small negative paired ratios: the worst
observed slowdown is 0.79% native and 1.32% compatibility. None reaches
1.5% in any final trial. Bucket acceptance does not imply a guaranteed gain
for every individual image/request.

## Full-decode check

Full-image reduce-0 gains against main remain positive in every size bucket:

| Size bucket | Native gain, both builds | Compatibility gain, both builds |
|---|---:|---:|
| 32 | 15.36–15.50% | 5.11–5.76% |
| 64 | 14.93–14.96% | 13.84–14.53% |
| 128 | 10.27–10.40% | 10.26–10.38% |
| 256 | 5.79–5.79% | 6.02–6.07% |
| 512 | 6.38–6.44% | 5.25–5.28% |
| 1024 | 4.02–4.20% | 4.59–4.75% |
| >1024 | 4.03–4.16% | 4.46–4.48% |

A separate paired reduce-0 sweep compares the final rebuild directly with
the saved `a83b6f0` binaries, using 50 ms / minimum seven iterations.
Outputs/statuses and native allocation counts match. Changes relative to
that already optimized candidate are:

| Size bucket | Native additional gain | Compatibility additional gain |
|---|---:|---:|
| 32 | +3.65% | +3.19% |
| 64 | +4.19% | +3.07% |
| 128 | +3.29% | +3.09% |
| 256 | -0.19% | +0.62% |
| 512 | +0.64% | +1.89% |
| 1024 | -0.04% | +0.40% |
| >1024 | +0.11% | +0.95% |

The two negative native comparisons are 0.04% and 0.19%; there is no
material loss of the previous full-decode gains. Full-decode improvement
against main remains at least 4.02% native and 4.46% compatibility.

## Measurement protocol

Same 81-file corpus, machine and settings as the previous audit: Ryzen 9
9950X3D, MSVC 19.51.36260.0, Windows x64, AVX2, RelWithDebInfo,
`windows-msvc` preset. Stage timers disabled. Native retained-memory viewer
requests and fresh-codec OpenJPEG compatibility requests are measured
separately. Native viewer guards refuse 17 configurations identically.

Each process loads main, a byte-identical main control, and candidate. Requests
alternate in rotating backend order, pinned to logical CPU 7. Hashes/status
and heap counters are checked outside timing. Per-file candidate/main median
latency ratios are summarized by size, request kind and reduce factor;
positive improvement means lower latency. Allocation counters are available
only on the native backend; compatibility placeholders are not heap evidence.
The paired main control estimates process/order/address-layout noise.

The full sweep covers all configured full/budget/first requests at reduce
0–5, with target-ms=100, min-iters=7, max-iters=100001, budget-min=6.
A second clean build is checked with target-ms=50 and a different DLL load
order; the larger iteration limit prevents tiny requests hitting the old
1001-iteration cap before their timing target. The two
512-pixel reduce-5 partial cases were also measured with target-ms=500 and
min-iters=101. This report retains all measured buckets, rather than only
full-image results.

The analysis command enforces the target:

```powershell
python tools/analyze_decode_logic.py trial.csv --json trial-analysis.json --min-improvement 1.5
```

The unchanged-code main control is byte-identical to baseline. Control
offsets are retained in the CSV; some tiny compatibility requests differ by
8–9% between loaded copies of identical code. DLL/heap layout is a possible
cause, but was not isolated. The limiting
performance buckets have control offsets near zero, and both candidate load
orders clear the target. This is one reason to report paired per-bucket
results and the repeat rather than a single aggregate.

## Correctness check

The clean build passed 133 tests, with zero failures. Two class-1 conformance
tests were skipped because their external data is not installed. The complete
135-test CTest run took 109.23 seconds, including threaded decoding. The
second clean rebuild also passed all six focused Tier-1/decode/arena checks.

Frozen Tier-1 comparisons exercise every code-block style and edge dimensions
including 16×16, MQ masks, RAW/LAZY, RESET, segmentation symbols, malformed
segments and truncated input. Independent source review confirmed that earlier
rows' MU updates cannot alter later refinement eligibility or context.
Existing prefix, progression, tile override, component-selection, memory-limit,
threaded, encoder and API tests are included in the complete suite. New direct
arena tests check alignment, non-overlap/content, failure classes, budgets,
large-block behavior, retention and balanced releases; WorkArena additionally
checks marks, rewind and high-water accounting.

## Limits and rejected trials

These measurements establish the tested buckets on this machine and compiler;
they do not guarantee a percentage for every image, CPU or compiler. No new
ISA-specific mechanism is used. Sharing a header-geometry helper, alternative
refinement-index arithmetic and moving 16×16 dispatch outside the pass loop
failed the paired performance checks and were removed. Deferred initialization
of discarded-resolution code-blocks was also removed: its small prefix benefit
did not justify additional state-lifetime complexity or reduced full-file results.

## Binary provenance

SHA-256 of the baseline DLLs (the controls are byte-identical), previous
candidate, and executable code sections shared by both clean final builds:

| Artifact | SHA-256 |
|---|---|
| logic-artifacts/baseline/neoj2k.dll | `83dba24acbc9703c0536c30b9ccc9527edf3734e3f1727d110a206ebd1d19635` |
| logic-artifacts/baseline/openjp2.dll | `958b51e385700200717bf3d438c69785869e6b2f899e6816a6fa3da42d5854bf` |
| previous a83b6f0 neoj2k.dll | `40216f5e188c6e17c81f38f01db4f671dbf2ec2d090d46b0e833dc715e5295b6` |
| previous a83b6f0 openjp2.dll | `f39c97728ead2e1ec9def5e04eb32b7387dbb5f0552140a6f98c2e4604a05f0b` |
| Both final builds: neoj2k.dll `.text` | `84f93dadd70cbd59af811d99cdd1e6e5eefb9c0feb898094b2f7eeb9424bdae8` |
| Both final builds: openjp2.dll `.text` | `2a8daebe8a8e749bff34bd78ed94950cef3a5bdb6ec214cc09a800fe3714d106` |
