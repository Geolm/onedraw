# Failed experiments

## One cache member with a single access qualifier (cached_rendering_optimizations.md)

The plan specified that `draw_cmd_arguments.cache_texture` becomes write-only (`texture_half_rw` ->
`texture2d<half, access::write>`) while `clean_fs` reads the cache through the same struct member.

That combination does not compile :

- `texture2d<half, access::write>` has no `read()` member (verified with a probe shader compiled
  through `xcrun metal` on the installed Metal toolchain).
- There is no base `metal::texture` class in the current `metal_stdlib` to cast through, so a
  write-only member cannot be re-typed as read-only inside `clean_fs`.

Resolution implemented instead : the argument buffer carries two members over the same texture
resource - `cache_texture` (write-only, used by `tile_fs`) and `cache_read` (read-only, used by
`clean_fs`). The plan's "no read_write texture" goal is still met (no shader sees a read_write
access), at the cost of 8 extra bytes in the shared `draw_cmd_arguments` struct.

## Multi-font: no text rendered, everything else looked fine (v3.0.0)

After the multi-font rewrite, `od_draw_text` produced no pixels at all while every other
primitive rendered normally. The symptom was deceptively quiet: the tile lists contained the
character commands, the fragment shader visited their tiles, and the reference comparison
"passed" because the references had been regenerated from the same broken run.

The root cause: the GPU glyph table buffer (`r->font.glyphs`, a shared-storage buffer filled
once at init) was dereferenced from `tile_fs` through the `input.glyphs` pointer but was
**never bound with `useResource`** on the render encoder. Without the binding, Metal's hazard
tracking never made the CPU-side copy visible to the GPU, and every read returned zero — so
`char_size` was zero, the in-rect test divided by zero, and nothing was drawn. The pre-3.0
128-entry table happened to work without the binding (small, freshly allocated buffer, first
fetch), which hid the omission. Fix: `useResource(r->font.glyphs, MTL::ResourceUsageRead)` in
the rasterization encoder. Any buffer dereferenced through a pointer must be bound.

A secondary trap in the same investigation: the pre-build builder runs as a `POST_BUILD`
command of its own executable, so editing a `.metal` file or a font never re-ran it — the
embedded shader headers (`lib/*.h`) silently went stale, and probe code in the shaders never
made it into the test binary. The `add_custom_command` now lists the shaders, fonts and stb
headers as `DEPENDS` and the generated headers as `BYPRODUCTS`, so CMake re-runs the builder
when any input is newer.

## Baker: stbtt oversample fields left at zero (v3.0.0)

The rewritten multi-face baker left `stbtt_pack_range.h_oversample` / `v_oversample` unset
(zero). `stbtt_PackFontRangesRenderIntoRects` copies the range's oversample into the pack
context and uses `recip = 1.0f / oversample` — an infinite scale that renders every glyph to
a zero-size rect with NaN/inf bearings, producing an empty atlas. Fix: set both to `1`
explicitly (no supersampling is used, but the fields must be non-zero).

## New `bin2h_u64` wrote a corrupted atlas header, masquerading as a baker bug (v3.0.1)

After switching the atlas export from `uint8_t` to `uint64_t` (header 7.92 MB → 3.42 MB),
the test scene rendered ghosted, faint text (PSNR 27.5, 100,360 px against the reference).
Because the glyph table, the rasterizer shader and every packed rect were byte-identical
between bakes, the investigation chased a phantom "baker bug" : decoding the atlas in
Python appeared to show the same glyph ink *displaced* per glyph (by roughly one glyph size,
in random-looking directions), and the committed v3.0.0 header appeared 90 % different from
a fresh bake — a "self-inconsistent commit".

None of it was real. The new `bin2h_u64` loop assembled each `uint64_t` from 8 input bytes
but advanced the cursor by **1 byte** instead of 8, so the 160,801 header values were
*overlapping, shifted windows* over the first 160 KB of the buffer (the rest was never
read). The expanded header was a corrupted stream, and decoding *that* produced exactly the
displaced-glyph and 90 %-different measurements. A u8-reconstruction A/B "verified" the
encoding was faithful — but it only compared two renderings of the same corrupted stream.

Fix: advance the cursor by 8 bytes per value. The u64 header now expands byte-identical to
the u8 one, a fresh bake reproduces the committed v3.0.0 atlas byte-identical (v3.0.0 was
self-consistent all along), and the test renders bit-identical to the reference.
Lesson: before believing a "non-deterministic baker", verify the serializer end-to-end
(expand the generated header and diff it against the in-memory buffer).

## GPU-decoded font atlas: a buffer→texture blit of a compressed format scrambles the data (v3.5.0)

When the font atlas upload was switched from a `replaceRegion` of the baked BC4 image to a
buffer→texture blit of the GPU-decoded blocks, the text rendered but the reference diffed
(~2.8 % of pixels, max delta 202) while the decoded buffer was proven byte-identical to the
baked BC4 image (GPU output compared against the committed baseline header).

The root cause: a buffer→texture blit of a **compressed** format with `sourceBytesPerRow = 0`
does not raw-copy the block grid — the zero pitch makes the blit re-interpret the source
layout, which scrambled the row-major block layout (reading the texture back with `getBytes`
showed the re-ordered blocks). Fix at the time: upload the decoded buffer with `replaceRegion`
at a `(width/4)*8`-byte pitch (one 4-px row per block row) — the exact semantics the direct
BC4 upload always used.

A second, independent bug in the same step: `replaceRegion` reads the CPU pointer at call
time, so it must run **after** `waitUntilCompleted` of the decode, not in the same command
buffer before the commit (that uploads the zero-initialized buffer — the texture readback
diffed again, in a different pattern).

Follow-up (v3.7.1): the zero-pitch failure was re-verified (same signature: ~3 % of pixels
differ, max delta 202), but a blit with the explicit `(width/4)*8` pitch uploads the block
grid bit-identical. The upload is now a single gpu→gpu command buffer (decode compute + blit,
ordered by the queue) with no CPU readback of the decoded data; the `waitUntilCompleted` is
kept so the init sees a finished texture and can log a failed decode.

## Mimicking a painted tile map with odscene: PSNR 30 dB is out of reach at the draw-data budget

Goal: reproduce `mockup.png` (1024x1024 flat-color map: brick border, 12x12 sand tiles, trees,
rocks, water, framed arrow/sign tiles) with `odscene` at >= 30 dB PSNR.

A shape-level scene (border + per-tile colors + decoration components as boxes/discs) reached
~24.5 dB, but the scene was 59k commands and the library silently dropped the tail: each frame is
budgeted by `MAX_DRAWDATA` (`MAX_COMMANDS * 4` floats, 6 per solid box, 3 per disc), so the real
ceiling is ~43k boxes / 87k discs, and overflow only logs "out of draw commands ... expect
graphical artefacts". A brute-force raster scene (aligned color cells for border, tiles,
decorations and 1-2 px outlines) fits the budget (43.5k commands, 237k floats, no drops) and
scores 23.7 dB.

Goal not met: the remaining mse concentrates in 1-2 px outlines, tile bevels and anti-aliased
edges, which need more primitives than one frame can hold. The only lever left is raising
`MAX_DRAWDATA`, a library change that was not approved.

Lesson: before trusting a PSNR on a large scene, grep the run log for "out of draw commands" -
dropped commands degrade the score silently. And flat-primitive scenes should stay shape-level
(the smiley example), not raster brute force: the PSNR ceiling of a painted image is set
by line-level detail, not by color accuracy.

## Mimicking the 13 Nintendo wordmarks with odscene text: fonts cap at 12 dB, contour tracing reaches 25 dB

Goal: reproduce `tool/examples/nintendo_logos.png` (13 logos, 2768x3354) as a scene and score it
with PSNR.

The first attempt used `text` commands, the only letter-drawing primitive: 12.21 dB. The baked
fonts (regular/bold/italic/mono) match none of the proprietary wordmarks, so every glyph edge is
a mismatch - the ceiling is set by the typeface shape, not by placement or color.

The second attempt traces the reference instead: quantize the ink into 24-level color cells, keep
the thick ones as solid fills (two 3x3 erosions kill the 1-3 px anti-aliasing rings), assign every
ink pixel to its nearest solid color, trace outer contours and holes per color with
approxPolyDP (epsilon 2.0, 255-vertex cap), emit them as polygons, and approximate the
anti-aliased fringe with two dilated ring layers in the measured blend colors. Holes re-punch the
counters and the interiors of ring-shaped masks.

Result: 25.21 dB overall, 15-30 dB per logo, ink IoU 0.85-1.00 - every logo recognizable with
correct geometry and colors.

Lesson: when the target typeface is not in the font bank, tracing contours beats text commands by
13 dB. Even with exact geometry, flat polygons cap around 25-30 dB against an anti-aliased raster:
the residual is the fringe gradient and 1-2 px edge offsets on thin strokes (the worst logo, GBA
at 15 dB, is the one with the most 5-8 px outlines). And filling traced masks with external
contours only turns every ring (border, outline, letter counter) into a solid slab - the GBA border
rendered as a solid blue rectangle at 7 dB until holes were emitted unconditionally.

## Switch logo S: four stroke/silhouette models, IoU is not the whole story

Goal: match the S of the `switch_logo` SWITCH wordmark (24.8 px stroke on a 124 px cap) with the
fewest legal primitives.

| model | fit | outcome |
|---|---|---|
| two arcs | IoU 0.68 | round terminals, counters not modelled, 10.1 dB |
| five strokes (bar + arc + diagonal + arc + bar) | IoU 0.84 | reads as an S, 10.9-11.1 dB |
| one cubic bezier | IoU 0.52 | too stiff - the path needs two terminal stubs |
| two cubics joined at the waist | IoU 0.86 | **closes the upper opening**: the swept 24.8 px stroke covers the counter the reference keeps white |

The two-cubic fit wins on IoU yet looks worse than the five-stroke model, because the reference S
is an open stroke whose upper/lower openings are part of its silhouette - an overlap metric on a
padded frame does not penalise a stroke body that fills them. The lesson: check negative spaces
(the S openings) explicitly, and look at the render, not only the score.

Also measured: `oriented_rect` ignores its `roundness` argument in hollow mode (the library feeds
`thickness` into the roundness slot), so a rounded-rect bowl comes out nearly square - the D bowl
is built from two lines + two 90 deg arcs instead. And the reference's edge fringe is 7-11 %
coverage outside the edge, while a 50 %-mix AA twin (the usual trick) paints ~50 %; a half-pixel
inset of every primitive lands at ~14 % and scores better than either.
