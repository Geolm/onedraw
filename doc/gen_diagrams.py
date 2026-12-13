#!/usr/bin/env python3
"""Regenerates the doc/ SVG diagrams that describe the current renderer.

Run from the project root:  ~/.venvs/agent-python/bin/python doc/gen_diagrams.py
The diagrams are plain SVG, drawn with matplotlib.
"""
import math
import os

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Circle, FancyArrowPatch, PathPatch
from matplotlib.path import Path

INK = "#1E293B"
MUTED = "#64748B"
CARD = "#F8FAFC"
BORDER = "#E2E8F0"
WHITE = "#FFFFFF"

PALETTE = {
    "purple": ("#7B72E3", "#E9E6FB"),
    "blue":   ("#3D6BD1", "#DBEAFE"),
    "green":  ("#2F9E63", "#D7F0E2"),
    "orange": ("#DD8500", "#FDEBD3"),
    "red":    ("#D25B53", "#F9DCD9"),
    "teal":   ("#2A9D8F", "#D6F0ED"),
    "grey":   ("#64748B", "#EEF1F5"),
}

plt.rcParams.update({
    'svg.fonttype': 'none',
    'font.sans-serif': ['Helvetica', 'Arial', 'DejaVu Sans'],
    'font.family': 'sans-serif',
    'axes.facecolor': 'white',
    'figure.facecolor': 'white',
})


class Diag:
    """Canvas of W x H points, top-left origin (y grows down), white rounded card."""

    def __init__(self, w, h, title=None, subtitle=None, footer=None):
        self.w, self.h = w, h
        self.fig = plt.figure(figsize=(w / 72.0, h / 72.0))
        self.ax = self.fig.add_axes([0, 0, 1, 1])
        self.ax.set_xlim(0, w)
        self.ax.set_ylim(h, 0)
        self.ax.axis('off')
        self.ax.add_patch(FancyBboxPatch((1, 1), w - 2, h - 2,
                                         boxstyle="round,pad=0,rounding_size=14",
                                         facecolor=WHITE, edgecolor=BORDER, linewidth=1.5))
        if title:
            self.text(w / 2, 44, title, 20, INK, 'center', 'bold')
        if subtitle:
            self.text(w / 2, 72, subtitle, 13.5, MUTED, 'center')
        if footer:
            self.text(w / 2, h - 22, footer, 13, MUTED, 'center')

    def text(self, x, y, s, size=13, color=INK, anchor='start', weight='normal'):
        ha = {'start': 'left', 'center': 'center', 'middle': 'center', 'end': 'right'}[anchor]
        self.ax.text(x, y, s, fontsize=size, color=color, ha=ha, va='center', weight=weight, zorder=7)

    def rect(self, x, y, w, h, fc, rx=9, sc=None, lw=1.5, dash=None, zorder=2):
        self.ax.add_patch(FancyBboxPatch((x, y), w, h,
                                         boxstyle=f"round,pad=0,rounding_size={rx}",
                                         facecolor=fc,
                                         edgecolor=sc if sc else 'none',
                                         linewidth=lw,
                                         linestyle=(0, (6, 5)) if dash else 'solid',
                                         zorder=zorder))

    def line(self, x1, y1, x2, y2, color=INK, lw=1.5, dash=None):
        self.ax.plot([x1, x2], [y1, y2], color=color, linewidth=lw,
                     linestyle=(0, (6, 5)) if dash else 'solid', zorder=3)

    def arrow(self, x1, y1, x2, y2, color=INK, lw=2, head=2.2, dash=None):
        self.ax.add_patch(FancyArrowPatch((x1, y1), (x2, y2),
                                          arrowstyle='-|>', mutation_scale=head * 9,
                                          color=color, linewidth=lw,
                                          linestyle=(0, (6, 5)) if dash else 'solid',
                                          shrinkA=0, shrinkB=0, zorder=4, capstyle='round'))

    def circle(self, cx, cy, r, fc, sc=None, lw=2, zorder=3):
        self.ax.add_patch(Circle((cx, cy), r, facecolor=fc,
                                 edgecolor=sc if sc else 'none', linewidth=lw, zorder=zorder))

    def card(self, x, y, w, h, rx=12, fc=CARD, sc=BORDER):
        self.rect(x, y, w, h, fc, rx=rx, sc=sc, lw=1.5, zorder=1)

    def chip(self, x, y, w, h, text, color, rx=None):
        dark, light = PALETTE[color]
        self.rect(x, y, w, h, light, rx=rx if rx is not None else h / 2, sc=dark, lw=1.6)
        self.text(x + w / 2, y + h / 2 + 0.5, text, 12.5, dark, 'center', 'bold')

    def numbered_box(self, x, y, w, h, num, title, lines, color, rx=10):
        dark, light = PALETTE[color]
        self.rect(x, y, w, h, light, rx=rx, sc=dark, lw=1.8)
        self.circle(x + 15, y + 16, 9, dark)
        self.text(x + 15, y + 16, str(num), 10.5, 'white', 'center', 'bold')
        self.text(x + 31, y + 17, title, 13.5, INK, 'start', 'bold')
        ty = y + 40
        for ln in lines:
            self.text(x + 31, ty, ln, 11.5, MUTED)
            ty += 15

    def bezier(self, pts, color, width, opacity=1.0):
        # pts: [p0, c1, c2, p3] for cubic, [p0, c, p1] for quadratic
        code = Path.CURVE4 if len(pts) == 4 else Path.CURVE2
        path = Path(pts, [Path.MOVETO] + [code] * (len(pts) - 1))
        self.ax.add_patch(PathPatch(path, fill=False, edgecolor=color, linewidth=width,
                                     alpha=opacity, capstyle='round', zorder=6))

    def save(self, path):
        self.fig.savefig(path, format='svg', bbox_inches=None, pad_inches=0)
        plt.close(self.fig)
        # matplotlib sizes SVGs in absolute points (inches x 72); rewrite them to px so the
        # diagrams keep a predictable intrinsic size, same convention as the old hand-rolled SVGs
        text = open(path).read()
        import re
        text = re.sub(r'(<svg [^>]*?)width="[^"]*" height="[^"]*"',
                      rf'\g<1>width="{self.w:.0f}px" height="{self.h:.0f}px"', text, count=1)
        open(path, 'w').write(text)
        print('wrote', path)


# =============================================================================
# GPU memory chart (doc/memory.svg) — numbers at 1280x720 (1x), cache off, v3.9.1
# =============================================================================
def gen_memory():
    W, H = 1160, 680
    s = Diag(W, H,
             title="GPU memory at 1280x720",
             subtitle="every buffer is fixed-capacity, so this is a stable upper bound (od_get_stats, v3.9.1)",
             footer="screenshot is optional (only if allow_screenshot)  ·  the tile cache adds one full-screen texture (+3.7 MB)")

    # measured by od_get_stats in the offscreen/windowed test run (see doc/perf_log.md)
    total_kb = 24260
    total_mb = 23.7

    # (label, sublabel, MiB, share of the measured total, color)
    cats = [
        ("per-tile node pool", "720,896 x 16-byte chunks (6 command slots each), fixed", 11.5, 0.464, "purple"),
        ("per-frame CPU ring", "commands, colors, draw data, AABBs, clips · 2 frames in flight", 4.2, 0.169, "green"),
        ("screenshot", "framebuffer capture (only if allow_screenshot)", 3.7, 0.148, "red"),
        ("other", "font atlas (1792x1792 BC4), glyph table, texture array, command hashes, tile bookkeeping", 3.1, 0.126, "orange"),
        ("region lists", "indices · 5x3 regions · scales with resolution", 1.9, 0.079, "blue"),
    ]

    s.text(60, 118, f"\u2248 {total_mb} MB total ({total_kb:,} kb)", 16, INK, 'start', 'bold')

    bar_x, bar_y, bar_w, bar_h = 60, 140, 1040, 34
    x = bar_x
    for _, _, _, share, color in cats:
        seg_w = share / sum(c[3] for c in cats) * bar_w
        dark, _ = PALETTE[color]
        s.rect(x, bar_y, seg_w, bar_h, dark, rx=0, zorder=2)
        if seg_w > 60:
            s.text(x + seg_w / 2, bar_y + bar_h / 2, f"{share * 100:.0f}%", 12.5, 'white', 'center', 'bold')
        x += seg_w
    s.rect(bar_x, bar_y, bar_w, bar_h, 'none', rx=8, sc=BORDER, lw=1, zorder=3)

    y = 210
    for label, sub, mb, share, color in cats:
        dark, _ = PALETTE[color]
        s.card(60, y, 1040, 64)
        s.text(84, y + 22, label, 15, INK, 'start', 'bold')
        s.text(84, y + 45, sub, 12, MUTED)
        bar_max = 11.5
        w = mb / bar_max * 350
        s.rect(640, y + 25, w, 15, dark, rx=7.5, zorder=2)
        s.text(640 + w + 14, y + 33, f"{mb:g} MB · {share * 100:.0f}%", 13, INK, 'start', 'bold')
        y += 78

    s.save("doc/memory.svg")


# =============================================================================
# How onedraw works (doc/overview.svg)
# =============================================================================
def gen_overview():
    W, H = 1280, 860
    s = Diag(W, H,
             title="How onedraw works",
             subtitle="a flat command list becomes per-tile lists, then per-tile fragments")

    # -- panel 1 : CPU writes draw commands
    s.card(60, 112, 560, 308)
    s.text(84, 140, "1 · CPU writes draw commands", 15, PALETTE["purple"][0], 'start', 'bold')
    s.rect(104, 164, 472, 216, WHITE, rx=12, sc=INK, lw=1.8)
    s.text(340, 192, "command ring buffer (double-buffered)", 12.5, MUTED, 'center', 'bold')
    chips = [("#0 box", "blue"), ("#1 text", "purple"), ("#2 disc", "green"), ("#3 ellipse", "teal"), ("#4 quad", "grey")]
    cy = 214
    for label, color in chips:
        s.chip(140, cy, 400, 26, label, color)
        cy += 31

    # -- panel 2 : build per-tile lists
    s.card(660, 112, 560, 308)
    s.text(684, 140, "2 · build per-tile lists", 15, PALETTE["blue"][0], 'start', 'bold')
    gx, gy, gs = 800, 170, 27
    dots = {(1, 1), (2, 1), (4, 2), (1, 3), (3, 3), (5, 4), (3, 5)}
    for ty in range(6):
        for tx in range(6):
            x, y = gx + tx * gs, gy + ty * gs
            s.rect(x + 1, y + 1, gs - 2, gs - 2, "#F1F5F9", rx=2.5, sc="#CBD5E1", lw=1)
            if (tx, ty) in dots:
                s.circle(x + gs / 2, y + gs / 2, 4.2, PALETTE["blue"][0])
    s.text(878, 346, "each tile holds only the commands that touch it", 12, MUTED, 'center')
    s.text(878, 376, "then one indirect draw shades the dirty tiles", 11, INK, 'center')
    s.text(878, 393, "(a second one redraws cached tiles when the cache is on)", 10, MUTED, 'center')

    s.arrow(622, 262, 656, 262, head=2.4, lw=2.2)
    s.text(640, 244, "GPU compute", 11.5, MUTED, 'center')

    # -- panel 3 : why per-tile lookup matters
    s.card(60, 460, 560, 320)
    s.text(84, 488, "why per-tile lookup matters", 15, INK, 'start', 'bold')
    s.text(84, 522, "Without it, every fragment would test", 14, INK)
    s.text(84, 544, "every command against its pixel.", 14, INK)
    s.text(84, 592, "With it, a fragment only evaluates the", 14, INK)
    s.text(84, 614, "handful of commands that actually", 14, INK)
    s.text(84, 636, "reach its 16x16 tile — so expensive", 14, INK)
    s.text(84, 658, "SDFs are computed only where needed.", 14, INK)

    # -- panel 4 : rasterize the per-tile list
    s.card(660, 460, 560, 320)
    s.text(684, 488, "3 · rasterize the per-tile list", 15, PALETTE["green"][0], 'start', 'bold')
    # illustration sits next to the node_chunk callout
    s.rect(700, 512, 150, 150, WHITE, rx=4, sc=INK, lw=1.8)
    s.circle(760, 578, 34, PALETTE["green"][1], PALETTE["green"][0], 2.2)
    s.rect(782, 600, 66, 52, PALETTE["blue"][1], rx=2, sc=PALETTE["blue"][0], lw=2)
    s.text(912, 524, "node_chunk", 12, MUTED, 'start', 'bold')
    s.text(912, 540, "(16 B · 6 slots + link)", 11, MUTED)
    for i, (label, color) in enumerate([("#0 disc", "green"), ("#1 ellipse", "teal"), ("#2 box", "blue")]):
        s.chip(908, 550 + i * 31, 244, 26, label, color)
    s.text(908, 700, "SDFs evaluated in order · alpha blended", 11.5, MUTED)
    s.text(908, 717, "· groups fold with min / smoothmin", 11.5, MUTED)

    s.save("doc/overview.svg")


# =============================================================================
# GPU pipeline (doc/pipeline.svg)
# =============================================================================
def gen_pipeline():
    W, H = 1440, 680
    s = Diag(W, H,
             title="GPU-driven pipeline",
             subtitle="a short chain of compute kernels, ending in one indirect draw (two when the tile cache is on)",
             footer="no full-screen pass and no CPU work after od_end_frame() — the GPU decides what to draw")

    def stage(x, num, title, lines, color):
        dark, light = PALETTE[color]
        s.rect(x, 152, 300, 112, light, rx=12, sc=dark, lw=1.8)
        s.circle(x + 22, 176, 10, dark)
        s.text(x + 22, 176, str(num), 11.5, 'white', 'center', 'bold')
        s.text(x + 40, 177, title, 15, INK, 'start', 'bold')
        ty = 204
        for ln in lines:
            s.text(x + 40, ty, ln, 12, MUTED)
            ty += 16

    stage(70,  0, "draw commands", ["CPU writes a flat list", "into a double-buffered ring"], "purple")
    stage(400, 1, "hash commands", ["one content hash per command,", "feeds the tile cache"], "teal")
    stage(730, 2, "region bin", ["fused predicate + scan + scatter,", "one threadgroup per region"], "green")
    stage(1060, 3, "tile bin", ["walk the region list", "per tile, build the chunk", "list, head kept in a register"], "orange")

    for x in (372, 702, 1032):
        s.arrow(x, 210, x + 28, 210, lw=2.2, head=2.4)

    # write ICB under the tile bin
    dark, light = PALETTE["red"]
    s.rect(1060, 386, 300, 112, light, rx=12, sc=dark, lw=1.8)
    s.circle(1082, 410, 10, dark)
    s.text(1082, 410, "4", 11.5, 'white', 'center', 'bold')
    s.text(1100, 411, "write ICB", 15, INK, 'start', 'bold')
    s.text(1100, 436, "count the dirty and the clean tiles,", 12, MUTED)
    s.text(1100, 454, "write the two indirect buffers", 12, MUTED)

    s.arrow(1210, 264, 1210, 384, lw=2.2, head=2.4)

    # the two indirect draws, forked below the write ICB
    s.rect(790, 542, 230, 92, PALETTE["red"][1], rx=12, sc=PALETTE["red"][0], lw=1.8)
    s.text(905, 566, "indirect draw", 14, INK, 'center', 'bold')
    s.text(905, 586, "dirty tiles", 13, PALETTE["red"][0], 'center', 'bold')
    s.text(905, 608, "re-shade every tile", 11, MUTED, 'center')
    s.text(905, 624, "that changed this frame", 11, MUTED, 'center')

    s.rect(1080, 542, 230, 92, PALETTE["green"][1], rx=12, sc=PALETTE["green"][0], lw=1.8, dash=True)
    s.text(1195, 566, "indirect draw", 14, INK, 'center', 'bold')
    s.text(1195, 586, "clean tiles (optional)", 12, PALETTE["green"][0], 'center', 'bold')
    s.text(1195, 608, "redraw the unchanged tiles", 11, MUTED, 'center')
    s.text(1195, 624, "from the cache", 11, MUTED, 'center')

    s.arrow(1130, 500, 905, 540, lw=2.2, head=2.4)
    s.arrow(1290, 500, 1195, 540, lw=2.2, head=2.4)

    s.save("doc/pipeline.svg")


# =============================================================================
# Empty groups (doc/group-empty.svg)
# =============================================================================
def gen_group_empty():
    W, H = 1120, 600
    s = Diag(W, H,
             title="Empty groups are cleaned per tile",
             subtitle="if no group shape reaches a tile, the begin/end pair is removed")

    # tile A : group reaches it
    s.card(60, 120, 560, 172)
    s.text(84, 152, "tile A · group reaches it", 14, INK, 'start', 'bold')
    chips = [("begin", "purple"), ("disc", "green"), ("box", "blue"), ("end", "purple")]
    x = 84
    for label, color in chips:
        s.chip(x, 178, 112, 34, label, color)
        x += 126
    s.text(540, 248, "kept (group has geometry)", 12.5, PALETTE["green"][0], 'end', 'bold')

    # tile B : group does not reach it
    s.card(60, 322, 560, 172)
    s.text(84, 354, "tile B · group does not reach it", 14, INK, 'start', 'bold')
    for i, label in enumerate(["begin", "end"]):
        x = 84 + i * 126
        s.chip(x, 380, 112, 34, label, "grey")
        s.line(x + 10, 408, x + 102, 384, PALETTE["red"][0], lw=2.2)
    s.text(540, 452, "begin/end dropped — nothing left to draw", 12.5, PALETTE["red"][0], 'end', 'bold')

    # right panel : what tile_bin does
    s.card(660, 120, 400, 376)
    s.text(690, 158, "tile_bin walks the region list", 14, INK, 'start', 'bold')
    lines = [
        "in reverse order, tracking the",
        "group's extra margin; the begin/end",
        "pair is only emitted once a primitive",
        "of the group actually reaches the tile —",
        "a group that wraps zero primitives",
        "produces no nodes, no separate",
        "clean-up pass.",
    ]
    ty = 198
    for ln in lines:
        s.text(690, ty, ln, 13.5, INK)
        ty += 23

    s.save("doc/group-empty.svg")


# =============================================================================
# Font pipeline (doc/font-pipeline.svg)
# =============================================================================
def gen_font_pipeline():
    W, H = 1200, 620
    s = Diag(W, H,
             title="Font pipeline",
             subtitle="baked at build time, decoded on the GPU at init, sampled at draw time")

    def row_flow(y, steps, first_grey=True):
        x = 70
        for i, (label, color) in enumerate(steps):
            c = "grey" if (first_grey and i == 0) else color
            dark, light = PALETTE[c]
            s.rect(x, y, 190, 52, light, rx=10, sc=dark, lw=1.8)
            s.text(x + 95, y + 27, label, 13, INK, 'center', 'bold')
            if i < len(steps) - 1:
                s.arrow(x + 192, y + 26, x + 226, y + 26, lw=2, head=2.0)
            x += 228

    s.text(70, 122, "pre-build (build time)", 13.5, PALETTE["purple"][0], 'start', 'bold')
    row_flow(140, [("4 fonts x 9 sizes", "grey"), ("stb_truetype", "blue"), ("one atlas (BC4)", "green"), ("bc_packed", "purple"), ("headers", "orange")])
    s.text(70, 216, "leaves the headers:", 12, MUTED, 'start', 'bold')
    s.text(70, 238, "default_font_atlas.h (bc_packed stream)  +  default_font.h (36 faces, 234 glyphs, plain C)", 11.5, MUTED)

    s.text(70, 286, "runtime", 13.5, PALETTE["green"][0], 'start', 'bold')
    row_flow(308, [("od_draw_text", "grey"), ("pick face + scale", "blue"), ("char per code point", "green"), ("sample + invert = SDF", "orange")])

    s.card(60, 428, 1080, 160)
    s.text(90, 458, "a face is a (font, pixel size) pair: 4 fonts x 9 sizes = 36 faces share one 1792x1792 BC4 atlas (1.61 MB raw,", 13, INK)
    s.text(90, 481, "666 KB packed) plus a 36 x 256-entry glyph table (180 KiB). the atlas ships as a bc_packed stream: at init a", 13, INK)
    s.text(90, 504, "64-thread compute pass decodes it into standard BC4 blocks, uploaded into the atlas texture in the same command", 13, INK)
    s.text(90, 527, "buffer - the decode is lossless, so the sampled coverage is bit-identical to a direct upload. a requested size", 13, INK)
    s.text(90, 550, "picks the smallest baked size at or above the physical size and scales the glyph by the ratio, so text is only", 13, INK)
    s.text(90, 573, "ever minified. at draw time the UV is computed from the pixel, the atlas sampled, and the coverage inverted.", 13, INK)

    s.save("doc/font-pipeline.svg")


# =============================================================================
# Bezier binning (doc/bezier-tiles.svg)
# =============================================================================
def gen_bezier_tiles():
    W, H = 1120, 560
    s = Diag(W, H,
             title="Bézier binning: one curve, scattered across tiles",
             subtitle="each tile stores only the capsules it touches")

    gx, gy, gs = 110, 100, 58

    # one smooth cubic bezier, tessellated the same way the renderer does (De Casteljau)
    p0 = (gx + 1.05 * gs, gy + 4.9 * gs)
    c1 = (gx + 4.55 * gs, gy + 4.9 * gs)
    c2 = (gx + 3.45 * gs, gy + 1.1 * gs)
    p3 = (gx + 6.95 * gs, gy + 1.1 * gs)

    def mid(a, b):
        return ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)

    def dist_point_line(p, a, b):
        dx, dy = b[0] - a[0], b[1] - a[1]
        length = (dx * dx + dy * dy) ** 0.5
        if length == 0:
            return ((p[0] - a[0]) ** 2 + (p[1] - a[1]) ** 2) ** 0.5
        return abs(dy * p[0] - dx * p[1] + b[0] * a[1] - b[1] * a[0]) / length

    def tessellate(a, ca, cb, b, tol, segs, depth=0):
        if depth > 24 or max(dist_point_line(ca, a, b), dist_point_line(cb, a, b)) < tol:
            segs.append((a, b))
            return
        m1, m2, m3 = mid(a, ca), mid(ca, cb), mid(cb, b)
        n1, n2 = mid(m1, m2), mid(m2, m3)
        m = mid(n1, n2)
        tessellate(a, m1, n1, m, tol, segs, depth + 1)
        tessellate(m, n2, m3, b, tol, segs, depth + 1)

    def seg_hits(a, b, x0, y0, x1, y1):
        t0, t1 = 0.0, 1.0
        dx, dy = b[0] - a[0], b[1] - a[1]
        for p, q in ((-dx, a[0] - x0), (dx, x1 - a[0]), (-dy, a[1] - y0), (dy, y1 - a[1])):
            if p == 0:
                if q < 0:
                    return False
            else:
                t = q / p
                if p < 0:
                    if t > t1:
                        return False
                    if t > t0:
                        t0 = t
                else:
                    if t < t0:
                        return False
                    if t < t1:
                        t1 = t
        return True

    segs = []
    tessellate(p0, c1, c2, p3, 8.0, segs)
    radius = 0.15 * gs
    counts = {}
    for ty in range(6):
        for tx in range(8):
            n = sum(1 for (a, b) in segs
                    if seg_hits(a, b, gx + tx * gs - radius, gy + ty * gs - radius,
                                gx + (tx + 1) * gs + radius, gy + (ty + 1) * gs + radius))
            if n:
                counts[(tx, ty)] = n

    # tile grid
    for ty in range(6):
        for tx in range(8):
            x, y = gx + tx * gs, gy + ty * gs
            if (tx, ty) in counts:
                s.rect(x + 1.5, y + 1.5, gs - 3, gs - 3, "#EFF9F2", rx=3, sc=PALETTE["green"][0], lw=1.8)
            else:
                s.rect(x + 1.5, y + 1.5, gs - 3, gs - 3, "#F8FAFC", rx=3, sc="#E2E8F0", lw=1)

    # the curve on top, then the counts and endpoints above it
    s.bezier((p0, c1, c2, p3), PALETTE["green"][0], 13, opacity=0.5)
    s.bezier((p0, c1, c2, p3), PALETTE["green"][0], 4)
    for (tx, ty), n in counts.items():
        x = gx + tx * gs
        y = gy + ty * gs
        s.text(x + gs / 2, y + gs / 2 + 0.5, str(n), 13, INK, 'center', 'bold')
    for (x, y) in (p0, p3):
        s.circle(x, y, 6, INK)

    s.text(375, 468, "number = capsules kept by that tile", 13, MUTED, 'center')

    # right panel
    s.card(700, 95, 360, 340)
    s.text(730, 131, "the curve is tessellated on the CPU", 13.5, INK)
    s.text(730, 156, "into many capsule draw commands", 13.5, INK)
    s.text(730, 178, "(one per segment). binning scatters", 13.5, INK)
    s.text(730, 200, "them so each tile keeps only the", 13.5, INK)
    s.text(730, 222, "capsules that reach it (1-3 here).", 13.5, INK)
    s.text(730, 258, "a fragment then evaluates just", 13.5, INK)
    s.text(730, 280, "a few SDFs per tile instead of", 13.5, INK)
    s.text(730, 302, "every capsule of the curve —", 13.5, INK)
    s.text(730, 324, "that is the payoff that makes", 13.5, INK)
    s.text(730, 346, "tessellation affordable.", 13.5, INK)

    s.save("doc/bezier-tiles.svg")


# =============================================================================
# Rasterizer (doc/rasterize.svg)
# =============================================================================
def gen_rasterize():
    W, H = 1200, 660
    s = Diag(W, H,
             title="The rasterizer, per tile",
             subtitle="one triangle strip per tile, one indirect draw per pass")

    # left: the instance list
    s.text(160, 140, "instances of tile (1, 1)", 14, MUTED, 'center', 'bold')
    for r in range(6):
        for c in range(6):
            fill = "#EEF2F7" if (r + c) % 2 else "#E0E7EF"
            s.rect(70 + c * 30, 154 + r * 30, 30, 30, fill, rx=0, sc=PALETTE["grey"][0], lw=1)
    s.text(160, 352, "129 quads", 13, MUTED, 'center')
    s.text(160, 372, "one per command", 13, MUTED, 'center')
    s.text(160, 392, "that touches the tile", 13, MUTED, 'center')
    s.arrow(310, 224, 366, 224, lw=2.2, head=2.2)

    # middle: one quad
    s.text(408, 140, "one quad (16 x 16 px)", 14, MUTED, 'center', 'bold')
    for r in range(8):
        for c in range(8):
            fill = "#EEF2F7" if (r + c) % 2 else "#E0E7EF"
            s.rect(372 + c * 9, 154 + r * 9, 9, 9, fill, rx=0, sc=PALETTE["grey"][0], lw=0.7)
    s.text(408, 248, "v0  v1  v2  v3", 12, PALETTE["orange"][0], 'center', 'bold')
    s.text(408, 268, "u: 0..1, v: 0..1", 11.5, MUTED, 'center')
    s.text(408, 286, "(strip topology, 4 vertices)", 11.5, MUTED, 'center')
    s.text(408, 322, "the fragment program does", 13, MUTED, 'center', 'bold')
    steps = [
        "1.  read the tile's chunk list",
        "       (6 commands per 16-byte chunk)",
        "2.  for each command: evaluate its",
        "       SDF at the fragment position",
        "3.  anti-alias at 1-px steps along",
        "       the normal direction",
        "4.  combine: min / smoothmin",
        "5.  alpha-blend into the screenshot",
        "6.  write the tile cache",
    ]
    for i, line in enumerate(steps):
        s.text(344, 352 + i * 18, line, 11.5, MUTED if i % 2 else INK)
    s.arrow(408, 532, 408, 566, lw=2.2, head=2.2)
    s.card(330, 568, 200, 78)
    s.text(430, 592, "screenshot", 14, INK, 'center', 'bold')
    s.text(430, 614, "1280 x 720", 12, MUTED, 'center')

    # right column: notes
    s.card(810, 152, 350, 216)
    s.text(835, 184, "why no derivatives", 14, PALETTE["blue"][0], 'start', 'bold')
    notes1 = [
        "rendering happens at pixel level:",
        "one fragment per pixel, so edge",
        "quality is controlled directly",
        "and ddx/ddy are never needed",
        "",
        "one tile is covered by at most a few",
        "hundred quads — a fragment shader",
        "can loop over them comfortably",
    ]
    for i, line in enumerate(notes1):
        s.text(835, 214 + i * 21, line, 11.5, MUTED)

    s.card(810, 396, 350, 130)
    s.text(835, 424, "the same pass runs on a cached", 11.5, MUTED)
    s.text(835, 444, "tile to verify it is still valid;", 11.5, MUTED)
    s.text(835, 464, "only the dirty pass writes the", 11.5, MUTED)
    s.text(835, 484, "screenshot, only the clean pass", 11.5, MUTED)
    s.text(835, 504, "writes the cache", 11.5, MUTED)

    s.save("doc/rasterize.svg")


if __name__ == "__main__":
    os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))
    for fn in (gen_memory, gen_overview, gen_pipeline, gen_group_empty,
               gen_font_pipeline, gen_bezier_tiles, gen_rasterize):
        fn()
