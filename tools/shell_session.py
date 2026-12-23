#!/usr/bin/env python3
"""Drives the shell in QEMU over its serial port, the way a person would, and
checks what comes back.

The demo's expected numbers are worked out by hand from the script in
app/demo.c. L takes the resource at tick 0 and needs 40 ticks of CPU with it.
H asks for it at tick 10. M wakes at tick 15 and computes for 200 ticks.
  Without inheritance M runs first: H waits (40 - 10) + 200 = 230 ticks.
  With inheritance M cannot: H waits 40 - 10 = 30 ticks.
"""

import os
import re
import select
import subprocess
import sys
import time

PROMPT = "rtos> "


class Shell:
    def __init__(self, elf):
        self.p = subprocess.Popen(
            ["qemu-system-arm", "-machine", "mps2-an385", "-nographic",
             "-monitor", "none", "-serial", "stdio", "-semihosting-config",
             "enable=on,target=native", "-icount", "shift=5", "-kernel", elf],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT)
        self.log = ""

    def read_to_prompt(self, timeout=30):
        out, end = "", time.time() + timeout
        while not out.endswith(PROMPT):
            left = end - time.time()
            if left <= 0 or not select.select([self.p.stdout], [], [], left)[0]:
                raise AssertionError(f"no prompt, got: {out!r}")
            chunk = os.read(self.p.stdout.fileno(), 4096)
            if not chunk:
                raise AssertionError(f"QEMU ended, got: {out!r}")
            out += chunk.decode(errors="replace").replace("\r", "")
        self.log += out
        return out

    def run(self, line):
        self.p.stdin.write(line.encode() + b"\n")
        self.p.stdin.flush()
        return self.read_to_prompt()


failures = 0


def check(what, ok, detail=""):
    global failures
    print(f"{'ok  ' if ok else 'FAIL'} {what}")
    if not ok:
        failures += 1
        print("".join(f"  | {x}\n" for x in detail.splitlines()), end="")


def main():
    shell = Shell(sys.argv[1])
    try:
        shell.read_to_prompt()

        out = shell.run("help")
        check("help lists the commands",
              all(c in out for c in ("ps", "demo", "trace", "uptime", "exit")),
              out)

        out = shell.run("ps")
        check("ps shows the shell running and the idle task",
              re.search(r"^shell +run +4 +4 ", out, re.M) is not None
              and re.search(r"^idle +ready +0 +0 ", out, re.M) is not None, out)

        out = shell.run("uptime")
        check("uptime counts ticks", re.search(r"\d+ ticks", out), out)

        out = shell.run("nonsense")
        check("unknown command is reported",
              "unknown command: nonsense" in out, out)

        out = shell.run("upx\btime")
        check("backspace edits the line", re.search(r"\d+ ticks", out), out)

        for _ in range(2):  # twice: the demo must be repeatable
            out = shell.run("demo")
            waited = [int(x) for x in re.findall(r"H waited +(\d+) ticks", out)]
            check("demo: H waits 230, 230 and 30 ticks",
                  waited == [230, 230, 30], out)
        check("deadline missed twice, then met",
              re.findall(r"deadline (MISSED|met)", out)
              == ["MISSED", "MISSED", "met"], out)
        demo_output = out

        rows = re.findall(r"^  L prio (.*)$", out, re.M)
        check("L's priority rises to 3 only with inheritance",
              len(rows) == 3 and "3" not in rows[0] and "3" not in rows[1]
              and "3" in rows[2], out)

        out = shell.run("trace")
        check("trace dumps three runs",
              len(re.findall(r"^TRACE BEGIN ", out, re.M)) == 3
              and len(re.findall(r"^TRACE END dropped=0$", out, re.M)) == 3, out)

        out = shell.run("demo pi")
        check("one variant can be run alone",
              re.findall(r"H waited +(\d+) ticks", out) == ["30"], out)

        out = shell.run("ps")
        check("finished demo tasks are listed as done",
              len(re.findall(r"^[HML] +done ", out, re.M)) == 3, out)

        shell.p.stdin.write(b"exit\n")
        shell.p.stdin.flush()
        check("exit ends QEMU with status 0", shell.p.wait(timeout=10) == 0)

        if len(sys.argv) > 2:
            with open(sys.argv[2], "w") as f:
                f.write(demo_output)
    except (AssertionError, subprocess.TimeoutExpired) as e:
        check("session", False, str(e))
    finally:
        shell.p.kill()
    print("shell session " + ("FAILED" if failures else "passed"))
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
