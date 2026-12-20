# radial

> **AI-assisted project.** This codebase was created with [Claude](https://claude.com/claude-code)
> (Anthropic), directed and reviewed by a human author. It has **never been
> loaded into Resolume on a Mac**. On Windows, the v0.1.0 release's own DLLs pass the
> fleet's Arena gate in Resolume Arena 7.27.1 on software rendering (15 checks, none
> failed). On macOS it has been loaded by [oxbow](https://github.com/stoatworks-labs/oxbow),
> a real FFGL host that is not Resolume. Everything below is measured by an offline
> harness that drives the real plugin classes in a headless GL context, on this Mac's
> GPU at two rasters and again on Apple's software renderer. `rdtest --area` finds
> every frame's open area within **1.2e-5** of the analytic integral at 1280x720.
> `--crossing` puts each window where a spoke meets the cam to **0.01 px**, with the
> lean the model predicts, in all eight octants. `rdtest --negative` reruns the checks
> against thirteen deliberately wrong models, and `tools/mutate.sh` changes one character
> of the shipped shader and code eight times. Every one is caught. A control sweep fails
> if any of the 82 parameters does nothing.

Slotted plates turning over a light, for Resolume Arena/Avenue, as two FFGL plugins:
**SW Radial**, a source that draws the aperture as light on transparency, and **SW
Radial Over**, an effect whose clip shows only through it.

![Three apertures: twelve spokes under a twelve-slot cam, windows marching along each spoke; the same with a log-spiral cam and rings, in blue; spiral, rings and log spiral combined Exclusive, an orange moiré](docs/hero.png)

<sub>Left: the source's defaults after two seconds. Middle: a log-spiral cam and a
ring plate, blue. Right: three plates combined Exclusive. Rendered by the plugin's
offline harness (`rdtest`), not captured from Resolume.</sub>

<!-- downloads:start -->

## Download

**[v0.1.0](https://github.com/stoatworks-labs/radial/releases/tag/v0.1.0)** — prebuilt for macOS and Windows. Pick your platform:

<details>
<summary><b>macOS</b> — Universal (Apple Silicon + Intel)</summary>

| Build | Download | Size |
| --- | --- | --- |
| Universal (Apple Silicon + Intel) · .dmg disk image | [`radial-0.1.0-macos-universal.dmg`](https://github.com/stoatworks-labs/radial/releases/download/v0.1.0/radial-0.1.0-macos-universal.dmg) | 378 KB |
| Universal (Apple Silicon + Intel) · .zip archive | [`radial-macos-universal.zip`](https://github.com/stoatworks-labs/radial/releases/latest/download/radial-macos-universal.zip) | 332 KB |

</details>

<details>
<summary><b>Windows</b> — x64</summary>

| Build | Download | Size |
| --- | --- | --- |
| x64 · .exe installer | [`radial-0.1.0-windows-x86_64-setup.exe`](https://github.com/stoatworks-labs/radial/releases/download/v0.1.0/radial-0.1.0-windows-x86_64-setup.exe) | 245 KB |
| x64 · .zip archive | [`radial-windows-x86_64.zip`](https://github.com/stoatworks-labs/radial/releases/latest/download/radial-windows-x86_64.zip) | 219 KB |

</details>

All builds, checksums and release notes: [github.com/stoatworks-labs/radial/releases](https://github.com/stoatworks-labs/radial/releases).

macOS builds are signed and notarised and open normally. The Windows builds are unsigned, so SmartScreen warns once.

<!-- downloads:end -->

## Video

> **Photosensitivity warning:** at some settings these plugins can turn large areas of light
> on and off fast enough to flash. Measured frame by frame, nothing in the video goes over
> three flashes a second.

[![Radial: slotted plates turning over a light, for Resolume](docs/video-thumb.png)](https://www.youtube.com/watch?v=rsxs7ehiHPQ)

## The one idea

**Light passes only where every plate is open.** In snappiness's
[iris lens](https://youtu.be/C0heNYbhG3s), a fixed plate of straight radial slots
sits under a ring of curved cam slots. A window opens where a spoke crosses a cam
slot, and turning the ring slides every window along its spoke at once.

Radial stacks up to four such plates. Each one is a slot pattern on the disc:

- **Spokes**: straight radial slots, the fixed plate;
- **Spiral**: slots that wind by Twist turns from the hub to the rim, the cam;
- **Log Spiral**: slots that wind by Twist turns every time the radius doubles;
- **Rings**: concentric slots, which travel outward as the plate turns.

Every plate turns at its own **Gear** times the **Drive**, so the plates slide past
each other and the crossings move. Nothing is a picture of a lens: each slot edge is
the solution of one equation, and every pixel is filtered to the exact area of slot
it covers, so the edges stay clean at any slot count and any raster.

## Controls

**Aperture.** Size (the rim, as a fraction of half the short side; past 1 it leaves
the frame; with Rim at Frame, the plates' scale), Rim (Frame, the default: the plates
fill the picture to every corner; Disc: they stop at the rim, as in v0.1.0), Bore (an
open hole at the centre), Centre X and Y, Combine (Intersect: lit where every plate is
open, the lens; Union: where any plate is; Exclusive: where an odd number are),
Softness (up to 64 px of blur across every edge), Slot Morph (what a Count between two
whole numbers draws: Step, the nearest whole count; Grow, the next slot growing in at
the plate's seam; Blend, a cross-fade of the two counts).

**Drive.** Drive (the ring's speed, ±2 turns a second, slow near the middle of the
knob), Drive Position (turns the whole mechanism by hand, for cues and scrubbing).

**Plate 1 to 4.** Shape (Off, Spokes, Spiral, Log Spiral, Rings), Count (1 to 48, a
slider that can be ramped; it was the whole-number Slots in v0.1.0, so a composition
saved with v0.1.0 opens with the default counts),
Width (how much of each slot period is open), Twist (the spirals' wind, ±3 turns),
Gear (the plate's ratio to the drive, ±4), Phase (a fixed rotation), Invert (slots
become bars). Plates 1 and 2 are the video's lens; 3 and 4 start Off.

**Look.** On the source: Light Hue, Light Saturation, Brightness, Plate Shade (draws
the blocking metal, dim grey, instead of leaving it transparent). On the Over:
Backdrop (how much of the clip shows behind the plates) and Mix.

## Status

**v0.2.0 (20 December 2026), early days.** v0.2.0 adds Rim (Frame by default: the plates fill the picture) and Slot Morph with a continuous Count (radial#2, radial#3); v0.1.0 was the first release (19 December 2026). There is a
[user guide](https://stoatworks-labs.com/software/radial/guide/) ([PDF](docs/USER-GUIDE.pdf))
a [project page](https://stoatworks-labs.com/software/radial/) and a
[browser demo](https://radial-demo.stoatworks-labs.com/) (below), and a
[video](https://www.youtube.com/watch?v=rsxs7ehiHPQ). No Arena presets.

It has **never been loaded into Resolume on a Mac**. `oxbow probe` reads the bundles as a host
does (`SW Radial` / `RI01` / source, `SW Radial Over` / `RI02` / effect) and `oxbow
selftest` renders 120 frames through each. On Windows, the release workflow builds the x64
DLLs and the fleet's Arena gate runs them (below). No OpenFX port.
Built and measured on macOS (Apple Silicon, M4 Max).

What is measured, on this machine, at 1280x720 and 320x180 on the GPU and at 320x180 on
Apple's software renderer:

| | |
| --- | --- |
| Open area (5 plate set-ups) | 2e-6 to 1.2e-5 from the integral at 1280x720 (bound 0.016 to 0.03); at most 1.1e-4 at 320x180 |
| Counts between whole numbers (`--morph`) | Step 11.7 and 12.3 are 12 exactly; Grow and Blend keep each plate's duty at 2.5, 4.6, 6.4, 7.3 and 12.2 slots (angular plates within 1.2e-5 at 1280x720, Rings under Grow within 9.6e-3, bound 0.02); 1e-4 past 12 and short of 13 each is that whole count's picture (Blend within 1e-4, Grow within 0.017, bound 0.035) |
| Rim at Frame (`--rim`) | every pixel lit with every plate Off; inside the rim the same picture as Disc, bit for bit |
| Windows where spoke meets cam (15 cases, every octant) | radius within 0.01 px; lean matches π·w²/(3·T·ρ) rad; area within 0.2 px² of the model (bounds 20 to 36 px²) |
| Rings | each ring's radius within 0.01 px |
| Gear (g = 0.75, not whole) | after the ring turns 1/(n·g) the picture is back to within 1.6e-4 (bound 9.7e-4); after half that, slots and bars have swapped and add up to the plain disc within 1.5e-4 |
| Resolume's millisecond clock | unit voted after 5 frames; every dt within 6.2e-11 s; after 10⁶ frames the plates are 1.1e-11 turn from gear × speed × t |
| The Over | Mix 0 is the clip exactly (difference 0); Backdrop 1 is the clip exactly |
| The source's alpha | straight: colour within 1.2e-7 of the light; alpha 0 outside the rim |
| Resize, GL state | the plates' angles survive a resize exactly; the host's GL state comes back |
| Cost (M4 Max) | 0.2 to 0.7 ms a frame from 720p to 4K, both plugins, 4 plates with Softness included |

### In Resolume Arena 7.27.1, on Windows (2026-12-19)

The v0.1.0 release's own x64 DLLs (`radial-windows-x86_64.zip`, built by release.yml on
windows-2022 with MSVC), through the fleet's Arena gate (plugin-bench's arenaprobe, on a
Windows VM with Mesa llvmpipe software rendering): 15 checks passed, none failed, none
skipped. Both plugins load and register as RI01 source and RI02 effect; all 45 and 43
controls (44 with Arena's Opacity) arrive with the declared name, order, type, range and
default, the names at the 16-character limit complete; both render. 39 of the source's
controls and all 39 picture controls of the Over move the picture, judged with the ring
stopped (Drive at the middle of its knob), the plates that start Off switched on, and
Drive Position and Phase probed at 0.04 and 0.3 turn (0 and 1 are the same angle). The
source's Drive reads inconclusive against its own motion, not dead. Arena's log stays
clean and Arena survives the run. Nothing on a Windows GPU, and nothing was timed.

### Photosensitivity

At its defaults Radial doesn't flash: 0 flashes a second in any third of the frame, measured
over the harness's output by the WCAG general-flash rule. At a fast Drive with few, wide
slots and a high Gear it can: one ring at Gear 4 and full Drive measured 8.5 flashes a
second, two spokes at Gear 4 and full Drive 16.5. The guide says so too. Keep Drive slow, or
the slots many and narrow, when the picture is large and bright.

## Browser demo

**<https://radial-demo.stoatworks-labs.com/>** — both plugins, their own controls and
defaults. The aperture pass is the plugin's own GLSL, spliced unedited into
`demo/shaders.js` (`demo/tools/check_shaders.py`, run by `tools/verify.sh`, fails on a
changed character). The CPU half — the conversions, the plate clock and the light's colour
— is a JavaScript port in `demo/plugin.js` that **nothing checks but a reader**. It was
compared once with `rdtest` (2026-12-19, 960x540, the ring stopped and turned by hand,
all four shapes in Exclusive with Bore, Softness, Plate Shade and a coloured light): every
channel of every pixel within 1 of 255. The source writes straight alpha and the browser's
canvas is premultiplied, so the page premultiplies after the plugin's pass with a pass of
its own. The Over runs on the page's generated clips or a file
of your own. It is a demo, not the plugin, and the page says what it does not reproduce.

## Build

C++17 + GLSL 4.10, CMake, FFGL 2.1 (SDK vendored as a submodule). macOS builds are
universal (arm64 + x86_64).

    git submodule update --init --recursive
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    cmake --install build          # both bundles into Resolume's Extra Effects

## Building and testing

The offline harness renders the real plugin classes headlessly:

    ./build/rdtest --out /tmp/radial.png --frames 120   the source
    ./build/rdtest --over --out /tmp/over.png           the effect, on a test card
    ./build/rdtest --area         open area against the integral
    ./build/rdtest --crossing     the windows where spoke and cam cross
    ./build/rdtest --rings        ring radii as the plate turns
    ./build/rdtest --rim          Frame fills the raster; inside the rim it is Disc
    ./build/rdtest --morph        Step rounds; Grow and Blend keep the duty and are continuous
    ./build/rdtest --gear         a fractional gear turns its plate g times the ring
    ./build/rdtest --clock        Resolume's millisecond clock, in double
    ./build/rdtest --over-check   Mix 0 and Backdrop 1 are the clip, not mirrored
    ./build/rdtest --alpha        the source's straight alpha
    ./build/rdtest --resize       the plates keep turning through a resize
    ./build/rdtest --state        the GL state handed back
    ./build/rdtest --clock-law --cues --names   (no GL)
    ./build/rdtest --negative     every check above, against a wrong model
    ./build/rdtest --offline      the no-GL subset and its negative controls
    tools/mutate.sh               one character changed, a check must fail
    python3 tools/sweep.py        no control is silently dead
    ./build/rdtest --bench        720p through 4K, both plugins
    tools/verify.sh               all of it, the software renderer too, in about two minutes

Filming uses the fleet's frame format and cue sheets:

    ./build/rdtest --pipe --frames 600 --size 1280x720 --script cues.txt \
      | ffmpeg -f rawvideo -pix_fmt rgba -s 1280x720 -r 60 -i - radial.mp4

<!-- attributions:start -->
This project is built on other people's work — see [ATTRIBUTIONS.md](ATTRIBUTIONS.md).
<!-- attributions:end -->

## Licence

MIT.

The mechanism is from snappiness's video; nothing was taken from it but the idea.
