#!/usr/bin/env python3
"""Writes the Nirmala logo for the website: path data for the React pages (ota-dashboard/components/site/brand-paths.ts) and
standalone files (ota-dashboard/public/brand/): nirmala-logo.svg (navy and teal on a light page, white and aqua on a dark one, chosen inside
the file by the device's prefers-color-scheme: for READMEs and other places that just show the file) and two copies with fixed colours,
nirmala-logo-light.svg and nirmala-logo-dark.svg. The top bar shows those two, one at a time: the page's own light / dark button decides
(an <img> cannot see it, so the file itself cannot follow it).

It uses the geometry that tools/brand/gen_brand.py traced from the logo for the kiosk (the drop with the bloom cut out, and the "nirmala"
centre lines), so the site and the kiosk screen show the same logo. Run: python3 tools/brand/gen_svg.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import gen_brand as b    # noqa: E402  (needs Pillow, like gen_brand itself)

OUT = os.path.join(b.ROOT, "ota-dashboard", "components", "site", "brand-paths.ts")
f = lambda v: ("%.2f" % v).rstrip("0").rstrip(".")


def mark():
    cx, top, r, cy = b.CX, b.TOP, b.R, b.CY
    k = 0.5523 * r
    drop = (f"M{f(cx)} {f(top)}C{f(cx + 7.94)} {f(top + 8.99)} {f(cx + r)} {f(cy - 13.64)} {f(cx + r)} {f(cy)}"
            f"C{f(cx + r)} {f(cy + k)} {f(cx + k)} {f(cy + r)} {f(cx)} {f(cy + r)}"
            f"C{f(cx - k)} {f(cy + r)} {f(cx - r)} {f(cy + k)} {f(cx - r)} {f(cy)}"
            f"C{f(cx - r)} {f(cy - 13.64)} {f(cx - 7.94)} {f(top + 8.99)} {f(cx)} {f(top)}Z")
    bot, notch = 81.49, 68.63
    p = lambda dx, y: f"{f(cx + dx)} {f(y)}"
    bloom = (f"M{p(-18.33, 66.53)}C{p(-12.2, 66.68)} {p(-9.43, 67.62)} {p(-5.36, notch)}"
             f"C{p(-5.36, 63.15)} {p(-3.45, 58.49)} {p(0, 54.87)}C{p(3.45, 58.49)} {p(5.36, 63.15)} {p(5.36, notch)}"
             f"C{p(9.43, 67.62)} {p(12.2, 66.68)} {p(18.33, 66.53)}C{p(17.39, 75.84)} {p(8.9, bot)} {p(0, bot)}"
             f"C{p(-8.9, bot)} {p(-17.39, 75.84)} {p(-18.33, 66.53)}Z")
    return {"viewBox": f"{f(cx - r)} {f(top)} {f(2 * r)} {f(b.FOOT - top)}", "d": drop + bloom}      # fill-rule: evenodd


def simplify(points, epsilon):
    """Ramer-Douglas-Peucker: fewer points on the flattened curves, no visible change at the sizes the site uses."""
    if len(points) < 3:
        return points
    (x1, y1), (x2, y2) = points[0], points[-1]
    length = ((x2 - x1) ** 2 + (y2 - y1) ** 2) ** 0.5
    if length < 1e-6:      # a closed loop (the bowl of an "a"): split it at the point farthest from the start
        far, index = max((((x - x1) ** 2 + (y - y1) ** 2) ** 0.5, i) for i, (x, y) in enumerate(points[1:-1], 1))
    else:
        far, index = max((abs((x2 - x1) * (y1 - y) - (x1 - x) * (y2 - y1)) / length, i) for i, (x, y) in enumerate(points[1:-1], 1))
    if far <= epsilon:
        return [points[0], points[-1]]
    return simplify(points[:index + 1], epsilon)[:-1] + simplify(points[index:], epsilon)


def wordmark():
    paths = []
    for letter in b.LETTERS:
        for line in letter:
            pts = simplify(line, 0.03)
            paths.append("M" + "L".join(f"{f(x)} {f(y)}" for x, y in pts))
    return {"viewBox": f"{f(b.WX0)} {f(b.WY0)} {f(b.WX1 - b.WX0)} {f(b.WY1 - b.WY0)}", "stroke": b.STROKE, "d": "".join(paths), "dot": [143.76, 35.64, 3.8]}


LIGHT = ".m{fill:#0f9d92}.w{stroke:#0a2e3e}.d{fill:#0a2e3e}"          # navy and teal, for a light page
DARK = ".m{fill:#5ce0d4}.w{stroke:#fff}.d{fill:#fff}"                  # white and aqua, for a dark page
ADAPTIVE = LIGHT + "@media (prefers-color-scheme:dark){" + DARK + "}"
FILES = (("nirmala-logo.svg", ADAPTIVE), ("nirmala-logo-light.svg", LIGHT), ("nirmala-logo-dark.svg", DARK))


def lockup(m, w, colours):
    """The mark and the wordmark side by side on one scale, as on the kiosk's header: a standalone SVG for the top bar.
    The colours are chosen inside the file: it is shown with <img>, where the page's CSS cannot reach it."""
    x0, y0, mw, mh = (float(v) for v in m["viewBox"].split())
    wx0, wy0, ww, wh = (float(v) for v in w["viewBox"].split())
    cx, cy, r = w["dot"]
    style = f"<style>{colours}</style>"
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{f(x0)} {f(y0)} {f(wx0 + ww - x0)} {f(mh)}" role="img" aria-label="Nirmala">{style}'
            f'<path class="m" fill-rule="evenodd" d="{m["d"]}"/>'
            f'<g class="w" fill="none" stroke-width="{w["stroke"]}" stroke-linecap="round" stroke-linejoin="round"><path d="{w["d"]}"/></g>'
            f'<circle class="d" cx="{cx}" cy="{cy}" r="{r}"/></svg>\n')


def main():
    m, w = mark(), wordmark()
    folder = os.path.join(b.ROOT, "ota-dashboard", "public", "brand")
    os.makedirs(folder, exist_ok=True)
    for name, colours in FILES:
        with open(os.path.join(folder, name), "w", encoding="utf-8") as out:
            out.write(lockup(m, w, colours))
        print(os.path.join(folder, name))
    text = (
        "// Generated by tools/brand/gen_svg.py from the kiosk's logo geometry (tools/brand/gen_brand.py). Do not edit by hand.\n"
        f'export const MARK = {{ viewBox: "{m["viewBox"]}", d: "{m["d"]}" }};   // fill-rule evenodd: the bloom is a hole in the drop\n'
        f'export const WORDMARK = {{ viewBox: "{w["viewBox"]}", stroke: {w["stroke"]}, d: "{w["d"]}", dot: {w["dot"]} }};\n'
    )
    with open(OUT, "w", encoding="utf-8") as out:
        out.write(text)
    print(f"{OUT}: {len(text)} bytes")


if __name__ == "__main__":
    main()
