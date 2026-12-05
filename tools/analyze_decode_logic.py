#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
# Copyright (c) 2026, Anne Skydancer (neo-j2k)
"""Summarize paired decode trials, retaining every bucket and unchanged control."""
import argparse
import csv
import json
import statistics
from collections import defaultdict
from pathlib import Path


def analyze(path):
    groups = defaultdict(dict)
    for row in csv.DictReader(Path(path).open()):
        groups[(row['file'], row['kind'], row['reduce'])][row['backend']] = row
    rows = []
    mismatches = []
    allocations = []
    buckets = defaultdict(list)
    for key, backends in groups.items():
        base = backends['base']
        candidate = backends['candidate']
        control = backends.get('control')
        for name, row in backends.items():
            if (row['ok'], row['checksum']) != (base['ok'], base['checksum']):
                mismatches.append([*key, name])
            if any(row[k] != base[k] for k in ('allocs', 'reallocs', 'frees', 'alloc_bytes')):
                allocations.append([*key, name])
        ratio = float(candidate['median_us']) / float(base['median_us'])
        control_ratio = float(control['median_us']) / float(base['median_us']) if control else None
        row = dict(file=key[0], kind=key[1], reduce=int(key[2]), bucket=base['class'],
                   ok=base['ok'] == '1', baseline_us=float(base['median_us']),
                   candidate_us=float(candidate['median_us']), ratio=ratio, control_ratio=control_ratio)
        rows.append(row)
        if row['ok']:
            buckets[(row['bucket'], row['kind'], row['reduce'])].append(row)
    summaries = []
    for (bucket, kind, reduce), items in sorted(buckets.items()):
        ratio = statistics.median(x['ratio'] for x in items)
        controls = [x['control_ratio'] for x in items if x['control_ratio'] is not None]
        summaries.append(dict(bucket=bucket, kind=kind, reduce=reduce, files=len(items),
                              ratio=ratio, improvement_percent=100 * (1 - ratio),
                              control_percent=100 * (statistics.median(controls) - 1) if controls else None))
    return dict(file=str(path), configurations=len(rows), successful=sum(x['ok'] for x in rows),
                hash_status_mismatches=mismatches, allocation_mismatches=allocations,
                median_improvement_percent=100 * (1 - statistics.median(x['ratio'] for x in rows if x['ok'])),
                buckets=summaries, configurations_detail=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv', nargs='+')
    parser.add_argument('--json', required=True)
    parser.add_argument('--summary-csv')
    parser.add_argument('--min-improvement', type=float,
                        help='fail if any successful size/kind/reduce bucket improves by less than this percent')
    args = parser.parse_args()
    results = [analyze(path) for path in args.csv]
    Path(args.json).write_text(json.dumps(results, indent=2) + '\n')
    if args.summary_csv:
        with Path(args.summary_csv).open('w', newline='') as output:
            writer = csv.DictWriter(output, fieldnames=['trial', 'bucket', 'kind', 'reduce', 'files',
                                                       'improvement_percent', 'control_percent'])
            writer.writeheader()
            for result in results:
                for bucket in result['buckets']:
                    writer.writerow(dict(trial=result['file'], **{k: v for k, v in bucket.items() if k != 'ratio'}))
    for result in results:
        print(f"{result['file']}: {result['successful']}/{result['configurations']} successful, "
              f"mismatches={len(result['hash_status_mismatches'])}, "
              f"allocation differences={len(result['allocation_mismatches'])}, "
              f"median improvement={result['median_improvement_percent']:.3f}%")
        for row in result['buckets']:
            if row['kind'] == 'full' and row['reduce'] in (0, 5):
                print(f"  {row['bucket']:>5} full r{row['reduce']} n={row['files']:2} "
                      f"improvement={row['improvement_percent']:+.3f}% control={row['control_percent']}")
    if any(result['hash_status_mismatches'] or result['allocation_mismatches'] for result in results):
        raise SystemExit(1)
    if args.min_improvement is not None:
        below = [(result['file'], bucket) for result in results for bucket in result['buckets']
                 if bucket['improvement_percent'] < args.min_improvement]
        for path, bucket in below:
            print(f"BELOW TARGET {path}: {bucket['bucket']} {bucket['kind']} r{bucket['reduce']} "
                  f"{bucket['improvement_percent']:+.3f}% < {args.min_improvement:.3f}%")
        if below:
            raise SystemExit(1)


if __name__ == '__main__':
    main()
