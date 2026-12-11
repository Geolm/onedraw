# odscene

A CLI that renders a JSON-described scene with onedraw in headless mode, writes a PNG, and
optionally emits a reusable C header with the drawing rewritten against its ink bounding box.

The point: let an LLM produce onedraw drawings, with or without a reference. Two workflows, both
first-class :

- **copy a PNG** : the LLM writes the scene JSON, the tool renders it, the LLM scores the render
  against the target with PSNR and iterates — the reference is optional, the score is just feedback
- **create from scratch** : no reference at all, the tool simply renders the LLM's scene

The generated header makes any result reusable anywhere on any canvas.

`PLAN.md` in this folder holds the design. No onedraw library code is involved.

## Build

```
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Requires a M1/A14-or-later GPU (the tool checks with `od_is_supported`).

## Usage

```
odscene [flags] scene.json
```

Flags may appear before or after the scene path.

| Flag | Effect |
|---|---|
| `-o <path>` | output PNG (default : the scene path with a `.png` extension) |
| `-header <path.h>` | emit a reusable header (see below) |
| `-name <fn>` | generated function name (default : `draw_` + the header file stem) |
| `-compare <ref.png>` | print the PSNR against a reference; a low score is never an error |
| `-fail-below <db>` | exit non-zero below this PSNR (0 = off, used by the regression gate) |
| `-schema` | print the scene JSON reference and exit |
| `-validate` | enable the Metal API validation layer |

Exit codes: 0 on success, non-zero only for real errors (unreadable/invalid JSON, schema
validation, missing file, no supported GPU, image IO, `-fail-below` miss). Parse errors print
`line:col` plus a message so an LLM can self-correct.

## The LLM loop

```
./build/tool/odscene -schema                                  # 1. paste this into the LLM prompt
# 2. the LLM writes scene.json : describing a target PNG, or a drawing of its own
./build/tool/odscene scene.json -o out.png                    # 3. render (no reference needed)
./build/tool/odscene scene.json -o out.png --compare target.png
#    optional : prints the psnr, the LLM reads it, fixes the JSON and repeats until the
#    copy is good enough (a low score is never an error)
./build/tool/odscene scene.json -o icon.png --header icon.h   # 4. reuse the drawing
```

## Scene JSON

`odscene -schema` is the canonical reference (print it, don't duplicate it here). The shape:

```json
{
  "canvas":   { "width": 512, "height": 512 },
  "output":   { "width": 1024, "height": 1024 },
  "clear":    "#1a1a2e",
  "commands": [
    ["group_begin", true, 12.0, 6.0],
    ["disc", 256, 230, 110, "#e94560"],
    ["group_end", "#f5f5f5"],
    ["text", 200, 380, "hello", "bold", 44, "#1a1a2e"],
    ["clip_rect", 0, 0, 512, 512],
    ["clip_pop"]
  ]
}
```

- commands are arrays mirroring the onedraw C API argument order, colors are `#rrggbb` or
  `#rrggbbaa`, angles are radians, coordinates are canvas units
- `canvas` and `output` must share the same aspect ratio, sizes are capped at 4096
- clips are canvas-space, balanced by the end of the scene and limited to 15 deep; groups must be
  closed and cannot nest; `group_begin` smooth_value must be >= 0 (all three abort the library)
- v1 has no dashed shapes, no atlas quads, no `\uXXXX` escapes in text

## Generated header

`-header icon.h` scans the render for ink (pixels differing from the clear color), converts the
bounding box to canvas units and emits one function:

```c
void draw_icon(struct onedraw* r, float x, float y, float scale);
```

Positions become `((v-min)*scale+x)`, distances become `(v*scale)`, angles and directions are
unchanged (a uniform scale preserves them), text sizes scale, colors are `0xAABBGGRR` literals.
Calling `draw_icon(r, 200, 50, 0.5f)` puts the ink top-left at (200, 50) at half size. Faint blur
or glow tails extend the bbox on purpose : the function reproduces everything visible. A scene
with no ink is an error (the bbox would be undefined).

Smoke-compile a generated header with :

```
xcrun clang -fsyntax-only -I lib path/to/icon.h
```

## Regression

`tool/gate.sh` is the gate : for every `tool/examples/*.json` it renders the scene with `-header`,
PSNR-checks it against the committed `tool/examples/<stem>_ref.png` when there is one
(`-fail-below 50`), and smoke-compiles the generated header with
`xcrun clang -fsyntax-only -I lib` — the header emit is part of the feature, so a generated header
that does not compile fails the gate.

```
./tool/gate.sh
```

Same-machine renders are deterministic, so the reference reports `psnr : identical`; the threshold
catches render regressions. After an intentional scene change, regenerate the reference :

```
./build/tool/odscene tool/examples/smiley.json -o tool/examples/smiley_ref.png
```

and commit it with the change (same rule as the library references). `shapes.json` covers the
command families smiley does not (polygon, arc, sectors, gradients, oriented shapes, ...) and has
no reference yet : it gates the render and the header emit.

## Notes

- All tool allocations go through `third_party/vmem.h` : one linear arena for the whole run,
  sized for the worst case and freed once at the end (nothing is freed individually). Exception :
  `stb_image`'s internal allocations keep its default malloc, its `STBI_FREE(ptr)` has no size
  argument and cannot map to any vmem call.
- JSON parsing uses the vendored `third_party/sj.h` (public domain, unmodified); the tool adds number
  parsing (`strtod` on the views) and minimal string unescaping, which sj.h deliberately leaves out.
- CLI parsing uses `third_party/flag.h`; the scene path may appear anywhere on the command line
  (the tool moves it after the flags, which flag.h requires).
