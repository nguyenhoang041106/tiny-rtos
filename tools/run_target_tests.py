#!/usr/bin/env python3
"""Runs test firmware in QEMU. A test passes if QEMU exits with status 0 and
the output holds "PASS" and no "FAIL"."""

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


def main():
    failed = 0
    for elf in sys.argv[1:]:
        status, out = run(elf)
        ok = status == 0 and "PASS" in out and "FAIL" not in out
        print(f"{'ok  ' if ok else 'FAIL'} {elf}")
        if not ok:
            failed += 1
            print(f"  exit status {status}")
            print("".join(f"  | {line}\n" for line in out.splitlines()), end="")
    print(f"{len(sys.argv) - 1 - failed}/{len(sys.argv) - 1} target tests passed")
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
