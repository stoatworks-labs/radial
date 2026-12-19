# Attributions

Radial is built on other people's work. This file lists what that work is, who did
it, and what it is doing here.

It is generated — the master lists live in the `stoatworks-backend` repo and are
pushed out by `scripts/sync-attributions.py`. Edit it there, not here.

## Code we derived from other people's work

Someone else solved this first, and this project would not exist in its current form without their work.

### The plugins' shape, the harness and the tooling — Stoatworks conway

<https://github.com/stoatworks-labs/conway>  
Licence: MIT  
Copyright: Stoatworks Labs

One core registered as a source and an Over effect, HostOrder() with the About block last, the host-clock unit vote, GLState.h, Diag, the harness's rig, cue sheets and --pipe, tools/verify.sh, tools/mutate.sh, tools/glslc.sh and tools/sweep.py are conway's (which carries them from radar, boreal, flyback and the plugins before them); the CI and release workflows are eddy's. All adapted.

## Third-party code this project uses

Libraries, SDKs and frameworks the project is built on or bundles.

### Resolume FFGL SDK

<https://github.com/resolume/ffgl>  
Licence: BSD-3-Clause  
Copyright: FreeFrame

Vendored as a git submodule at external/ffgl (third_party/ffgl in oxbow).

The plugin ABI itself. An FFGL effect or source is defined by this SDK's headers — there is no other way to be loadable by Resolume Arena and Avenue.

### GLEW — the OpenGL Extension Wrangler Library

<https://github.com/nigels-com/glew>  
Licence: BSD-3-Clause (with Mesa 3-D and Khronos components)  
Copyright: Milan Ikits, Marcelo E. Magallon and Lev Povalahev

Arrives inside the FFGL submodule at external/ffgl/deps/glew-2.1.0. Not fetched separately.

Resolves OpenGL entry points on Windows, where the system headers stop at OpenGL 1.1.

### libpng

<http://www.libpng.org/pub/png/libpng.html>  
Licence: PNG Reference Library License (libpng)  
Copyright: the PNG Reference Library authors

Arrives inside the FFGL submodule, under the SDK's CustomThumbnail sample.

Part of the upstream SDK tree rather than something these plugins call directly — listed because it is present in the checkout.

## Data this project ships

Measurements made by other people and carried inside the product. Each is credited the way its publisher asks, and where a licence requires its attribution to travel with the data, that text is reproduced here.

### Shop74/NoHopeJustFear_44.mov, from Resolume Arena 7's demo media — Shop74, as bundled with Resolume Arena

<https://resolume.com>  
Licence: Demo media shipped with Resolume Arena; used here only to show the effect on real footage  
Copyright: Its authors

One frame, 4 s in (docs/clips/NoHopeJustFear_44-4s.png, eddy's export), is the clip under SW Radial Over in the user guide's two Over pictures.

## Inspirations

What this set out to be. No code, assets or binaries from any of these were used or examined — the debt is to the idea.

### snappiness, "I Built a Camera Lens That Works Like the Human Eye"

https://youtu.be/C0heNYbhG3s. The mechanism: a plate of straight radial slots under a ring of curved cam slots, where light gets through only where the two cross, and turning the ring slides every window in or out along its spoke at once. Watched for the idea only; the plates here are drawn from their equations.

## Standards and published specifications

What the implementation is measured against.

- **Abramowitz & Stegun, Handbook of Mathematical Functions (1964), 4.4.49** — The polynomial for arctan on [0, 1], error at most 2e-8 rad, from which the shader takes each pixel's angle instead of GLSL's atan, whose accuracy GLSL 4.10 does not specify.

## Getting this wrong

If your work is here and the description is inaccurate, the licence is wrong, or you would rather not be listed — open an issue and it will be fixed.
