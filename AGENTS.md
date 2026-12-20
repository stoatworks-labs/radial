# radial — for agents

The why behind the code. `CLAUDE.md` has the commands; this file has the
reasoning, the traps that were actually hit, and what is and is not known.
Built 2026-12-19 in one session from Allan's one-line request: "a new resolume
plugin/generator, which stacks multiple masks/keys on top of each other with
motion, similar to the way the slots in the aperture ring in
https://youtu.be/C0heNYbhG3s move relative to each other to create different
patterns". The spec is `docs/SPEC.md` (copied to
`~/Projects/resolume/specs/SPEC-radial.md`). The briefs are
`~/Projects/resolume/specs/BRIEF.md` and `BRIEF-ADDENDUM.md`.

## The one idea

**Light passes only where every plate is open.** The video's lens (snappiness,
"I Built a Camera Lens That Works Like the Human Eye", around 10:20) has a
fixed plate of straight radial slots under a ring of curved cam slots. Where
a spoke crosses a cam slot there is a window. Turning the ring slides every
window along its spoke at once, so the aperture opens and closes without
any part moving radially.

Radial generalises that to four plates, each one a periodic slot pattern on
the disc. A plate is defined by one field `f(r, a)` whose integer crossings
are slot edges:

| Shape | field f (a in turns, ρ = r/R) | \|∇f\| (per pixel) |
| --- | --- | --- |
| Spokes | n(a − A) | n / 2πr |
| Spiral (the cam) | n(a − A − Tρ) | n·√((1/2πr)² + (T/R)²) |
| Log Spiral | n(a − A − T·log₂ρ) | n·√((1/2πr)² + (T/(r·ln 2))²) |
| Rings | nρ − A | n / R |

A pixel is open where `fract(f) < Width`. Each plate turns at its own
`Gear × Drive`, so the plates slide past each other and the crossings move.
Combine stacks the plates: Intersect (the lens), Union, or Exclusive.

## How a frame goes

1. **Time** (`Radial.cpp`): the host's elapsed time, frame to frame, in
   double. The unit (s or ms) is voted against the wall clock, conway's code
   via radar. A jump (backwards, or over 1 s) passes no time.
2. **The plates' angles** (`Controls.h`, `PlateClock`): each plate has its
   own double accumulator, advanced by `gear[i] × Drive × dt` and wrapped
   to [0, 1) turns. The angle drawn is
   `WrapTurns(accumulated + gear × Drive Position + Phase)`.
3. **One pass** (`Shaders.cpp`, `kApertureFragment`): for each pixel, the
   angle by A&S 4.4.49 (not `atan`), each plate's field and gradient, the
   slot's box-filtered coverage, the plates combined, the bore unioned in,
   the rim's disc applied (Rim at Disc; at Frame there is no disc and the
   plates fill the raster). Then the source writes the light (and Plate Shade's
   metal) with straight alpha, and the Over scales the clip.

### The coverage

A slot train along the field is a pulse train of period 1 and duty w. Its
integral is `I(g) = floor(g)·w + min(fract(g), w)`, so the exact box filter
over `f ± h` is `(I(f+h) − I(f−h)) / 2h`, with `h = |∇f| × HalfPx`. That is a
pixel's open area to first order in the field, at any slot count and any
twist, with no supersampling. When `h > 64` (the hub, where every slot
converges) it returns w, the mean. When `h` is below 1e-6 it falls back to a
hard step. `--area` holds the whole frame's open area to the analytic
integral. The Koksma–Hlawka bound, from the slot edges' total length, sets
the tolerance.

### The Over

`clip × mix(1, light + (1 − light) × Backdrop, Mix)`, premultiplied in and
out. The clip is read with `texelFetch`, so Mix 0 returns the clip bit for
bit (`--over-check` finds a difference of exactly 0).

## Decisions taken without asking

- **Four plates, not two.** The video's lens has two (a fixed plate and the
  cam ring). The request says "multiple". Four, each fully configurable,
  with plates 3 and 4 off by default: the defaults are the video's lens.
- **Plates are fields, not textures.** Every edge is analytic, so the
  coverage is exact at any raster and the checks can be derived rather than
  fitted. A user-supplied mask image per plate would be a different plugin.
- **Gear is a ratio to one drive ring**, not a speed per plate. Turning
  Drive to 0 stops everything, and Drive Position scrubs the whole mechanism
  as one part, as the video's ring does.
- **The source writes STRAIGHT alpha.** Arena reads an FFGL source as
  straight; the Over is premultiplied in and out, as conway's is.
- **Plate Shade** draws the metal (a dim grey) where a plate blocks light
  inside the rim. At 0 (the default) the aperture is light on transparency,
  which is what a key or mask wants.
- **Intersect multiplies coverages.** At a pixel straddling two edges the
  product is not the exact area of the intersection. It is exact away from
  edge crossings, and `--crossing` measures the windows' centroids and areas
  to within 0.2 px of the model anyway. A per-pixel polygon clip was not
  worth it.
- **A plate's count is continuous, 1..48 (`Plate N Count`).** v0.1.0 had an
  `FF_TYPE_INTEGER` `Plate N Slots`, and a host steps an integer on its
  timeline, so ramping it jump-cut from n to n+1 (radial#3). Nobody has
  measured whether Arena would hand an integer parameter fractional values,
  so the count became a STANDARD 0..1 like every other control. It was
  RENAMED, not retyped in place: Arena keys saved values by name, and a
  saved 12 loaded into a 0..1 control would clamp to 1, which is 48 slots.
  So a v0.1.0 composition opens at the default counts. Step (the default)
  rounds on the CPU and draws v0.1.0's picture exactly.
- **Slot Morph: a non-integer count leaves a seam at a = 0**, which is why
  v0.1.0 kept the count whole. Grow puts the seam to work. An angular plate
  takes its turn g to `y = n fract(g + 1/(2n))`, in [0, n): slot centres where
  n g is whole (Step's), and the wrap half a period on, in a bar, turning with
  the plate. floor(n) whole periods of duty w, then the last period, p =
  n − floor(n) of one, holding a slot of duty w scaled to it: born at zero
  width, whole when n arrives at the next count, and every period open on w
  of itself, so the plate's duty never changes. The box filter is the exact
  integral of that train (`growIntegral`), periodic in n, so the seam is
  filtered like any other edge. Rings have no seam and take n as it is.
  Blend mixes floor(n) and floor(n) + 1 by p. `--morph`.
- **`growIntegral` counts whole periods as an integer first.** Differencing
  two totals of n·w across a box a thousandth of a period wide (the rim at
  12 slots) lost 2e-4 in float. What is left, Grow against Step at a whole
  count (3e-4 at 1280x720), is the angle's own float precision: both paths
  carry it, v0.1.0 included, and `--morph` bounds it by eight ulps of a turn
  through the box.
- **Rim, Frame by default (radial#2).** v0.1.0's aperture was a disc of
  radius Size × half the short side, Size at most 1.5, and a 16:9 frame's
  corners are 2.04 half-short-sides out: no setting reached them. Every
  field is defined past the rim (spokes and spirals carry on, rings keep
  counting), so Frame just drops the disc term. Size is then the plates'
  scale. `--rim`; every other pixel check pins Rim to Disc in `quiet()`.
- **Ids RI01 / RI02.** Checked free in the fleet: RA is radar, RD resodoom,
  RL relay.

## The traps

**The crossing's centroid is not on the spoke.** The first model said a
window's centroid sits at the crossing's angle. It does not: the window is a
parallelogram sheared by the cam's twist, and the Cartesian centroid of a
thin wedge leans by `2·Cov/ρ*`, which comes to `π·w²/(3·T·ρ*)` radians. The
check failed at 1280x720 until the model was derived. Measured 0.00240 rad,
expected 0.00239.

**The crossing check first sat in one octant.** All the windows were placed
on a spoke at Phase 0, so the angle's octant reflection (`t = 0.25 − t`) could
be broken without moving any window. `tools/mutate.sh` found it: the mutant
survived. The spoke's Phase now puts a window in every octant (15 cases),
and the mutant is caught.

**A float clock's angle telescopes.** In the float-clock negative control,
only the per-frame dt bound fails. The accumulated angle is the sum of the
dts, which comes out right however the individual dts are rounded. Conway hit
the same thing. `--clock` bounds every frame's dt.

**Drive Position at 0.5 is the default picture.** With 12 cam slots, half a
turn is six whole slot periods, so the sweep's first try read Drive Position
as dead (mean delta 0). The sweep now moves it to 0.04. The control was fine;
the test was symmetric.

**A shared wrapped phase breaks non-integer gears.** An early design wrapped
one drive phase and multiplied it by each gear. Wrapping the product of a
wrapped number is not the product of the unwrapped one, so plates with
fractional gears jumped once per turn of the drive. Now each plate has its
own accumulator (`PlateClock`). `--gear` uses g = 0.75: after the ring turns
1/(n·g) the picture must repeat, and after half that the slots and bars must
have swapped. The integer-gear negative control fails it.

**RadiusPx is 0 before the first render.** The plugin computes it in
ProcessOpenGL, so a check that read it before rendering divided by zero.

## Would this hold on another rasteriser, at another raster?

- **Every number the shader uses is evaluated per pixel from closed forms.**
  There is no state texture and no feedback, so a different GPU can only
  differ in rounding. `--area` and `--crossing` are derived from the
  equations, with tolerances from the edge lengths and the pixel size, not
  fitted to this GPU.
- **No trig built-ins.** GLSL 4.10 specifies no accuracy for `atan`. The
  angle is A&S 4.4.49 (2e-8 rad) with an octant reduction. `log2` is the
  only transcendental. verify.sh greps for sin/cos/tan/atan.
- **Two rasters and two renderers.** Every picture check runs at 1280x720
  and 320x180 on this Mac's GPU, and again at 320x180 on Apple's software
  renderer (`RDTEST_RENDERER=software`), which is what a GPU-less CI runner
  gets.
- **The hub is a singularity.** At r → 0 the spokes' gradient blows up. The
  coverage returns the mean there, so the centre is a grey of the right
  value, never noise. A real lens has the same mush.

## A check that cannot fail is not a check

`rdtest --negative` reruns the checks against 13 deliberately wrong models:
duty drawn at 80%, twist flipped, rings inward, gears rounded, a float host
clock, a float accumulator, the clip mirrored, the source premultiplied,
angles reset on resize, cues ramping, Frame still cut at the rim, Grow's new
slot born at full width, and Blend's weights swapped. Every one fails. The area negative is caught for
every case at 1280x720 but only some at 320x180: the Koksma bound is loose at
small rasters, and the 720p raster carries it.

### The recorded mutation

`tools/mutate.sh` changes one character in each of eight places, then requires
a named check to fail:

| Mutant | Caught by |
| --- | --- |
| Spiral twist sign, `-` → `+` | `--crossing` |
| Pulse integral, `*` → `+` | `--area` |
| Rings travel, `-` → `+` | `--rings` |
| Angle octant reflection, `-` → `+` | `--crossing` (only since the octant cases) |
| Backdrop, `+` → `-` | `--over-check` |
| PlateClock accumulation, `+` → `-` | `--clock-law` |
| Grow's last slot not scaled to its part-period, `*` → `+` | `--morph` |
| Rim's Disc and Frame swapped, `=` → `!` | `--rim` |

8 of 8 caught.

## Shape of the code

- `source/Controls.{h,cpp}`: the parameter table, names, groups, mappings,
  `WrapTurns` and `PlateClock`. No GL.
- `source/Shaders.{h,cpp}`: the GLSL, assembled from pieces (`kVersion`,
  `kCommon`, `kApertureFragment`).
- `source/Radial.{h,cpp}`: the plugin class: clock, angles, uniforms, one
  quad, the test hooks.
- `source/SourcePlugin.cpp`, `source/EffectPlugin.cpp`: the two
  registrations. `radial_core` is an OBJECT library, so the file-scope
  registrations are linked.
- `source/GLState.h`, `Diag.{h,cpp}`, `StoatworksAbout*.h`: conway's.
- `tools/rdtest/main.cpp`: the harness. `tools/verify.sh`, `mutate.sh`,
  `sweep.py`, `glslc.sh`: conway's, adapted.

## What is genuinely verified, and what is assumed

Verified, on this Mac (M4 Max), with numbers in README's Status:

- open area against the analytic integral (`--area`);
- window position, lean and area against the crossing model (`--crossing`);
- ring radii (`--rings`) and the gear law (`--gear`);
- Resolume's millisecond clock in double (`--clock`, `--clock-law`);
- the Over's Mix 0 and Backdrop 1 (`--over-check`), the source's straight
  alpha (`--alpha`), resize (`--resize`), the GL state (`--state`);
- Rim (`--rim`) and Slot Morph (`--morph`): Frame fills the raster and is
  Disc inside the rim; Step rounds; Grow and Blend keep the duty at any count
  and arrive at each whole count's picture;
- 82 parameters alive across both plugins (`tools/sweep.py`).

Assumed, never seen:

- **That it loads in Resolume on macOS.** It has never been loaded in Arena or
  Avenue on a Mac. oxbow's probe and selftest are the only Mac host to have
  loaded it. On Windows, the fleet's Arena gate runs the release's DLLs on
  software rendering (README's Status has the result); nothing is timed there.
- **That it looks like the video.** The mechanism is the video's; the look
  (flat light, no glass, no vignetting) is not a claim.

## Not done

Released v0.1.0 on 2026-12-19 and v0.2.0 on 2026-12-20 (public repo, registered with the fleet, user
guide, project page). Browser demo at radial-demo.stoatworks-labs.com
(`demo/`, see CLAUDE.md); video rsxs7ehiHPQ on YouTube. Not done: Arena
on macOS, an OpenFX port, Arena-native presets. `StoatworksAbout.h` and `ATTRIBUTIONS.md` are
generated by the backend's sync scripts; the workflows are eddy's.

The flash rule (Allan's, 2026-11-18): never change a default for flash safety,
warn instead. Radial's defaults measure 0 flashes a second; a fast Drive with
few wide slots and a high Gear measures up to 16.5. The README and guide warn.

## Open design questions

- Should a plate be able to take a mask image instead of a field? That
  would make Radial a compositor of keys, closer to the literal request
  ("stacks multiple masks/keys"), at the cost of exact coverage.
- Is ±2 turns/s enough Drive? The video's ring moves much slower, but VJ use
  may want strobing.
- Should Plate Shade's metal colour be a control?
