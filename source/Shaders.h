#pragma once

#include <string>

/**
    The GLSL, as text.

    `kCommon` is a LIBRARY, not a shader: no #version, no main. The pass is
    assembled as kVersion + kCommon + kApertureFragment, so the harness's checks
    run the text the plugin runs (`rdtest` drives the plugin; it has no shaders
    of its own). Pieces stay under MSVC's ~16 KB literal cap; tools/glslc.sh
    reassembles them for glslc.

    One pass, `aperture`: per pixel, its polar position about the centre; per
    plate, the slot field f (in slot periods), its gradient in closed form, and
    the slot's coverage as the exact box filter of the pulse train across one
    pixel; the plates combined; the bore and the rim; then the light (source,
    straight alpha) or the clip (Over, premultiplied).
*/
namespace radial::shaders
{
extern const char* const kVersion;
extern const char* const kCommon;

extern const char* const kQuadVertex;
extern const char* const kApertureFragment;

/// kVersion + kCommon + the piece.
std::string Assemble( const char* piece );

} // namespace radial::shaders
