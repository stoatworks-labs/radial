# Radial user guide

Radial is **slotted plates turning over a light, for [Resolume](https://resolume.com) Arena
and Avenue**, as two FFGL plugins in one download: **SW Radial**, a source that draws the
aperture as light on transparency, and **SW Radial Over**, an effect whose clip shows only
through it.

The idea comes from a camera iris made of slots: a fixed plate of straight radial slots sits
under a ring of curved cam slots. Light gets through only where a spoke crosses a cam slot,
and turning the ring slides every one of those windows along its spoke at once. Radial
stacks up to four such plates, turns each at its own gear, and lets you choose how they
combine.

![Twelve white spokes under a twelve-slot spiral cam: a window wherever a spoke crosses a cam slot, in rows along every spoke](looks/defaults.png)

*SW Radial at its defaults, two seconds in: the spokes plate and the spiral cam, from the
offline harness, not captured from Resolume.*

> **Before you rely on this:** it's at **v0.1.0**, the first release, and early days. It has
> **never been loaded into Resolume on a Mac**. On Windows, the release's own x64 build is
> run through the fleet's Arena gate in Arena 7.27.1 with software rendering.
> Everything else is measured offline on an Apple Silicon Mac, by a harness that drives the
> plugins' own classes in a headless GL context: the open area of the whole frame against
> its exact integral, each window where a spoke meets the cam against a derived model to a
> hundredth of a pixel, ring radii, fractional gears, Resolume's millisecond clock, the Over
> at Mix 0 being the clip exactly, and every control of both plugins changing the picture.
> Thirteen models that are wrong on purpose and eight one-character changes to the shipped code are
> all caught. It hasn't been in front of a live camera, in Avenue, or through a whole show.
> Try it on a spare layer before you put it in a show.
>
> This codebase was created with AI assistance, directed and reviewed by a human author.

> **Photosensitivity:** at its defaults Radial doesn't flash (0 flashes a second in any
> third of the frame). At a fast **Drive** with few, wide slots and a high **Gear** it can:
> one ring at Gear 4 and full Drive measured 8.5 flashes a second, two spokes at Gear 4 and
> full Drive 16.5. That is well over the 3-a-second line for photosensitive viewers. Keep
> Drive slow, or slots many and narrow, when the picture is large and bright.

---

## Installing

Every download carries both plugins: **SW Radial**, a source (`Radial.bundle` on macOS,
`Radial.dll` on Windows), and **SW Radial Over**, an effect (`Radial Over.bundle`,
`Radial Over.dll`). Drop them into Resolume's effects folder and restart Resolume:

```
macOS    ~/Documents/Resolume Arena/Extra Effects/
Windows  %USERPROFILE%\Documents\Resolume Arena\Extra Effects\
```

Avenue uses the same layout under its own folder name. SW Radial appears among the sources
and SW Radial Over in the effects browser.

The macOS download is a universal build (Apple silicon and Intel), as a `.dmg` or a `.zip`.
It's **Developer ID-signed and notarised**, so the bundles just load. The Windows download is
an x64 installer or a `.zip`. The installer offers Arena's folder above; change it on the
folder page if you use Avenue. It isn't code-signed, so it trips SmartScreen once: **More
info** → **Run anyway**. Or skip the installer and copy the two `.dll` files out of the `.zip`
into the folder by hand.

---

## Start here

1. Put **SW Radial** in a clip slot and trigger it. You get the lens above: plate 1 is twelve
   straight **Spokes**, plate 2 a twelve-slot **Spiral**, and windows open where they cross.
   The ring turns slowly on its own (**Drive**), so the windows march out along the spokes.
2. Turn **Drive** to the middle of its knob. Everything stops. Now turn **Drive Position**
   by hand: that's the ring turned by hand, and it's what to cue or put on a fader.
3. Change **Plate 2 Twist**. A small twist gives many windows along each spoke; a large one
   gives few. At 0 the spiral is a set of spokes too.
4. Turn on **Plate 3** (set its Shape to Rings) and try **Combine**: Intersect lights only
   where every plate is open, Union where any is, Exclusive where an odd number are.
5. To key a clip, put **SW Radial Over** on the clip instead. The clip shows through the
   windows; **Backdrop** lets some of it through the metal too.

SW Radial writes **straight alpha**: transparent where the plates block the light, so it
works as a mask or key over whatever is under it in the layer stack. Turn up **Plate Shade**
to draw the metal instead.

---

## How the plates work

A plate is a set of slots cut in a disc (or, with **Rim** at Frame, in a sheet that fills the
picture). Each plate has one **Shape**:

- **Spokes**: straight slots from the hub to the rim, like the fixed plate of the iris.
- **Spiral**: slots that wind round by **Twist** turns between the hub and the rim, like the
  cam ring. Negative Twist winds the other way.
- **Log Spiral**: slots that wind by **Twist** turns every time the radius doubles, so they
  look the same at every scale and crowd in towards the hub.
- **Rings**: concentric slots. As the plate turns, they travel outward (or inward at a
  negative Gear) and new ones appear at the hub.
- **Off**: the plate isn't there.

Every plate turns at **Gear** × **Drive**. Two plates at the same gear turn together, and
nothing between them changes; plates at different gears slide past each other, and that is
what moves the windows. That's why plate 1, the spokes, starts at Gear 0: it's the fixed
plate.

![A blue lens: a log-spiral cam and a set of rings over the spokes, combined Intersect, so only short ticks of light remain along each spoke](looks/rings.png)

*Spokes, a Log Spiral cam and Rings, Intersect: three plates, so a window needs all three
open.*

---

## The Aperture group

- **Size**: the rim, as a fraction of half the frame's short side. Past about two thirds
  of the knob the rim leaves the frame. With Rim at Frame there is no rim to see, and Size
  is the plates' scale: how far apart the rings are and how tightly a spiral winds.
- **Rim**: **Frame** (the default) takes the rim away, so the plates run on to every edge
  and corner of the picture, whatever its shape. **Disc** keeps them inside a disc of radius
  Size, as v0.1.0 drew it; that's the one for a lens or a ring light.
- **Bore**: an open hole at the centre, cut through every plate. Handy for a ring light.
- **Centre X / Centre Y**: where the aperture sits.
- **Combine**: how the plates stack. **Intersect** (light only where every plate is open:
  the lens), **Union** (where any plate is open), **Exclusive** (where an odd number are: a
  moiré of the plates).
- **Softness**: blurs every edge, up to 64 pixels across. At 0 the edges are as sharp as the
  pixels allow, and never jagged.
- **Slot Morph**: what a plate's **Count** draws between two whole numbers, for when you ramp
  it on a timeline or an envelope:
  - **Step** (the default): the nearest whole count, so 12.4 is 12 slots and the count jumps
    as it passes 12.5. This is the v0.1.0 picture.
  - **Grow**: the slots spread apart evenly and the next one grows in from nothing at one
    place on the plate (its seam, which turns with the plate), reaching full width as the
    count arrives at the next whole number. A real morph, but you can see where the new slot
    is born. Rings have no seam, so they simply tighten.
  - **Blend**: a cross-fade between the two whole counts either side. No seam anywhere, but
    half-way it looks like a dissolve rather than a reshaping.

  Whatever the mode, a whole count draws the same picture, and the plate stays open on the
  same share of the picture all the way.

![Spiral, rings and log spiral combined Exclusive in orange: a chequered moiré that winds in towards the hub](looks/exclusive.png)

*Plates 2, 3 and 4 combined Exclusive, plate 1 off.*

## The Drive group

- **Drive**: how fast the ring turns, up to two turns a second either way. The middle of the
  knob is stopped, and the knob is gentle near the middle so slow drives have room.
- **Drive Position**: turns the whole mechanism by hand, 0 to 1 turn, on top of whatever
  Drive is doing. With Drive stopped, it's the ring on a fader.

## Plate 1 to Plate 4

Each plate has the same seven controls:

- **Shape**: Off, Spokes, Spiral, Log Spiral or Rings.
- **Count**: how many slots, 1 to 48. It's a slider, so it can be ramped; **Slot Morph**
  decides what happens between whole numbers. It was a whole-number control called Slots in
  v0.1.0, and Resolume matches saved values by name, so a composition saved with v0.1.0
  opens with every plate at its default count: set them again.
- **Width**: how much of each slot period is open, from a hairline to nearly all of it.
- **Twist**: the spirals' wind, ±3 turns. Spokes and Rings ignore it.
- **Gear**: the plate's speed as a multiple of the Drive, ±4. 0 holds it still.
- **Phase**: turns the plate by a fixed amount, 0 to 1 turn.
- **Invert**: swaps slots and bars.

Plates 1 and 2 start as the iris's lens; plates 3 and 4 start Off, set up as Rings and a Log
Spiral, ready to turn on.

## The Look group

On **SW Radial**:

- **Light Hue / Light Saturation / Brightness**: the light's colour. At saturation 0 it's
  white.
- **Plate Shade**: draws the metal, a dark grey, where the plates block the light inside the
  rim. At 0 the metal is transparent.

![The defaults with Plate Shade at full and a Bore: white windows and a white hole in the middle of a dark grey disc](looks/shade.png)

*Plate Shade at 1, Bore 0.15.*

---

## SW Radial Over: your clip through the aperture

SW Radial Over has the same Aperture, Drive and Plate controls. Its Look group is different:

- **Backdrop**: how much of the clip shows through the metal and outside the rim. At 0 only
  the windows show the clip; at 1 the plates vanish.
- **Mix**: the effect's strength. At 0 the clip passes through exactly as it came in.

![A frame of Resolume's NoHopeJustFear_44 demo clip seen through the lens: skulls in shadow, with bright windows along twelve spokes](looks/over.png)

*SW Radial Over at its defaults with Backdrop 0.15, on a frame of Resolume's
NoHopeJustFear_44 demo clip.*

![The same clip through eight rings and six spokes combined Union: the clip shows everywhere but where both plates are solid](looks/over-union.png)

*Rings and Spokes, Union, Size 1, Backdrop 0.1.*

---

## Recipes

- **Iris lens**: the defaults. Drive slow (a little right of the middle), or stopped with
  Drive Position on a fader.
- **Ring light**: plate 1 Rings with 1 or 2 slots, plate 2 Off, a Bore, Softness up.
- **Shutter**: plate 1 Spokes with 6 slots at Width 0.5, plate 2 Spokes with 6 slots at
  Width 0.5 and Gear 1, Intersect. Drive opens and closes the shutter.
- **Moiré**: three plates with close slot counts (12, 13, 14), Exclusive, Drive slow.
- **Wipe through a clip**: SW Radial Over, one Spiral with a large Twist and Width near 1,
  Drive Position from 0 to 1.

---

## How it works

Every plate is one equation in the pixel's distance and angle from the centre. A slot edge
is wherever that equation crosses a whole number. The equation's slope tells the plugin how
fast the slots go by across one pixel, so each pixel is lit by exactly the fraction of slot
it covers, worked out in one step, with no extra samples. That's why edges stay clean at 48
slots, in the hub, and at any resolution, and why Softness is just a wider pixel.

The angle is worked out from a published polynomial rather than the GPU's own arctangent,
whose accuracy GLSL doesn't promise. Each plate keeps its own angle in double precision
across frames, so plates on fractional gears never jump, and Resolume's millisecond clock
never rounds the motion.

---

## Performance

Measured by the offline harness on an Apple M4 Max, GPU milliseconds a frame:

| | 720p | 1080p | 4K |
| --- | --- | --- | --- |
| SW Radial, defaults | 0.30 | 0.20 | 0.38 |
| SW Radial Over, defaults | 0.16 | 0.25 | 0.70 |
| SW Radial, four plates and Softness | 0.18 | 0.21 | 0.51 |

That's a small slice of any frame. Nothing was timed inside Resolume, and nothing was timed
on Windows.

---

## If it looks wrong

- **Nothing moves**: Drive is at the middle of its knob, or every plate has the same Gear.
- **Nothing shows**: Intersect with a plate whose Width is tiny, or two plates whose slots
  never cross. Try Union to see each plate.
- **A grey smudge in the centre**: that's the hub, where every slot meets; the plugin draws
  the average there rather than noise. A Bore covers it.
- **The aperture is cut off**: Rim is at Disc and Size is past about two thirds of its knob, or
  Centre is off-centre. Rim at Frame fills the picture.
- **The count jumps when I ramp it**: Slot Morph is at Step. Set it to Grow or Blend.
- **The clip is gone outside the rim on the Over**: that's Backdrop 0 with Rim at Disc. Raise
  Backdrop, or set Rim to Frame.

## Known limits

- Never loaded into Resolume on a Mac. On Windows, only the fleet's Arena gate has run it.
- Intersect multiplies the plates' coverage, which is exact away from places where two edges
  cross inside one pixel, and very close there.
- Four plates. No plate can take a mask image.
- No Arena presets.
- **There is a browser demo** at [radial-demo.stoatworks-labs.com](https://radial-demo.stoatworks-labs.com/).
  It is a port to a web page, not the plugin: the aperture shader runs unedited in WebGL2,
  and the conversions and the plate clock are rewritten in JavaScript. The source is premultiplied by the page for the browser's canvas.

## About

The last group, **About**, has the plugin's name, version, licence and maker, and buttons that
open the project page, this user guide, the source on GitHub and the support page in your
browser.

## Links

- Project page: [stoatworks-labs.com/software/radial](https://stoatworks-labs.com/software/radial/)
- Source: [github.com/stoatworks-labs/radial](https://github.com/stoatworks-labs/radial)
- User guide: [stoatworks-labs.com/software/radial/guide](https://stoatworks-labs.com/software/radial/guide/)

## Reporting something

If something's wrong, shout at
[github.com/stoatworks-labs/radial/issues](https://github.com/stoatworks-labs/radial/issues).
A screenshot, which plugin, each plate's Shape, Count and Gear, the Rim, Slot Morph, the Combine, and the log are
usually enough. The log is at `~/Library/Logs/radial/` on macOS and
`%LOCALAPPDATA%\radial\logs\` on Windows.
