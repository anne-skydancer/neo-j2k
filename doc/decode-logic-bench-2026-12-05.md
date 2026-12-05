<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026, Anne Skydancer (neo-j2k) -->

# Decode logic optimization — 2026-12-05

This is the historical `a83b6f0` measurement. The subsequent
[partial-request corrections](decode-partial-bench-2026-12-05.md) record the
follow-up implementation and its separate acceptance checks.

Baseline: main `0b5283d`, including PRs #41 and #42. Candidate:
`codex/decode-common-logic`. The target is a repeatable 1.5–2% reduction in
decode time across image-size buckets, with output/status and allocation
identity. Performance acceptance uses individual buckets, not an aggregate
that could hide a slowdown.

**Conclusion:** full-decode size buckets exceed the target on the tested
machine, including a rebuild. A uniform improvement across every request kind
is not achieved: some partial-request buckets regress. This is a tested,
reviewable optimization candidate, not an all-path no-regression result.

## Accepted logic changes

- Reuse the validated tile/component/resolution geometry when constructing
  Tier-2's packet iterator. Initialize its fully assigned arrays directly.
- Resolve a zero-bitplane tag-tree value in one root-to-leaf walk instead of
  rebuilding that walk at each successive threshold. Keep the inclusion-tree
  threshold decoder. The frozen differential test compares values, every node,
  every bit-reader field and consumed-bit counts, including EOF and stuffing.
- Compute each band's area-of-interest bounds once per block walk. Preserve
  both intersection checks, block order and validation, including degenerate
  geometry.
- Skip the serial largest-block sizing walk when retained Tier-1 capacity
  already covers all tile input bytes plus sentinel padding. Otherwise use the
  original exact sizing/reservation path. Tier-2's contributions are disjoint
  portions of those input bytes.
- In MSVC/Clang's MQ decision, select interval `a` directly instead of masking
  and combining both alternatives. Keep register `c`'s masked update and GCC's
  mask implementation. MSVC's inspected static code changes the interval
  update from multiple conditional moves and an OR to one conditional move,
  without adding a decision-dependent branch.
- Keep MQ registers local through partial code-block stripes as well as full
  stripes, then upload once at the end of each pass. This removes repeated
  field accesses and preserves each pixel's flag/sign update order. It also
  addresses the tiled odd-origin regression found during repeated measurements.

The final patch uses the existing instruction-set floor and preserves the
decoder's numeric operations, messages and memory ownership. It adds no
mutable global state or per-image cache.

## Measurement protocol

Windows, Ryzen 9 9950X3D, eight logical processors exposed, MSVC 19.51.36260.0,
CMake 4.4.4, `windows-msvc` RelWithDebInfo/AVX2 preset. Stage timers are disabled.
Baseline and candidate were built with identical settings; the native DLL uses
the repository's existing link-time optimization setting.

`nj2k_bench` loads baseline, a byte-identical baseline control, and candidate in
one process. Requests alternate with rotating backend order, pinned to logical
CPU 7. Backend argument order also rotates between separate trials. Identity
hashing and allocation counting occur outside timed rounds. Other processes
remain active; each run records their CPU load.

The input manifest is `logic-files.txt` beside the local worktree's logs:
65 existing generated corpus files, ten existing synthetic RGB inputs at
64–2048 pixels, and six deterministic 2048² RGB 9/7 cases at code-block sizes
8/64 and rate 0/20/1000. The latter use `GeneratedSpec` defaults except
w=h=2048, comps=3, irreversible=true, cbw=cbh as named and one rate layer.
Rate 0 is untruncated irreversible coding, not reversible 5/3.

For each trial, compare successful decodes per file before taking the median
ratio within a harness size/kind/reduce bucket. Improvement is
`100 * (1 - candidate_us / baseline_us)`; positive means lower latency.
Identical refusals remain in the identity checks but not in speed summaries.
The control's paired ratio records measurement/layout noise directly.

## Final measurements

The three final native trials completed all 553 configurations each (536
successful decodes, 17 identical viewer refusals). Every output hash, status,
allocation/free count and allocation-byte total matched. Median improvement
across successful configurations was 13.10%, 13.23% and 13.01%.

The compatibility sweep completed 553 successful configurations, with identical
output hashes/statuses. Its median improvement was 9.14%. The compatibility
backend does not expose allocation counters; its placeholder values are not
an independent heap measurement.

Full-image decode results, median paired per-file improvement within each
existing harness size bucket:

| Size bucket | Native files | Native improvement, three trials | Compatibility improvement |
|---|---:|---:|---:|
| 32 | 10 | 11.18–12.20% | 3.67% |
| 64 | 44 | 13.91–14.95% | 13.12% |
| 128 | 5 | 10.46–10.89% | 10.06% |
| 256 | 2 | 6.17–6.30% | 5.60% |
| 512 | 3 | 5.88–6.01% | 5.34% |
| 1024 | 3 | 4.84–5.04% | 4.59% |
| >1024 | 9 | 4.96–5.55% | 3.25% |

Compatibility accepts three additional 64-bucket and two additional >1024
full-image cases that the native viewer guard refuses. Native full-decode
control medians ranged from approximately −0.20% to +1.13%; the larger
improvements clearly exceed that control variation. Smaller reduced requests
had noisier control ratios, all retained in the accompanying CSV.

**The full-decode target is exceeded, but the stricter target for every request
kind is not met.** Of 79 native size/kind/reduce buckets, 77 exceeded 1.5% in
all three trials. The 512 bucket's reduce-5 budget requests were approximately
0.52–0.63% slower; its first-600-byte requests were 1.04–1.50% slower. The
largest consistent per-file exception was around 0.2 microseconds on a
15-microsecond prefix request. No successful per-file configuration was more
than 1.5% slower in all three trials. These exceptions are not hidden by the
aggregate median or described as universal speedups.

The native trials took 155.44/155.65/155.68 seconds; compatibility took 165.95
seconds. Other-process CPU load means were 19.70/16.92/18.58% and 20.50%,
respectively. Every run completed its planned configuration count.

### Rebuild sensitivity

After rejecting the final exploratory variants, the same accepted logic was
restored and rebuilt. The DLL text sections were not byte-identical to the
saved binaries, so that rebuild was measured explicitly against both main and
the saved candidate, rather than assuming equivalent generated performance.
It again matched all 553 native hashes/statuses and allocation counts (536
successful decodes). Its median improvement was 10.43%, versus approximately
13% in the saved build. Median rebuilt/saved latency was 1.01964; individual
ratios ranged from 0.97697 to 1.06676.

| Full-decode size bucket | Rebuilt native improvement | Rebuilt compatibility improvement |
|---|---:|---:|
| 32 | 9.66% | 3.17% |
| 64 | 11.94% | 12.64% |
| 128 | 9.10% | 8.79% |
| 256 | 6.17% | 5.81% |
| 512 | 6.16% | 5.49% |
| 1024 | 5.03% | 3.75% |
| >1024 | 4.97% | 4.49% |

The rebuilt compatibility sweep again completed 553 successful configurations
with identical outputs/statuses; median improvement was 7.50%. Its 512
reduce-5 budget/prefix buckets were approximately 3.11%/2.95% slower.

This check supports the full-decode gains across builds, but weakens any
claim about uniformly improving tiny requests. The rebuild's 256 reduce-4
budget/reduce-5 prefix bucket medians were 1.55%/2.82% slower, and the 512
reduce-5 budget/prefix medians were 5.18%/5.48% slower. Some individual tiny
cases were approximately 6% slower. Therefore this remains a reviewable
candidate with known partial-request regressions, not a recommendation to
merge on a blanket no-regression or every-path-1.5% claim.

The recorded full-decode target is exceeded in both builds. A strict target
for every partial-request bucket remains outstanding and would require
further work on those paths, with build controls retained.

## Validation

The final complete MSVC/AVX2 CTest run completed in 104.78 seconds: 131 passed,
zero failed, two external class-1 conformance tests skipped because their
external dataset was unavailable. This includes the new frozen tag-tree test,
both MQ implementations against the frozen/independent Tier-1 references,
decode units and thread stress, all registered whole/prefix/cut/layer checks,
floating-point environment checks, compatibility/ABI checks and fuzz replays.

After restoring and rebuilding the accepted source, the complete suite was
run again: 131 passed, zero failed, the same two external-data skips, 104.40
seconds. The rebuild's native and compatibility sweeps again had no
hash/status mismatches; native allocator counts and bytes also matched.

The targeted odd-origin tiled fixture changed from a repeatable reduce-1
slowdown to 180.393→159.483 microseconds (11.59% faster than main) after keeping
registers local through partial stripes. Its full decode changed
672.156→559.002 microseconds (16.83% faster). Every targeted output/status
matched; final broad measurements below include these cases again.

## Reproduction and evidence

The raw `logic-accepted-*.csv`, `.json` and `.log` files remain alongside the
isolated worktree. `tools/analyze_decode_logic.py` summarizes them and retains
all per-configuration ratios, identity/allocation differences and bucket
results in JSON. Each final measurement is time-boxed and its JSON records
whether the planned configuration count completed.

Example native run, with separately preserved builds:

```powershell
build/windows-msvc/bench/RelWithDebInfo/nj2k_bench.exe `
  --a neolib:logic-artifacts/baseline/neoj2k.dll=base `
  --a neolib:logic-artifacts/control/neoj2k.dll=control `
  --a neolib:logic-artifacts/accepted/neoj2k.dll=candidate `
  --files logic-files.txt --mode viewer --kinds full,budget,first --reduce 0-5 `
  --target-ms 120 --min-iters 7 --max-iters 1001 --budget-min 6 --pin 7 `
  --csv trial.csv --json trial.json
python tools/analyze_decode_logic.py trial.csv --json trial-analysis.json
```

Use `lib:<path>/openjp2.dll=<name>` instead of `neolib:` for the compatibility
API. The retained native-memory path and fresh-codec compatibility path are
measured separately.

## Rejected experiments and limits

The refinement index divide-to-shift rewrite, shifted PEXT masks and packed
sign lookup table did not improve the relevant controls. Selecting both MQ
registers encouraged a data-dependent branch and slowed dense cases by about
21%; only the interval selection is retained.

A PEXT sign-index experiment improved this machine, but was removed from the
production patch. PEXT is microcoded on early AMD Zen processors despite their
BMI2 support; [primary instruction measurements](https://uops.info/html-instr/PEXT_R32_R32_R32.html)
show why ISA compatibility alone would not justify enabling it everywhere.
The accepted MQ change needs no CPU-specific tuning choice.

Keeping the original MQ interval mask only in generic kernels made the tiny
prefix cases worse (approximately 3–5% slower than main), as did removing the
band-bound hoist. Both exploratory variants were rejected and restored.

Before retaining registers through partial stripes, three broad trials found
an approximately 2–3% slowdown on `tile_origin_61x47.j2k` at reduce 1. Stage
comparisons isolated it to MQ code generation, not geometry reuse, tag trees
or retained-buffer sizing. The final partial-stripe change is validated
against that fixture and the complete frozen Tier-1 tests.

These are synthetic/corpus measurements on one Windows/MSVC/AVX2 machine.
They establish the tested bucket results, not a speed guarantee for every
image, compiler, processor or thread count. Native viewer restrictions can
refuse inputs that the compatibility API accepts. Threaded correctness is
validated separately from the single-thread timing measurements.
