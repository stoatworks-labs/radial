#include "Radial.h"

/**
    The effect: the clip through the stack of slotted plates. Where every plate
    is open the clip shows; Backdrop lets some of it through the metal, and Mix
    brings the whole clip back.

    See SourcePlugin.cpp for why this file is listed in its own target.
*/
namespace
{
class RadialEffect : public radial::RadialPlugin
{
public:
	RadialEffect() :
		RadialPlugin( true )
	{
	}
};
} // namespace

static CFFGLPluginInfo PluginInfo(
	PluginFactory< RadialEffect >,// Create method
	"RI02",                       // Plugin unique ID of maximum length 4
	"SW Radial Over",             // Plugin name
	2,                            // API major version number
	1,                            // API minor version number
	0,                            // Plugin major version number
	1,                            // Plugin minor version number
	FF_EFFECT,                    // Plugin type
	"The clip seen through a stack of slotted plates, like the aperture ring of a lens: spokes, spiral cams, log "
	"spirals and rings, each geared to one turning drive ring. The clip shows where every plate is open.",
	"Radial FFGL effect"          // About
);

extern "C" const char* RadialEffectBuildStamp()
{
	return "radial " RADIAL_VERSION " effect, built " __DATE__ " " __TIME__;
}
