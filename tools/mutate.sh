#!/usr/bin/env bash
#
# Mutation testing: change ONE character of the shipped code and require that a
# check fails. A check that still passes against a mutant was not looking at
# the code it claims to cover -- and a harness that compiled its own copy of
# the shaders would pass every GLSL mutant here.
#
# Each mutant is a copy of the tree in a temporary directory (the FFGL SDK is
# symlinked, not copied), built arm64-only, with only the named check run.
#
#     tools/mutate.sh
#
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# file | the exact text | its one-character mutant | the check that must fail | what it is
MUTANTS=(
	"source/Shaders.cpp|g       = a - Angle[ i ] - Twist[ i ] * rho;|g       = a - Angle[ i ] + Twist[ i ] * rho;|--crossing|GLSL: the cam's twist reversed, - -> +"
	"source/Shaders.cpp|return whole * w + min( g - whole, w );|return whole + w + min( g - whole, w );|--area|GLSL: the pulse train's integral counts periods, not open length, * -> +"
	"source/Shaders.cpp|n * g - Angle[ i ] : n * g;|n * g + Angle[ i ] : n * g;|--rings|GLSL: the rings travel inward, - -> +"
	"source/Shaders.cpp|t = 0.25 - t;|t = 0.25 + t;|--crossing|GLSL: the angle's octant reflection broken, - -> +"
	"source/Shaders.cpp|float k   = light + ( 1.0 - light ) * Backdrop;|float k   = light - ( 1.0 - light ) * Backdrop;|--over-check|GLSL: Backdrop takes the clip away, + -> -"
	"source/Shaders.cpp|min( w, p ) : w * p;|min( w, p ) : w + p;|--morph|GLSL: Grow's last slot not scaled to its part-period, * -> +"
	"source/Shaders.cpp|RimMode == 1 && KeepRimForTest|RimMode != 1 && KeepRimForTest|--rim|GLSL: Rim's Disc and Frame swapped, = -> !"
	"source/Controls.h|accumulated[ i ] = WrapTurns( accumulated[ i ] + gear[ i ] * turnsPerSecond * dt );|accumulated[ i ] = WrapTurns( accumulated[ i ] - gear[ i ] * turnsPerSecond * dt );|--clock-law|C++: the plates turn backwards, + -> -"
)

caught=0
for entry in "${MUTANTS[@]}"; do
	IFS='|' read -r file original mutant check what <<<"$entry"
	tree="$WORK/tree"
	rm -rf "$tree"
	mkdir -p "$tree/external"
	cp -R "$REPO/source" "$REPO/tools" "$REPO/cmake" "$REPO/CMakeLists.txt" "$tree/"
	ln -s "$REPO/external/ffgl" "$tree/external/ffgl"

	python3 - "$tree/$file" "$original" "$mutant" <<'PY'
import sys, pathlib
path, original, mutant = pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3]
text = path.read_text()
if text.count(original) != 1:
    sys.exit(f"mutation target found {text.count(original)} times in {path}: '{original}'")
if sum(a != b for a, b in zip(original, mutant)) != 1 or len(original) != len(mutant):
    sys.exit("a mutant must differ by exactly one character")
path.write_text(text.replace(original, mutant))
PY

	printf '\n== mutant: %s\n' "$what"
	cmake -S "$tree" -B "$tree/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 >/dev/null
	cmake --build "$tree/build" --target rdtest -j"$(sysctl -n hw.ncpu)" >/dev/null 2>&1
	if "$tree/build/rdtest" "$check" >"$WORK/log" 2>&1; then
		printf '   FAIL  %s still PASSES -- the check does not cover this code\n' "$check"
	else
		printf '   ok    %s fails against the mutant:\n' "$check"
		grep -E '^  FAIL' "$WORK/log" | head -2 | cut -c1-160 | sed 's/^/        /'
		caught=$(( caught + 1 ))
	fi
done

printf '\nmutants: %d, caught: %d\n' "${#MUTANTS[@]}" "$caught"
[[ "$caught" -eq "${#MUTANTS[@]}" ]]
