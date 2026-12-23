#!/usr/bin/env python3
"""Runs test firmware in QEMU. A test passes if QEMU exits with status 0 and
the output holds "PASS" and no "FAIL".

A test that is meant to crash prints "EXPECT <text>" lines first. It passes if
QEMU then exits with status 3 (a kernel panic) and every text appears after
them."""

import re
import subprocess
import sys

QEMU = [
    "qemu-system-arm", "-machine", "mps2-an385", "-nographic", "-monitor", "none",
    "-serial", "stdio", "-semihosting-config", "enable=on,target=native",
    # Time is counted in instructions, so runs repeat exactly and idle time
    # costs nothing.
    "-icount", "shift=5,sleep=off",
]


def run(elf, timeout=60, extra=()):
    try:
        p = subprocess.run(
            QEMU + list(extra) + ["-kernel", elf], capture_output=True,
            text=True, errors="replace", timeout=timeout, stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired as e:
        out = e.stdout or b""
        return 124, out.decode(errors="replace") if isinstance(out, bytes) else out
    return p.returncode, p.stdout + p.stderr


def passed(status, out):
    if "FAIL" in out:
        return False
    expected = list(re.finditer(r"^EXPECT (.+?)\r?$", out, re.M))
    if not expected:
        return status == 0 and "PASS" in out
    after = out[expected[-1].end():]
    return status == 3 and all(m.group(1) in after for m in expected)


def main():
    failed = 0
    for elf in sys.argv[1:]:
        status, out = run(elf)
        ok = passed(status, out)
        print(f"{'ok  ' if ok else 'FAIL'} {elf}")
        if not ok:
            failed += 1
            print(f"  exit status {status}")
            print("".join(f"  | {line}\n" for line in out.splitlines()), end="")
    print(f"{len(sys.argv) - 1 - failed}/{len(sys.argv) - 1} target tests passed")
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
