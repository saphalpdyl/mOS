#!/usr/bin/env python3
"""Compares two pcaps frame by frame, bytes only. Usage: compare.py <expected> <got>. Exit 0 if equal."""

import sys

from pcapio import read_frames


def hexdiff(a, b):
    for off in range(0, max(len(a), len(b)), 16):
        x, y = a[off:off + 16].hex(" "), b[off:off + 16].hex(" ")
        print(f"    {off:4} {x:<47} {'|' if x == y else '*'} {y}")


expected, got = read_frames(sys.argv[1]), read_frames(sys.argv[2])
bad = 0

for i in range(max(len(expected), len(got))):
    if i >= len(got):
        print(f"  frame {i}: MISSING ({len(expected[i])} B expected)")
        bad += 1
    elif i >= len(expected):
        print(f"  frame {i}: EXTRA ({len(got[i])} B)")
        bad += 1
    elif expected[i] != got[i]:
        print(f"  frame {i}: DIFFERS (expected {len(expected[i])} B, got {len(got[i])} B), left expected, right got:")
        hexdiff(expected[i], got[i])
        bad += 1

print(f"{len(got)}/{len(expected)} frames, {bad} mismatched")
sys.exit(1 if bad else 0)
