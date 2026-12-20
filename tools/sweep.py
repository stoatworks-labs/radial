#!/usr/bin/env python3
"""Render every parameter at both ends of its range, in both plugins, and fail
if any made no difference.

**This is the only thing in the repo that catches a dead control.** A GLSL
uniform whose name does not match the C++ is silently ignored --
`glGetUniformLocation` returns -1 and `glUniform` on -1 is a documented no-op
-- so a slider can be stone dead while everything compiles, links, loads and
renders.

Each control is swept where it can act: a plate that is Off by default is
switched on for its own sweep, a Twist on a shape that has one, a Light Hue
with some saturation. An option parameter reads back 0..1 whatever its count
(the fleet's trap), so options are set here by element index. A control whose
ends differ by less than `--floor` (mean 8-bit difference per channel) is
reported as barely alive: vectrix's lesson, a control can be alive, correct and
still useless.

Every render is 320x180 (CI's raster) and 120 frames at 60 fps: the ring has
turned a sixth of a turn at the default Drive.

Usage::

    tools/sweep.py [--build BUILD_DIR] [--verbose] [--jobs N]
"""

import argparse
import concurrent.futures
import pathlib
import re
import subprocess
import sys
import tempfile
import zlib

REPO = pathlib.Path(__file__).resolve().parent.parent

# name -> (low setting, high setting, context settings, extra flags)
SWEEP = {
    "Size": ("0.3", "0.9", [], []),
    "Rim": ("0", "1", [], []),
    "Bore": ("0", "0.5", [], []),
    "Centre X": ("0.3", "0.7", [], []),
    "Centre Y": ("0.3", "0.7", [], []),
    "Combine": ("0", "2", [], []),
    "Softness": ("0", "0.6", [], []),
    # Step against Grow at a count between two whole numbers (12.5).
    "Slot Morph": ("0", "1", ["Plate 1 Count=0.2447", "Plate 1 Width=0.4"], []),
    "Drive": ("0.2", "0.8", [], []),
    # Not 0.5: half a turn is six whole periods of the default 12-slot cam,
    # and the picture comes back exactly where it was.
    "Drive Position": ("0", "0.04", [], []),
    "Light Hue": ("0", "0.5", ["Light Saturation=1"], []),
    "Light Saturation": ("0", "1", [], []),
    "Brightness": ("0.3", "1", [], []),
    "Plate Shade": ("0", "1", [], []),
    "Backdrop": ("0", "1", [], []),
    "Mix": ("0", "1", [], []),
}
# The plates: every control of every plate, each with that plate switched on
# and given a shape that has the control.
for plate in range(1, 5):
    on = [] if plate <= 2 else [f"Plate {plate} Shape=4"]
    twisted = [f"Plate {plate} Shape=2"]
    SWEEP.update({
        f"Plate {plate} Shape": ("1", "4", [], []),
        f"Plate {plate} Count": ("0.05", "0.5", on, []),
        f"Plate {plate} Width": ("0.2", "0.7", on, []),
        f"Plate {plate} Twist": ("0.3", "0.8", twisted, []),
        f"Plate {plate} Gear": ("0.3", "0.8", on, []),
        f"Plate {plate} Phase": ("0", "0.3", on, []),
        f"Plate {plate} Invert": ("0", "1", on, []),
    })

# Parameters with no pixel to sweep: the About block (a text line and browser
# buttons).
SKIP = {"About", "Project page", "Source on GitHub", "Support the work", "User guide"}


def read_png(path):
    """Enough of PNG for rdtest's own writer: 8-bit RGBA, filter 0 rows."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, width, height, idat = 8, 0, 0, b""
    while pos < len(data):
        length = int.from_bytes(data[pos:pos + 4], "big")
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width = int.from_bytes(body[0:4], "big")
            height = int.from_bytes(body[4:8], "big")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = width * 4
    out = bytearray()
    for y in range(height):
        start = y * (stride + 1)
        out += raw[start + 1:start + 1 + stride]
    return bytes(out)


def difference(a, b):
    if len(a) != len(b):
        return 255.0
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)


def render(rdtest, out, settings, extra, effect):
    args = [str(rdtest), "--out", str(out), "--size", "320x180", "--frames", "120"]
    if effect:
        args.append("--over")
    for setting in settings:
        args += ["--set", setting]
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"rdtest failed: {' '.join(args)}\n{result.stderr.strip()}")
    return read_png(out)


def parameters(rdtest, effect):
    result = subprocess.run([str(rdtest), "--list"] + (["--over"] if effect else []), capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"rdtest --list failed: {result.stderr.strip()}")
    names = []
    for line in result.stdout.splitlines()[1:]:
        parts = re.split(r"\s{2,}", line.strip())
        if len(parts) >= 3 and parts[0].isdigit():
            names.append(parts[1].strip())
    return names


def sweep_one(rdtest, scratch, effect, name, declared):
    low, high, context, extra = SWEEP[name]
    # A context names controls of either plugin; each keeps its own.
    context = [c for c in context if c.split("=")[0] in declared]
    tag = f"{'o' if effect else 's'}{abs(hash(name))}"
    a = scratch / f"{tag}-a.png"
    b = scratch / f"{tag}-b.png"
    before = render(rdtest, a, context + [f"{name}={low}"], extra, effect)
    after = render(rdtest, b, context + [f"{name}={high}"], extra, effect)
    return effect, name, difference(before, after)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=pathlib.Path, default=REPO / "build")
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--floor", type=float, default=0.05,
                        help="mean 8-bit difference below which a control is 'barely alive'")
    args = parser.parse_args()

    build = args.build if args.build.is_absolute() else REPO / args.build
    rdtest = build / "rdtest"
    if not rdtest.exists():
        print(f"{rdtest} not found", file=sys.stderr)
        return 1

    jobs, names = [], {}
    for effect in (False, True):
        declared = parameters(rdtest, effect)
        names[effect] = set(declared)
        unknown = [n for n in declared if n not in SWEEP and n not in SKIP]
        if unknown:
            # A new parameter with no sweep is a hole, not a pass.
            print(f"no sweep defined for: {', '.join(unknown)}", file=sys.stderr)
            return 1
        jobs += [(effect, n) for n in declared if n in SWEEP]
    unused = [n for n in SWEEP if not any(n == j[1] for j in jobs)]
    if unused:
        print(f"the sweep names parameters neither plugin has: {', '.join(unused)}", file=sys.stderr)
        return 1

    dead, weak = [], []
    with tempfile.TemporaryDirectory() as scratch:
        scratch = pathlib.Path(scratch)
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            results = list(pool.map(lambda j: sweep_one(rdtest, scratch, j[0], j[1], names[j[0]]), jobs))
    for effect, name, delta in results:
        who = "SW Radial Over" if effect else "SW Radial"
        if delta == 0.0:
            dead.append(f"{who}: {name}")
            print(f"  DEAD {who:15s} {name:16s} both ends identical")
        elif delta < args.floor:
            weak.append(f"{who}: {name}")
            print(f"  WEAK {who:15s} {name:16s} mean delta {delta:.4f}")
        elif args.verbose:
            print(f"  ok   {who:15s} {name:16s} mean delta {delta:.3f}")

    print(f"{len(results)} parameters swept over both plugins, {len(dead)} dead, {len(weak)} barely alive")
    if dead or weak:
        print("\nA parameter that changes nothing is usually a uniform name that does not match\n"
              "the C++, or a setting nothing reads. Both are silent everywhere else.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
