#!/usr/bin/env python3
"""Runs the interrupt stress firmware over many seeds. Each seed chooses the
tasks' operations and the timer's timing."""

import argparse
import concurrent.futures
import os
import pathlib
import random
import struct
import sys
import tempfile

from run_target_tests import run

SETTINGS_ADDRESS = 0x20300000


def one(elf, directory, seed):
    r = random.Random(seed)
    shortest = max(r.choice([60, 150, 400, 1500, 6000]), 800)
    span = r.choice([7, 97, 1000, 9000])
    path = pathlib.Path(directory) / f"stress-{seed}.bin"
    path.write_bytes(struct.pack("<4I", seed, shortest, span, 600))
    status, out = run(elf, 120, ["-device", f"loader,file={path},force-raw=on,"
                                 f"addr={SETTINGS_ADDRESS:#x}"])
    ok = status == 0 and "PASS stress" in out and "FAIL" not in out
    return seed, ok, status, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf")
    ap.add_argument("--count", type=int, default=60)
    ap.add_argument("--first", type=int, default=1)
    args = ap.parse_args()

    failed = []
    with tempfile.TemporaryDirectory() as directory, \
            concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for seed, ok, status, out in pool.map(
                lambda s: one(args.elf, directory, s),
                range(args.first, args.first + args.count)):
            if not ok:
                failed.append((seed, status, out))
    for seed, status, out in failed[:3]:
        print(f"seed {seed}: exit status {status}")
        print("".join(f"  | {line}\n" for line in out.splitlines()[-6:]), end="")
    print(f"{args.count - len(failed)}/{args.count} stress runs passed")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
