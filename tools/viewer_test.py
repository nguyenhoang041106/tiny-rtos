#!/usr/bin/env python3
"""Opens docs/index.html in Chromium at desktop and phone widths and checks it.
The viewer works out H's waiting time itself from the raw events, so finding
230, 230 and 30 again checks both the trace and the drawing.
Needs: pip install playwright && playwright install chromium
Usage: viewer_test.py [screenshot-directory]"""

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


def main():
    shots = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else None
    with sync_playwright() as p:
        browser = p.chromium.launch()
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
            if shots:
                page.screenshot(path=str(shots / f"viewer-{name}.png"), full_page=True)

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
            page.fill("#input", "TRACE BEGIN x\nT 1 <img src=x onerror=alert(1)>\n"
                                "TRACE END dropped=3\n")
            page.click("#draw")
            check(f"{name}: a cut-off trace is labelled",
                  "Incomplete" in page.locator("#runs").inner_text())
            check(f"{name}: pasted text is never run as markup",
                  page.locator("#runs img").count() == 0)
            check(f"{name}: no script errors {errors}", not errors)
            page.close()
        browser.close()
    print("viewer " + ("FAILED" if failures else "passed"))
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
