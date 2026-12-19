# SPEC — radial (SW Radial RI01 source, SW Radial Over RI02 effect)

Requested by Allan on 2026-12-19: "a new resolume plugin/generator, which stacks
multiple masks/keys on top of each other with motion, similar to the way the slots
in the aperture ring in https://youtu.be/C0heNYbhG3s move relative to each other to
create different patterns".

## The reference

snappiness, "I Built a Camera Lens That Works Like the Human Eye" (YouTube
C0heNYbhG3s). Around 10:20 the aperture ring is shown open: a fixed plate cut with
straight RADIAL slots, and over it a turning ring cut with CURVED (spiral) cam
slots. A pin rides where each pair of slots crosses, so turning the ring slides
every crossing in or out along its radial slot. Light passes only where both
plates are open: the crossings are the windows, and they travel radially as the
ring turns.

## The one idea

**A stack of slotted plates over a light. A point is lit where every plate is
open.** Each plate is a ring of `n` identical slots of one family, written as a
scalar field `f` in slot periods; the slot is open where `fract( f + w/2 ) < w`.
One drive ring turns, and each plate follows it through its own gear ratio. Nothing
is drawn as a pattern: the travelling windows, the iris, the stars, the moiré and
the rosettes fall out of the overlap of the stack.

| Shape      | field f (turns, ρ = r / R)            | what turning does                 |
| ---------- | ------------------------------------- | --------------------------------- |
| Spokes     | n ( a − θ )                           | the slots rotate                  |
| Spiral     | n ( a − θ − T ρ )  (Archimedean)      | the cam: crossings slide radially |
| Log Spiral | n ( a − θ − T log2 ρ )                | crossings zoom (equiangular)      |
| Rings      | n ρ − θ                               | the rings travel outward          |

Spokes under a Spiral is the lens. The crossing of the spoke at angle 0 with the
spiral is at ρ* = ( θ_spoke − θ_spiral + m / n ) / T, so it moves −1 / T radius per
turn of relative rotation, in closed form.

## Identity

- Repo `~/dev/radial`, intended home `github.com/stoatworks-labs/radial`.
- `SW Radial` (9 bytes) `RI01` source; `SW Radial Over` (14 bytes) `RI02` effect.
  `RA01/02` are radar's, `RD01` resodoom's, `RL01` relay's: `RI` checked free across
  `~/Projects/resolume` and `~/dev` on 2026-12-19.
- Bundle ids `com.stoatworks.ffgl.radial`, `com.stoatworks.ffgl.radial.over`.

## Rendering

One pass. Per pixel: polar position about the centre; per plate its field `f`, the
field's gradient |∇f| in closed form (periods per pixel), and the slot's coverage as
the EXACT box filter of the pulse train along the gradient over one pixel
(+ Softness): `( I( g + h ) − I( g − h ) ) / 2h`, `I( g ) = floor( g ) w + min( fract( g ), w )`.
So an edge is antialiased evenly at any slot count, and where the slots are finer
than a pixel (the centre of a spoke plate) the plate fades to its duty `w`, the
picture's integral preserved. No trig built-in (fleet rule): the angle is
Abramowitz & Stegun 4.4.49's polynomial for atan (|error| ≤ 2e-8 rad) with octant
reduction. Plate angles are reduced to [0, 1) turns on the CPU in double.

Combine: Intersect (product: the lens), Union, Exclusive (odd count). The Bore (an
open hole at the centre) is unioned in; the Aperture (the rim) bounds everything.

Source output is STRAIGHT alpha (Arena reads an FFGL source as straight): light
colour where open, the plates' metal at Plate Shade where closed, transparent
outside the rim. The Over is premultiplied: the clip × ( coverage + ( 1 − coverage )
Backdrop ), mixed with the clip by Mix, read by texelFetch so Mix 0 is the clip bit
for bit.

## Controls

Aperture: Size, Bore, Centre X, Centre Y, Combine, Softness. Drive: Drive (turns/s,
bipolar), Drive Position (a manual turn of the ring). Plate 1..4: Shape (Off,
Spokes, Spiral, Log Spiral, Rings), Slots (integer 1..48), Width (duty), Twist,
Gear, Phase, Invert. Look (source): Light Hue, Light Sat, Brightness, Plate Shade.
Over: Backdrop, Mix. About block last.

## Claims the harness checks (each at 1280x720 and 320x180, software renderer too)

- `--area`: one plate of any shape, duty w, fills w of the aperture (Koksma bound).
- `--crossing`: Spokes x Spiral: the window's centroid radius follows
  ρ* = fract( −p ) / T to the closed form, and its area is the overlap's.
- `--rings`: Rings travel 1 / n radius per turn.
- `--gear`: a plate geared g repeats after 1 / ( n g ) turns of the ring and
  complements after half that (duty ½), for non-integer g.
- `--clock`: at Resolume's 499 million ms the plates advance Drive x Gear x t
  exactly; `--clock-law` (no GL) the accumulator over a million frames.
- `--over-check`, `--alpha`, `--resize`, `--state`, `--names`.
- `--negative`: a wrong model per check; `tools/mutate.sh`: GLSL mutants.
- `tools/sweep.py`: no dead control.
