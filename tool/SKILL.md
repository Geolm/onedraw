---
name: onedraw-replicate
description: Reconstruct logos, icons, symbols, lettering and illustrations as odscene JSON scenes using geometric primitives. Decompose visual elements into simple shapes, negative spaces and spatial relationships. No text commands, no polygons (single sanctioned exception: the N-block), no tessellation.
---

# odscene scene authoring

A scene is a JSON file rendered headless by `tool/odscene` and, when a reference exists, scored with PSNR. The goal is a scene that reads as onedraw: a few primitive commands per visual element, combined with groups - not a raster imitation, and not vector-traced outline soup.

## Hard rules

1. **Don't replicate pixels with boxes.** No grid/raster brute-force scenes: they die on the draw-data budget (~43k boxes per frame) and on PSNR anyway - line-level detail, not color accuracy, sets the ceiling.
2. **No text commands.** Lettering is composed from primitive stroke or silhouette constructions (below).
3. **Do not use polygons as a general-purpose shape representation**. Reconstruct shapes using the simplest available primitives and curves. Prefer a small number of meaningful geometric components over a polygonal approximation of the contour. Use Bézier curves for irregular contours. Polygons are permitted only for explicitly sanctioned cases.
4. **No tessellation.** A shape is one primitive or a few meaningful grouped primitives, never a mosaic of triangles, boxes or other pieces.
5. **Curvy things are arcs, discs, ellipses and beziers.** Never approximate a curve with any other primitive.
6. **Use groups to combine primitives when appropriate.** Components that should visually blend go inside `group_begin`/`group_end` (smoothmin). Do not automatically smooth every union: preserve sharp intersections, corners and intentional boundaries. For hard-edged compositions, use overlapping primitives or clipping instead.
7. **The less primitive the better**.

## Refine with component metrics

PSNR says how far the render is, not what is wrong. When a reference exists, measure both images
with ImageMagick connected-components and refine the scene against the per-shape numbers.

```
magick ref.png -define connected-components:verbose=true -define connected-components:area-threshold=500 -connected-components 8 null:
magick out.png -define connected-components:verbose=true -define connected-components:area-threshold=500 -connected-components 8 null:
```

The trailing `8` is the connectivity (diagonal pixels join); `null:` discards the labeled image.
Stats go to stderr, one line per component, largest first:

| Field | Meaning |
|---|---|
| id | Unique component label |
| bounding-box | width x height + x + y |
| centroid | Center of mass, x, y |
| area | Number of pixels |
| mean-color | Average component color |

- Ignore the component whose bounding-box spans the whole canvas: that is the clear color, not a
  shape.
- ids are arbitrary and differ between the two runs. Match reference and output components by
  centroid proximity and bounding-box overlap, never by id.
- Read the deltas of a matched pair as scene edits: centroid offset moves the primitive,
  bounding-box size and offset scale and reposition it, mean-color corrects the fill (use the
  r,g,b triplet, ignore alpha).
- The fill ratio (area / bounding-box area) identifies the primitive: ~1.0 a box, ~0.79 a disc or
  ellipse (bounding-box aspect tells them apart), ~0.5 a triangle, low values strokes and rings.
- area-threshold drops the anti-aliased fringe. Too low and 1-pixel fragments drown the signal,
  too high and small real features vanish; pick a value that leaves about as many components as
  the scene has shapes, scaled to the canvas.
- Same-color shapes that touch merge into one component - the group/smoothmin decision showing up
  in the metrics, not a defect.
- Metrics steer primitive parameters. Never chase fringe components or add shapes to match noise.

## Silhouette analysis with scikit-image

Connected components measure shapes one color at a time. scikit-image measures the silhouette -
all the ink as one region - and what components cannot see: holes and the boundary itself. It
runs from the agent venv; install once with
`~/.venvs/agent-python/bin/python -m pip install scikit-image` if missing.

```python
import numpy as np
from PIL import Image
from skimage.measure import label, regionprops, find_contours

img = np.asarray(Image.open("ref.png").convert("RGB")).astype(int)
ink = np.abs(img - np.array([16, 16, 28])).sum(axis=2) > 30  # the scene's clear color, L1
sil = label(ink, connectivity=2)    # 8-connectivity; touching shapes merge into one region
holes = label(~ink, connectivity=2)
```

- `regionprops(sil)` adds what the component table lacks: `euler_number` (1 - holes), `extent`,
  `solidity`, `major_axis_length`/`minor_axis_length`, `eccentricity` (0 round, 1 needle-like).
  `orientation` is radians; on skimage 0.26 the major-axis tilt on screen (counter-clockwise from
  horizontal) is `orientation + pi/2` - calibrate on a known shape before driving a rotation.
- `find_contours(ink.astype(float), 0.5)` returns ordered boundary points - the longest ring is
  the outer silhouette, the rest are holes. They seed the Bézier control points for irregular
  contours (hard rule 3).
- Every `holes` region that does not touch the image border is a cutout primitive: centroid ->
  center, `sqrt(area/pi)` -> radius when `extent` is ~0.79 (a disc), a low `extent` marks a
  stroke or curve cutout. On smiley_ref.png this recovers the scene exactly: two extent-0.79
  holes of radius 32.1 at (431.5, 391.5) and (591.5, 391.5) - the eye discs - and one extent-0.37
  slot - the mouth stroke.
- The L1 threshold splits anti-aliased fringe; raise it when a reference has glow or blur tails.
- Lettering works the same way: letter counters (e, a, ...) show up as holes.

