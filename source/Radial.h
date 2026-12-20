#pragma once

#include "Controls.h"

#include <FFGLSDK.h>

// After FFGLSDK.h, which is where FFUInt32 comes from.
#include "StoatworksAboutParams.h"

namespace radial
{
/**
    The plugin: the source (the light through the stack) and, with `isEffect`,
    the Over effect (the clip through the stack). One class, two registrations;
    see SourcePlugin.cpp and EffectPlugin.cpp.

    Host indices are NOT ParamIds: each plugin declares its own dense list,
    `HostOrder( isEffect )`. The host-facing calls translate; everything inside
    works in ParamIds.

    The only state across frames is each plate's accumulated angle
    (`PlateClock`): the picture is otherwise a function of the controls.
*/
class RadialPlugin : public CFFGLPlugin
{
public:
	explicit RadialPlugin( bool isEffect );
	~RadialPlugin() override;

	FFResult InitGL( const FFGLViewportStruct* viewport ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* input ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int index, float value ) override;
	float GetFloatParameter( unsigned int index ) override;
	char* GetTextParameter( unsigned int index ) override;
	/// The base class's stub fails, and a failed default deletes the instance
	/// -- so without this no real host can load the plugin.
	FFResult SetTextParameter( unsigned int index, const char* value ) override;
	FFResult SetTime( double time ) override;

	bool IsEffect() const
	{
		return isEffect;
	}
	unsigned int ParamCount() const
	{
		return static_cast< unsigned int >( hostOrder.size() );
	}
	/// The host index of a ParamId, or -1 if this plugin does not declare it.
	int HostIndexOf( unsigned int id ) const
	{
		return id < PT_COUNT ? idToHost[ id ] : -1;
	}
	/// Set by ParamId, as the host would through its index.
	void SetById( unsigned int id, float value );
	float GetById( unsigned int id ) const
	{
		return id < PT_COUNT ? params[ id ] : 0.0f;
	}

	/// A plate's angle as this frame drew it, in turns [0, 1).
	double PlateAngle( int plate ) const
	{
		return angles[ plate ];
	}
	/// The aperture as this frame drew it, in pixels.
	double RadiusPx() const
	{
		return radiusPx;
	}
	double CentreXPx() const
	{
		return centrePx[ 0 ];
	}
	double CentreYPx() const
	{
		return centrePx[ 1 ];
	}
	double LastDt() const
	{
		return frameDt;
	}

	//-------------------------------------------------------------------
	// For the harness. Nothing in the plugin's own operation calls these.
	//-------------------------------------------------------------------
	void SetClockScaleForTest( double scale )
	{
		clockScale = scale;
	}
	double ClockScale() const
	{
		return clockScale;
	}
	/// --crossing's negative control: every twist applied with its sign flipped.
	void SetTwistFlipForTest( bool on )
	{
		twistFlipForTest = on;
	}
	/// --area's negative control: every plate's duty drawn at 80%.
	void SetWidthScaleForTest( double scale )
	{
		widthScaleForTest = scale;
	}
	/// --gear's negative control: gears rounded to whole numbers.
	void SetIntegerGearsForTest( bool on )
	{
		integerGearsForTest = on;
	}
	/// --rings' negative control: rings travel inward.
	void SetRingsInwardForTest( bool on )
	{
		ringsInwardForTest = on;
	}
	/// --clock's negative control: elapsed time from the host clock in float.
	void SetFloatClockForTest( bool on )
	{
		floatClockForTest = on;
	}
	/// --resize's negative control: the plates' angles reset on a resize.
	void SetResetOnResizeForTest( bool on )
	{
		resetOnResizeForTest = on;
	}
	/// --over-check's negative control: the clip read mirrored.
	void SetMirrorForTest( bool on )
	{
		mirrorForTest = on;
	}
	/// --alpha's negative control: the source written premultiplied.
	void SetPremultiplyForTest( bool on )
	{
		premultiplyForTest = on;
	}
	/// --rim's negative control: Frame still cut off at the rim.
	void SetKeepRimForTest( bool on )
	{
		keepRimForTest = on;
	}
	/// --morph's negative controls: under Grow the next slot appears at its
	/// full width; under Blend the cross-fade's weights are swapped.
	void SetGrowPopsForTest( bool on )
	{
		growPopsForTest = on;
	}
	void SetBlendSwapForTest( bool on )
	{
		blendSwapForTest = on;
	}

private:
	void UpdateClock();

	const bool isEffect;
	const std::vector< unsigned int >& hostOrder;
	int idToHost[ PT_COUNT ];
	float params[ PT_COUNT ] = {};

	ffglex::FFGLShader apertureShader;
	ffglex::FFGLScreenQuad quad;
	GLuint blankClip = 0;

	//Time. Resolume has sent both seconds and milliseconds (see millpond).
	double hostTime = -1.0, lastRawTime = -1.0, lastWallTime = -1.0, wallStart = -1.0;
	double clockScale = 0.0;
	int secondsVotes = 0, millisVotes = 0;
	double now = 0.0, lastNow = -1.0;
	bool settledJump = false;
	double frameDt   = 0.0;

	PlateClock plateClock;
	double angles[ kPlates ] = {};
	double radiusPx = 0.0, centrePx[ 2 ] = { 0.0, 0.0 };
	int lastWidth = 0, lastHeight = 0;

	bool twistFlipForTest     = false;
	double widthScaleForTest  = 1.0;
	bool integerGearsForTest  = false;
	bool ringsInwardForTest   = false;
	bool floatClockForTest    = false;
	bool resetOnResizeForTest = false;
	bool mirrorForTest        = false;
	bool premultiplyForTest   = false;
	bool keepRimForTest       = false;
	bool growPopsForTest      = false;
	bool blendSwapForTest     = false;
};

} // namespace radial
