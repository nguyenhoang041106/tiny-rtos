#!/usr/bin/env python3
"""Runs the demo in QEMU and puts its real trace into docs/index.html."""

import re
import sys

from shell_session import Shell

PAGE = "docs/index.html"


def main():
    shell = Shell(sys.argv[1] if len(sys.argv) > 1 else "build/rtos.elf")
    try:
        shell.read_to_prompt()
        shell.run("demo")
        out = shell.run("trace")
    finally:
        shell.p.kill()
    trace = out[out.index("TRACE BEGIN"):out.rindex("TRACE END dropped=")]
    trace += out[out.rindex("TRACE END dropped="):].splitlines()[0] + "\n"
    with open(PAGE) as f:
        page = f.read()
    page, n = re.subn(r'(<script type="text/plain" id="sample">\n).*?(</script>)',
                      lambda m: m.group(1) + trace + m.group(2), page,
                      flags=re.S)
    assert n == 1
    with open(PAGE, "w") as f:
        f.write(page)
    print(f"wrote {trace.count(chr(10))} trace lines into {PAGE}")


if __name__ == "__main__":
    main()
