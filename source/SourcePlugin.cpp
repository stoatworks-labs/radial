#include "Radial.h"

/**
    The source: light through the stack of slotted plates.

    Listed directly in the RadialSource target, not in radial_core: both
    plugins share the class and not the `CFFGLPluginInfo` below, and putting
    either registration in the shared library would register both plugins into
    both bundles. The core is an OBJECT library because this registers itself
    from a file-scope constructor nothing references (see CMakeLists.txt).

    `SW Radial` is nine characters; the FFGL name field is char[ 16 ] and not
    null-terminated. `oxbow probe` reads it back the way a host does.
*/
namespace
{
class RadialSource : public radial::RadialPlugin
{
public:
	RadialSource() :
		RadialPlugin( false )
	{
	}
};
} // namespace

static CFFGLPluginInfo PluginInfo(
	PluginFactory< RadialSource >,// Create method
	"RI01",                       // Plugin unique ID of maximum length 4
	"SW Radial",                  // Plugin name
	2,                            // API major version number
	1,                            // API minor version number
	0,                            // Plugin major version number
	1,                            // Plugin minor version number
	FF_SOURCE,                    // Plugin type
	"A stack of slotted plates over a light, like the aperture ring of a lens: spokes, spiral cams, log spirals and "
	"rings, each geared to one turning drive ring. Light passes where every plate is open, so the windows slide, "
	"spin and bloom as the plates turn against each other.",
	"Radial FFGL source"          // About
);

extern "C" const char* RadialSourceBuildStamp()
{
	return "radial " RADIAL_VERSION " source, built " __DATE__ " " __TIME__;
}
