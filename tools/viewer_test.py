#!/usr/bin/env python3
"""Opens docs/index.html in Chromium at desktop and phone widths and checks it.
The viewer works out H's waiting time itself from the raw events, so finding
230, 230 and 30 again checks both the trace and the drawing.
It also reads the bars back out of each chart and compares their position with
the events they were drawn from, for the sample in the page and, with
--firmware, for a trace taken from QEMU just now.
Needs: pip install playwright && playwright install chromium
Usage: viewer_test.py [--firmware build/rtos.elf] [screenshot-directory]"""

import pathlib
import re
import sys

from playwright.sync_api import sync_playwright

PAGE = (pathlib.Path(__file__).resolve().parent.parent / "docs" / "index.html").as_uri()
failures = 0


def check(what, ok):
    global failures
    print(f"{'ok  ' if ok else 'FAIL'} {what}")
    failures += not ok


# --- What the chart should show, worked out here from the raw events. --------

def read_runs(trace):
    runs = []
    for line in trace.splitlines():
        f = line.split()
        if f[:2] == ["TRACE", "BEGIN"]:
            runs.append({"ids": {}, "events": []})
        elif f[:1] == ["T"]:
            runs[-1]["ids"][f[2]] = f[1]
        elif f[:1] == ["E"]:
            runs[-1]["events"].append((int(f[1]), f[2], f[3], int(f[4])))
    return runs


def merged(spans):
    out = []
    for a, b in sorted(spans):
        if b - a < 0.5:
            continue
        if out and a - out[-1][1] <= 1.5:
            out[-1][1] = max(out[-1][1], b)
        else:
            out.append([a, b])
    return out


def expected(run):
    ids, events = run["ids"], run["events"]
    running = {n: [] for n in "HML"}
    current, since = None, 0
    for tick, kind, task, _ in events:
        if kind == "run":
            if current:
                running[current].append((since, tick))
            current = next((n for n in "HML" if ids[n] == task), None)
            since = tick
    waiting, asked, blocked = [], None, None
    priority, level, start = [], None, 0
    for tick, kind, task, value in events:
        if task == ids["H"]:
            if kind == "mark" and value == 1:
                asked = tick
            elif kind == "block" and asked is not None:
                blocked = tick
            elif kind == "ready" and blocked is not None:
                waiting.append((blocked, tick))
                blocked = None
        if task == ids["L"] and kind in ("ready", "prio", "exit"):
            new = None if kind == "exit" else value
            if new != level:
                if level is not None:
                    priority.append((start, tick, level))
                level, start = new, tick
    return {"running": {n: merged(v) for n, v in running.items()},
            "waiting": merged(waiting), "priority": priority,
            "deadline": asked + 100}


# --- What the chart does show, read back from the SVG. -----------------------

READ_CHARTS = """() => [...document.querySelectorAll('svg.chart')].map(s => {
    const num = (e, a) => Number(e.getAttribute(a));
    const all = q => [...s.querySelectorAll(q)];
    const rect = r => ({ x: num(r, 'x'), y: num(r, 'y'), w: num(r, 'width'),
                         fill: r.getAttribute('fill') });
    const bad = all('line').find(l => l.getAttribute('stroke') === 'var(--bad)');
    return {
        axis: all(':scope > text:not(.lane)').filter(t => /^\\d+$/.test(t.textContent))
              .map(t => [Number(t.textContent), num(t, 'x')]),
        lanes: all('text.lane').filter(t => /^[HML]$/.test(t.textContent)
                                            && num(t, 'x') === 0)
              .map(t => [t.textContent, num(t, 'y') - 15]),
        rects: all('g.bar rect').map(rect),
        path: (s.querySelector(':scope > path').getAttribute('d')
               .match(/[\\d.]+,[\\d.]+/g) || []).map(v => v.split(',').map(Number)),
        deadline: bad ? num(bad, 'x1') : null,
    };
})"""


def close(got, want, slack=1.5):
    return len(got) == len(want) and all(
        abs(a - c) <= slack and abs(b - d) <= slack
        for (a, b, *_), (c, d, *_) in zip(got, want))


def check_drawing(page, name, trace):
    for n, (chart, run) in enumerate(zip(page.evaluate(READ_CHARTS),
                                         read_runs(trace))):
        want = expected(run)
        (t0, x0), (t1, x1) = chart["axis"][0], chart["axis"][-1]
        scale = (x1 - x0) / (t1 - t0)
        tick = lambda x: t0 + (x - x0) / scale
        label = f"{name}: chart {n + 1}"
        check(f"{label}: the time axis is linear",
              all(abs(x0 + (t - t0) * scale - x) < 0.5 for t, x in chart["axis"]))

        rows = dict(chart["lanes"])
        for lane in "HML":
            solid = [(tick(r["x"]), tick(r["x"] + r["w"] + 1))
                     for r in chart["rects"] if r["y"] == rows[lane]
                     and r["fill"] in ("var(--run)", "var(--held)")]
            check(f"{label}: {lane} is drawn running when it ran",
                  close(merged(solid), want["running"][lane]))
        hatched = [(tick(r["x"] - 0.5), tick(r["x"] + r["w"] + 1.5))
                   for r in chart["rects"]
                   if r["y"] == rows["H"] + 0.5 and r["fill"] == "none"]
        check(f"{label}: H is drawn waiting from block to wake",
              close(merged(hatched), want["waiting"]))

        steps = [(tick(a[0]), tick(b[0]), a[1])
                 for a, b in zip(chart["path"][::2], chart["path"][1::2])]
        heights = {}
        for (_, _, y), (_, _, level) in zip(steps, want["priority"]):
            heights.setdefault(level, set()).add(y)
        ordered = [min(heights[k]) for k in sorted(heights)]
        check(f"{label}: L's priority line follows its priority",
              close(steps, want["priority"])
              and all(len(v) == 1 for v in heights.values())
              and ordered == sorted(ordered, reverse=True)
              and len(set(ordered)) == len(ordered))
        check(f"{label}: the deadline is 100 ticks after H asked",
              chart["deadline"] is not None
              and abs(tick(chart["deadline"]) - want["deadline"]) <= 0.5)


def pasted(events="E 0 ready 2 1\nE 0 run 2 0\nE 5 exit 2 0\n",
           tasks="T 2 H\nT 3 M\nT 4 L\n", end="TRACE END dropped=0\n"):
    return "TRACE BEGIN x\n" + tasks + events + end


ODD_PASTES = [
    ("a run with no TRACE END", pasted() + "TRACE BEGIN y\nT 2 H\n"),
    ("a run cut off by the next one", pasted(end="") + pasted()),
    ("an END with no BEGIN", "E 1 run 2 0\nTRACE END dropped=0\n" + pasted()),
    ("TRACE END without its count", pasted(end="TRACE END\n")),
    ("a garbled event line", pasted("E 0 ready 2 1\nE 0 ru\n")),
    ("an unknown event", pasted("E 0 jump 2 0\n")),
    ("time running backwards", pasted("E 9 run 2 0\nE 3 exit 2 0\n")),
    ("other task names", pasted(tasks="T 2 a\nT 3 b\nT 4 c\n")),
    ("an odd task id", pasted(tasks="T __proto__ H\nT 3 M\nT 4 L\n")),
]


def check_odd_input(browser):
    page = browser.new_page()
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.goto(PAGE)
    page.locator("summary", has_text="Draw your own run").click()

    def draw(text):
        page.click("#reset")
        page.fill("#input", text)
        page.click("#draw")

    for what, text in ODD_PASTES:
        draw(text)
        check(f"odd input, {what}: a message, old charts stay",
              page.locator("#error").inner_text() != ""
              and page.locator("svg.chart").count() == 3)
    check(f"odd input: no script errors {errors}", not errors)
    check("odd input: nothing leaks into every object",
          page.evaluate("({}).state === undefined && ({}).bars === undefined"))

    draw(pasted("E 0 ready 2 1\nE 0 run 2 0\nE 1000000000 exit 2 0\n"))
    try:
        page.wait_for_function(
            "document.querySelectorAll('svg.chart').length === 1", timeout=5000)
        quick = page.locator("svg.chart text").count() < 40
    except Exception:
        quick = False
    check("odd input, a huge tick: drawn quickly with a readable axis", quick)
    page.close()


def fresh_trace(firmware):
    from shell_session import Shell
    shell = Shell(firmware)
    try:
        shell.read_to_prompt()
        shell.run("demo")
        return shell.run("trace")
    finally:
        shell.p.kill()


def main():
    args = sys.argv[1:]
    firmware = None
    if args[:1] == ["--firmware"]:
        firmware, args = args[1], args[2:]
    shots = pathlib.Path(args[0]) if args else None
    with sync_playwright() as p:
        browser = p.chromium.launch()
        fresh = fresh_trace(firmware) if firmware else None
        for name, width, height, scheme in [("desktop", 1280, 900, "light"),
                                            ("phone", 375, 812, "light"),
                                            ("desktop-dark", 1280, 900, "dark"),
                                            ("narrow", 320, 640, "dark")]:
            page = browser.new_page(viewport={"width": width, "height": height},
                                    color_scheme=scheme)
            errors = []
            page.on("pageerror", lambda e: errors.append(str(e)))
            page.on("console", lambda m: m.type == "error" and errors.append(m.text))
            page.goto(PAGE)
            waits = [int(re.search(r"H waited (\d+)", t).group(1))
                     for t in page.locator("#runs .verdict").all_inner_texts()]
            check(f"{name}: waits are 230, 230, 30 ({waits})", waits == [230, 230, 30])
            check(f"{name}: three charts", page.locator("svg.chart").count() == 3)
            overflow = page.evaluate(
                "document.documentElement.scrollWidth - window.innerWidth")
            check(f"{name}: no sideways scrolling ({overflow}px)", overflow <= 0)
            outside = page.evaluate("""() => [...document.querySelectorAll('svg.chart')]
                .flatMap(s => [...s.querySelectorAll('text')].filter(t => {
                    const a = t.getBoundingClientRect(), b = s.getBoundingClientRect();
                    return a.right > b.right + 8 || a.left < b.left - 1; })
                  .map(t => t.textContent))""")
            check(f"{name}: no chart label cut off {outside}", not outside)
            sample = page.locator("#sample").text_content()
            check_drawing(page, name, sample)
            if shots:
                page.screenshot(path=str(shots / f"viewer-{name}.png"), full_page=True)
            if fresh:
                page.locator("summary", has_text="Draw your own run").click()
                page.fill("#input", fresh)
                page.click("#draw")
                check(f"{name}: a trace taken from QEMU just now draws",
                      page.locator("#error").inner_text() == ""
                      and page.locator("svg.chart").count() == 3)
                check_drawing(page, f"{name}, fresh trace", fresh)
                page.click("#reset")
                page.locator("summary", has_text="Draw your own run").click()

            bar = page.locator("svg.chart g.bar").first
            bar.hover()
            check(f"{name}: hovering a bar explains it",
                  "tick" in page.locator("#tip").inner_text())
            page.locator("#runs summary").first.click()
            check(f"{name}: table opens with rows",
                  page.locator("#runs table tbody tr").first.is_visible())
            overflow = page.evaluate(
                "document.documentElement.scrollWidth - window.innerWidth")
            check(f"{name}: table does not widen the page", overflow <= 0)

            page.locator("summary", has_text="Draw your own run").click()
            page.fill("#input", "nonsense")
            page.click("#draw")
            check(f"{name}: bad input gets a message, old charts stay",
                  "TRACE BEGIN" in page.locator("#error").inner_text()
                  and page.locator("svg.chart").count() == 3)
            # The run's name is the one pasted word the page displays.
            page.fill("#input", pasted(end="TRACE END dropped=3\n").replace(
                "BEGIN x", "BEGIN <img/src=x/onerror=alert(1)>"))
            page.click("#draw")
            check(f"{name}: a cut-off trace is labelled",
                  "Incomplete" in page.locator("#runs").inner_text())
            check(f"{name}: pasted text is never run as markup",
                  page.locator("#runs img").count() == 0)
            check(f"{name}: no script errors {errors}", not errors)
            page.close()
        check_odd_input(browser)
        browser.close()
    print("viewer " + ("FAILED" if failures else "passed"))
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
