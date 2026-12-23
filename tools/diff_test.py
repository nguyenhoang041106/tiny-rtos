#!/usr/bin/env python3
"""Runs random task scripts on the kernel in QEMU and on the Python model and
compares the logs. Usage: diff_test.py ELF [--count N] [--first SEED]"""

import argparse
import concurrent.futures
import os
import random
import struct
import sys
import tempfile

from model import FOREVER, Model
from run_target_tests import run

OPS = ["burn", "sleep", "yield", "lock", "unlock", "wait", "post", "send",
       "recv", "setprio"]
SCENARIO_ADDRESS = 0x20300000
MUTEXES, SEMS = 3, 2


def random_timeout(rng):
    return rng.choice([0, FOREVER, FOREVER, rng.randint(1, 12),
                       rng.randint(1, 12), rng.randint(1, 30)])


def random_script(rng, ntasks, levels):
    ops, held = [], []
    if rng.random() < 0.7:
        ops.append(("sleep", rng.randint(1, 10), 0))
    for _ in range(rng.randint(3, 16)):
        r = rng.random()
        if r < 0.24:
            ops.append(("burn", rng.randint(1, 6), 0))
        elif r < 0.44:
            m = rng.randrange(MUTEXES)
            held.append(m)
            ops.append(("lock", m, random_timeout(rng)))
            if rng.random() < 0.5:
                ops.append(("burn", rng.randint(1, 5), 0))
        elif r < 0.55:
            # Mostly release something we took, sometimes something we did not.
            if held and rng.random() < 0.9:
                m = held.pop(rng.randrange(len(held)))
            else:
                m = rng.randrange(MUTEXES)
            ops.append(("unlock", m, 0))
        elif r < 0.63:
            ops.append(("sleep", rng.randint(1, 8), 0))
        elif r < 0.66:
            ops.append(("yield", 0, 0))
        elif r < 0.73:
            ops.append(("wait", rng.randrange(SEMS), random_timeout(rng)))
        elif r < 0.80:
            ops.append(("post", rng.randrange(SEMS), 0))
        elif r < 0.87:
            ops.append(("send", rng.randint(1, 999), random_timeout(rng)))
        elif r < 0.93:
            ops.append(("recv", 0, random_timeout(rng)))
        else:
            ops.append(("setprio", rng.randrange(ntasks),
                        rng.randint(1, levels)))
    # A task must not finish while owning a mutex.
    for m in range(MUTEXES):
        ops.append(("unlock", m, 0))
    return ops


def random_scenario(seed):
    rng = random.Random(seed)
    ntasks = rng.randint(3, 8)
    levels = rng.choice([2, 3, 4, 6])
    return {
        "mutexes": [rng.random() < 0.85 for _ in range(MUTEXES)],
        "sems": [(rng.randint(0, 1), rng.randint(1, 2)) for _ in range(SEMS)],
        "capacity": rng.randint(1, 3),
        "horizon": 150,
        "tasks": [{"prio": rng.randint(1, levels),
                   "ops": random_script(rng, ntasks, levels)}
                  for _ in range(ntasks)],
    }


def encode(s):
    words = [0x53434E31, len(s["tasks"]), s["horizon"]]
    words += [int(x) for x in s["mutexes"]]
    for initial, maximum in s["sems"]:
        words += [initial, maximum]
    words.append(s["capacity"])
    for t in s["tasks"]:
        words += [t["prio"], len(t["ops"])]
        for kind, a, b in t["ops"]:
            words += [OPS.index(kind), a, b]
    return struct.pack("<%di" % len(words), *words)


def run_kernel(elf, scenario, directory, seed):
    path = os.path.join(directory, f"{seed}.bin")
    with open(path, "wb") as f:
        f.write(encode(scenario))
    status, out = run(elf, extra=["-device",
                                  f"loader,file={path},force-raw=on,"
                                  f"addr={SCENARIO_ADDRESS:#x}"])
    lines = [x for x in out.splitlines() if x.startswith(("L ", "END", "OWN"))]
    return status, lines, out


def compare(elf, directory, seed):
    scenario = random_scenario(seed)
    model = Model(scenario)
    want = model.run()
    status, got, out = run_kernel(elf, scenario, directory, seed)
    if status == 0 and got == want:
        return seed, None, model.stats, len(want)
    first = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b),
                 min(len(got), len(want)))
    detail = (f"exit status {status}; first difference at line {first}\n"
              f"  kernel: {got[first] if first < len(got) else out[-300:]!r}\n"
              f"  model:  {want[first] if first < len(want) else None!r}")
    return seed, detail, model.stats, len(want)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf")
    ap.add_argument("--count", type=int, default=300)
    ap.add_argument("--first", type=int, default=1)
    args = ap.parse_args()

    totals, lines, failed = {}, 0, []
    with tempfile.TemporaryDirectory() as directory, \
            concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        jobs = [pool.submit(compare, args.elf, directory, seed)
                for seed in range(args.first, args.first + args.count)]
        for job in jobs:
            seed, detail, stats, n = job.result()
            lines += n
            for k, v in stats.items():
                totals[k] = totals.get(k, 0) + v
            if detail:
                failed.append(seed)
                if len(failed) <= 3:
                    print(f"seed {seed}: {detail}")
    print(f"{args.count - len(failed)}/{args.count} random scenarios match the "
          f"model ({lines} log lines)")
    print("exercised: " + ", ".join(f"{k} {v}" for k, v in totals.items()))
    if failed:
        print("failing seeds:", failed[:20])
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
