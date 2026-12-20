# radial

Slotted plates turning over a light, for Resolume Arena/Avenue, as two FFGL
plugins from one core: `SW Radial` (`RI01`, source: the aperture as light on
transparency) and `SW Radial Over` (`RI02`, effect: the aperture keys the
clip). C++/GLSL, CMake MODULE → two universal `.bundle`s (macOS); the Windows
`.dll`s are built by `release.yml`. MIT. Bundle ids `com.stoatworks.ffgl.radial`
and `com.stoatworks.ffgl.radial.over`.

Read `AGENTS.md` before touching the plate fields, the coverage filter
(`slotCoverage` in `Shaders.cpp`), `PlateClock` or the parameter tables.

## Commands (CMake)
- Configure: `cmake -B build -DCMAKE_BUILD_TYPE=Release`
- Fast dev build: add `-DCMAKE_OSX_ARCHITECTURES=arm64`
- Build: `cmake --build build`
- Install to Resolume: `cmake --install build`
- Render the source: `./build/rdtest --out /tmp/radial.png --frames 120`
- Render the Over on the harness's card: `./build/rdtest --over --out /tmp/o.png`
- A frame of a real clip through it: `ffmpeg -i clip.mov -frames:v 1 -s 1280x720 -f rawvideo -pix_fmt rgba /tmp/c.rgba && ./build/rdtest --over --clip /tmp/c.rgba --out /tmp/o.png`
- List parameters: `./build/rdtest --list` (`--over` for the effect's)
- Set anything by name: `./build/rdtest --set "Plate 3 Shape=4" --set "Combine=2"` (options by element index)
- The source as video: `./build/rdtest --pipe --frames 600 --size 1280x720 --script cues.txt | ffmpeg -f rawvideo -pix_fmt rgba -s 1280x720 -r 60 -i - out.mp4`
- A clip through the effect: `ffmpeg -i in.mov -vf fps=60 -f rawvideo -pix_fmt rgba -s WxH - | ./build/rdtest --over --pipe --size WxH | ffmpeg …`
  A cue line is `frame  Parameter Name  value` (`#` starts a comment), in the
  same units as `--set`. A standard control is linear between keys; an
  option, boolean, event or integer steps. An unknown name exits 2 before any
  frame. A reader that hangs up ends `--pipe`/`--film` with exit 1, never
  SIGPIPE's 141. The source's frames are written as rgb × alpha over black (it
  writes straight alpha).

## Verify
- Everything: `tools/verify.sh` (~2 min: reserved words, no trig built-ins in
  the GLSL, glslc, fresh universal build, both bundles through
  lipo/plist/codesign/oxbow probe+selftest, every check at 1280x720 and
  320x180, the same checks on Apple's software renderer at 320x180, the
  offline set, the `--pipe` contract, the negative controls, the mutants, the
  sweep, the bench). oxbow's shared checkout has no build: point `OXBOW=` at
  one, e.g. `~/dev/fanfold-tools/oxbow-build/oxbow`.
- **The geometry**: `--area` (open area = the integral), `--crossing` (each
  window where the spoke meets the cam, its lean and area), `--rings`,
  `--gear`, `--rim` (Frame fills the raster, Disc inside the rim), `--morph`
  (Step rounds; Grow and Blend keep the duty and are continuous).
- **The machinery**: `--clock` (Resolume's millisecond clock), `--over-check`,
  `--alpha`, `--resize`, `--state`; no GL: `--clock-law`, `--cues`, `--names`.
- One raster only: add `--size WxH`. The software renderer:
  `RDTEST_RENDERER=software ./build/rdtest --area --size 320x180`
- **The checks can fail**: `--negative` (13 wrong models), `tools/mutate.sh`
  (8 one-character mutants of the GLSL and `PlateClock`).
- What CI would run: `--offline` and `tools/glslc.sh`.
- No dead controls: `python3 tools/sweep.py` (82 parameters over both plugins).
- Cost: `--bench` (720p/1080p/4K, both plugins, and 4 plates with Softness).

## Notes
- **A plate is a field, not a texture.** Slot edges are integer crossings of
  `f(r, a)`; coverage is the exact box filter of the pulse train along `∇f`.
- **Each plate keeps its own accumulator** (`PlateClock`, double, wrapped).
  Never wrap one shared phase and multiply by the gear.
- **Host indices are not ParamIds.** Each plugin declares its own dense list
  (`HostOrder()`), About block LAST. Every ranged control is 0..1, the
  count included (`Plate N Count`, 1..48; v0.1.0's integer `Plate N Slots`
  was renamed, not retyped, so a saved 12 cannot clamp to 48), and an option
  is mapped by element index.
- **Rim defaults to Frame** (no rim: the plates fill the raster; radial#2).
  Every pixel check pins Rim to Disc and Slot Morph to Step in `quiet()`.
- **Slot Morph** (Step / Grow / Blend; radial#3): Step rounds the count on
  the CPU (v0.1.0's picture). Grow's angular field is `n fract(g + 1/(2n))`
  with the last part-period's slot scaled to it, filtered by the exact
  integral of that train (`growIntegral`); Blend mixes floor(n) and
  floor(n) + 1. See AGENTS.md.
- No sin/cos/tan/atan in the GLSL (verify.sh greps): the angle is A&S 4.4.49.
- GLSL reserved words must not be identifiers; verify.sh greps for the 4.10
  list. No `M_PI`.
- The source writes STRAIGHT alpha; the Over is premultiplied in and out.
- `radial_core` is an OBJECT library: the registrations are file-scope
  constructors nothing references.
- Public at `github.com/stoatworks-labs/radial`, registered with the fleet, released
  v0.1.0 on 2026-12-19 and v0.2.0 (Rim, Slot Morph, continuous Count) on
  2026-12-20. Its shared checkout is `~/Projects/resolume/radial`.

## Not done yet
- Never loaded into Resolume on macOS (oxbow probe + selftest only). On
  Windows: the fleet's Arena gate on the release's DLLs (see README's Status).
  No OpenFX port, no Arena-native presets. The video is
  https://www.youtube.com/watch?v=rsxs7ehiHPQ (made in the backend's
  `video/projects/radial/`). The browser demo is
  `demo/` (radial-demo.stoatworks-labs.com, a zone route, deployed by
  `deploy.yml`); `demo/shaders.js` is spliced by `demo/tools/check_shaders.py
  --write`, never typed; `demo/vendor/` comes from the backend's
  `resolume-demo/sync.sh`. The demo's control ids must not be `size`, `clip`,
  `bg` or `embed`: the kit reads those from the URL itself.
- `StoatworksAbout.h`, `ATTRIBUTIONS.md`, `.github/FUNDING.yml` and
  `.github/ISSUE_TEMPLATE/` are GENERATED by the backend's sync scripts (or copied
  from a sibling); the user guide is `docs/USER-GUIDE.md` (the PDF and the site
  page are generated from it by the website's `build_guides.py`). The User guide
  button sits inside the About block, which is last: 47 and 45 parameters
  (45 and 43 in v0.1.0). Rim, Slot Morph and the continuous Count came
  in v0.2.0; the browser demo deploys on every push to main.

## Diagnostics

`source/Diag.{h,cpp}` writes a log file only, with no crash handler (this runs
inside Resolume). It records which shader failed to compile and the GL
vendor/renderer.

    ~/Library/Logs/radial/radial.YYYY-MM-DD.log
