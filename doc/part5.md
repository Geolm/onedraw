# onedraw — a GPU-driven 2D renderer

## Memory

![GPU memory at 1280x720](memory.svg)

_(chart from the v3.9.1 profiling run — see [perf_log](perf_log.md))_

The chart above breaks down the renderer's **GPU memory at 1280×720** into its pieces — **≈ 23.7 MB (24,260 kb)** with the cache off. Because every buffer is fixed-capacity, the figure reported by `od_get_stats()` is a stable upper bound rather than a per-frame measurement — it stays the same no matter how many commands you actually draw in a frame.

The biggest consumer is the **per-tile node pool**, which is the only piece that does not grow with the viewport:

* **Per-tile node pool (11.5 MB, ~46 %)** — 720,896 fixed 16-byte `node_chunk`s, each holding 6 command slots plus the link to the next chunk.
* **Per-frame CPU ring (4.2 MB, ~17 %)** — commands, colors, draw data, quantized AABBs and clips, **double-buffered** so two frames can be in flight (the CPU encodes a frame while the GPU runs the one before).
* **Screenshot (3.7 MB, ~15 %)** — the framebuffer-sized capture texture, present only when `allow_screenshot` is set, so it is the first thing to drop.
* **Other (3.1 MB, ~13 %)** — the font atlas (1792×1792 BC4, 1.61 MB raw — shipped as a 666 KB `bc_packed` stream and decoded on the GPU at init), the glyph table (36 faces × 256 entries, 180 KiB), the user texture array (4 × 256×256 slices, 1 MB), the per-command hashes and the small per-tile head/index buffers.
* **Region lists (1.9 MB, ~8 %)** — the per-region `indices` lists, sized to the region count (5×3 = 15 regions at 1280×720), because a command can reach several regions. (The `predicate` and `scan` buffers of the older three-kernel design are gone — region binning is fused into a single kernel now.)

One piece is missing from the chart on purpose: the [tile cache](part1.md) is **opt-in**, and the chart is the `cache`-off configuration, where only a 1×1 placeholder texture is kept. With the flag on, a full-screen texture in the backbuffer format (4 bytes per pixel — ~3.7 MB at 1280×720, up to 64 MiB at the 4096×4096 maximum) is added on top, bringing the 1280×720 total from ~24 MB to ~28 MB.

So the resolution-scaled screenshot, region and cache buffers are what grow with the viewport, and the fixed node pool sets the floor.

## Performance

Measured with `od_get_stats()` on an M2 Max (30-core GPU) at 1280×720, running the full-feature test scene (2,192 peak commands per frame) — the raw log is in [perf_log](perf_log.md):

| | no cache | cache on |
|---|---|---|
| **GPU time** | 0.54 ms (binning 0.24 ms, rasterization 0.30 ms) | 0.27 ms (binning 0.21 ms, rasterization 0.06 ms) |
| **GPU memory** | 24,260 kb (~24 MB) | 28,100 kb (~28 MB) |

The chunked per-tile lists cut ~21 MB out of the GPU memory of the previous node layout (60,783 → 38,943 kb in v2.2.4), and the fused region bin and the GPU-decoded `bc_packed` font stream cut it down further (24,260 kb at v3.9.1) — with no measurable change in frame time. With the tile cache on, the rasterization pass drops to about a fifth of its cost, since unchanged tiles are redrawn from the cache instead of being re-shaded.

## Next steps

Some topics we might explore:

* filtering support for textured quads
* texture format support for the texture array
* gradient fills for the remaining shapes (a radial disc, a radial ellipse and a two-color capsule are supported today)
* making the buffer capacities configurable to bring the fixed overhead down
