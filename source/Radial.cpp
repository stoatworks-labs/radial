#include "Radial.h"

#include "Diag.h"
#include "GLState.h"
#include "Shaders.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

using namespace ffglex;

namespace radial
{
namespace
{
std::string glStringOrUnknown( GLenum name )
{
	const GLubyte* value = glGetString( name );
	return value ? reinterpret_cast< const char* >( value ) : "unknown";
}

double wallSeconds()
{
	using namespace std::chrono;
	static const steady_clock::time_point start = steady_clock::now();
	return duration_cast< duration< double > >( steady_clock::now() - start ).count();
}

constexpr int kClockVotes = 4;
/// Host seconds. A bigger forward step, or any backward one, is a jump -- a
/// clip trigger or a scrub -- and no time passes across it.
constexpr double kMaxFrameDelta = 1.0;

/// The plates' metal, linear light: a dark, slightly cool anodised grey.
constexpr float kMetal[ 3 ] = { 0.16f, 0.165f, 0.18f };

int location( const FFGLShader& shader, const char* name )
{
	return glGetUniformLocation( shader.GetGLID(), name );
}

/// Hue as clamped triangles (no trig), 0..1 round the wheel from red.
void hueToRgb( double hue, double rgb[ 3 ] )
{
	const double h = 6.0 * ( hue - std::floor( hue ) );
	rgb[ 0 ]       = std::clamp( std::fabs( h - 3.0 ) - 1.0, 0.0, 1.0 );
	rgb[ 1 ]       = std::clamp( 2.0 - std::fabs( h - 2.0 ), 0.0, 1.0 );
	rgb[ 2 ]       = std::clamp( 2.0 - std::fabs( h - 4.0 ), 0.0, 1.0 );
}

struct PlateDefaults
{
	Shape shape;
	int slots;
	double width, twist, gear, phase;
};
} // namespace

static_assert( PT_COUNT - PT_ABOUT_TEXT == stoatworks::about::kParamCount,
               "the About run no longer matches StoatworksAbout.h" );

//---------------------------------------------------------------------------
RadialPlugin::RadialPlugin( bool effect ) :
	isEffect( effect ),
	hostOrder( HostOrder( effect ) )
{
	SetMinInputs( isEffect ? 1 : 0 );
	SetMaxInputs( isEffect ? 1 : 0 );
	SetTimeSupported( true );

	std::fill( std::begin( idToHost ), std::end( idToHost ), -1 );
	for( size_t i = 0; i < hostOrder.size(); ++i )
		idToHost[ hostOrder[ i ] ] = static_cast< int >( i );

	//-------------------------------------------------------------------
	// Defaults: the lens. Twelve straight spokes, fixed, under twelve spiral
	// cam slots geared 1:1 to a ring turning slowly, so the crossings -- the
	// windows -- slide in along every spoke. Plates 3 and 4 are Off but ready:
	// switching one on adds travelling rings or a counter-turning log spiral.
	//-------------------------------------------------------------------
	const PlateDefaults plates[ kPlates ] = {
		{ Shape::Spokes, 12, 0.25, 0.0, 0.0, 0.0 },
		{ Shape::Spiral, 12, 0.25, 0.75, 1.0, 0.0 },
		{ Shape::Off, 5, 0.5, 0.0, 0.5, 0.0 },
		{ Shape::Off, 7, 0.4, -1.0, -0.5, 0.0 },
	};
	params[ PT_SIZE ]           = ParamFromSize( 0.9 );
	params[ PT_RIM ]            = static_cast< float >( Rim::Frame );
	params[ PT_BORE ]           = 0.0f;
	params[ PT_CENTRE_X ]       = 0.5f;
	params[ PT_CENTRE_Y ]       = 0.5f;
	params[ PT_COMBINE ]        = static_cast< float >( Combine::Intersect );
	params[ PT_SOFTNESS ]       = 0.0f;
	params[ PT_MORPH ]          = static_cast< float >( Morph::Step );
	params[ PT_DRIVE ]          = ParamFromDrive( 0.08 );
	params[ PT_DRIVE_POSITION ] = 0.0f;
	for( int i = 0; i < kPlates; ++i )
	{
		params[ PlateParam( i, PL_SHAPE ) ]  = static_cast< float >( plates[ i ].shape );
		params[ PlateParam( i, PL_SLOTS ) ]  = ParamFromSlots( plates[ i ].slots );
		params[ PlateParam( i, PL_WIDTH ) ]  = ParamFromWidth( plates[ i ].width );
		params[ PlateParam( i, PL_TWIST ) ]  = ParamFromTwist( plates[ i ].twist );
		params[ PlateParam( i, PL_GEAR ) ]   = ParamFromGear( plates[ i ].gear );
		params[ PlateParam( i, PL_PHASE ) ]  = static_cast< float >( plates[ i ].phase );
		params[ PlateParam( i, PL_INVERT ) ] = 0.0f;
	}
	params[ PT_LIGHT_HUE ]   = 0.1f;
	params[ PT_LIGHT_SAT ]   = 0.0f;
	params[ PT_BRIGHTNESS ]  = 1.0f;
	params[ PT_PLATE_SHADE ] = 0.0f;
	params[ PT_BACKDROP ]    = 0.0f;
	params[ PT_MIX ]         = 1.0f;

	for( unsigned int host = 0; host < hostOrder.size(); ++host )
	{
		const unsigned int id = hostOrder[ host ];
		const char* name      = NameOf( id );
		const bool plate      = id >= PT_PLATE_FIRST && id <= PT_PLATE_LAST;
		const unsigned int field = plate ? ( id - PT_PLATE_FIRST ) % PL_COUNT : PL_COUNT;
		if( id == PT_COMBINE )
		{
			const int count = static_cast< int >( Combine::Count );
			SetOptionParamInfo( host, name, static_cast< unsigned int >( count ), params[ id ] );
			for( int i = 0; i < count; ++i )
				SetParamElementInfo( host, static_cast< unsigned int >( i ), CombineName( static_cast< Combine >( i ) ),
				                     static_cast< float >( i ) );
		}
		else if( field == PL_SHAPE )
		{
			const int count = static_cast< int >( Shape::Count );
			SetOptionParamInfo( host, name, static_cast< unsigned int >( count ), params[ id ] );
			for( int i = 0; i < count; ++i )
				SetParamElementInfo( host, static_cast< unsigned int >( i ), ShapeName( static_cast< Shape >( i ) ),
				                     static_cast< float >( i ) );
		}
		else if( id == PT_RIM )
		{
			const int count = static_cast< int >( Rim::Count );
			SetOptionParamInfo( host, name, static_cast< unsigned int >( count ), params[ id ] );
			for( int i = 0; i < count; ++i )
				SetParamElementInfo( host, static_cast< unsigned int >( i ), RimName( static_cast< Rim >( i ) ),
				                     static_cast< float >( i ) );
		}
		else if( id == PT_MORPH )
		{
			const int count = static_cast< int >( Morph::Count );
			SetOptionParamInfo( host, name, static_cast< unsigned int >( count ), params[ id ] );
			for( int i = 0; i < count; ++i )
				SetParamElementInfo( host, static_cast< unsigned int >( i ), MorphName( static_cast< Morph >( i ) ),
				                     static_cast< float >( i ) );
		}
		else if( field == PL_INVERT )
			SetParamInfo( host, name, FF_TYPE_BOOLEAN, params[ id ] > 0.5f );
		else if( id == PT_ABOUT_TEXT )
			SetParamInfo( host, "About", FF_TYPE_TEXT, stoatworks::about::defaultText() );
		else if( id > PT_ABOUT_TEXT )
			SetParamInfo( host, stoatworks::about::buttons()[ id - PT_ABOUT_TEXT - 1 ].label, FF_TYPE_EVENT, false );
		else
			SetParamInfo( host, name, FF_TYPE_STANDARD, params[ id ] );
		SetParamGroup( host, GroupOf( id ) );
	}
}

RadialPlugin::~RadialPlugin() = default;

//---------------------------------------------------------------------------
FFResult RadialPlugin::InitGL( const FFGLViewportStruct* vp )
{
	diag::init();
	diag::info( std::string( "GL vendor=" ) + glStringOrUnknown( GL_VENDOR ) + " renderer="
	            + glStringOrUnknown( GL_RENDERER ) + " version=" + glStringOrUnknown( GL_VERSION ) );

	const std::string quadVertex = std::string( shaders::kVersion ) + shaders::kQuadVertex;
	const std::string fragment   = shaders::Assemble( shaders::kApertureFragment );
	if( !apertureShader.Compile( quadVertex.c_str(), fragment.c_str() ) )
	{
		diag::error( "the aperture shader failed to compile - the plugin will do nothing" );
		FFGLLog::LogToHost( "Radial: shader failed to compile" );
		DeInitGL();
		return FF_FAIL;
	}
	if( !quad.Initialise() )
	{
		diag::error( "quad geometry failed to initialise" );
		DeInitGL();
		return FF_FAIL;
	}

	//A sampler bound to texture 0 is "unloadable" to Apple's GL (boreal's
	//trap): the source has no clip, so its sampler gets this.
	glGenTextures( 1, &blankClip );
	glBindTexture( GL_TEXTURE_2D, blankClip );
	const unsigned char black[ 4 ] = { 0, 0, 0, 0 };
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
	glBindTexture( GL_TEXTURE_2D, 0 );

	diag::info( isEffect ? "initialised (Over)" : "initialised (source)" );
	return CFFGLPlugin::InitGL( vp );
}

//---------------------------------------------------------------------------
void RadialPlugin::UpdateClock()
{
	const double wallNow = wallSeconds();
	if( wallStart < 0.0 )
		wallStart = wallNow;
	const double raw = hostTime;

	//Resolume has been seen sending seconds and milliseconds through SetTime:
	//vote on the unit against the wall clock (rosette's code, via conway).
	if( clockScale == 0.0 && raw >= 0.0 && lastRawTime >= 0.0 && lastWallTime >= 0.0 )
	{
		const double hostDelta = raw - lastRawTime;
		const double wallDelta = wallNow - lastWallTime;
		if( hostDelta > 0.0 && wallDelta >= 0.0005 )
		{
			const double ratio = hostDelta / wallDelta;
			if( ratio > 0.1 && ratio < 10.0 )
				++secondsVotes;
			else if( ratio > 100.0 && ratio < 10000.0 )
				++millisVotes;
			if( secondsVotes >= kClockVotes || millisVotes >= kClockVotes )
			{
				clockScale  = millisVotes > secondsVotes ? 0.001 : 1.0;
				settledJump = true;
			}
		}
	}
	if( raw >= 0.0 )
		lastRawTime = raw;
	lastWallTime = wallNow;
	now          = ( raw >= 0.0 && clockScale != 0.0 ) ? raw * clockScale : wallNow - wallStart;
}

//---------------------------------------------------------------------------
FFResult RadialPlugin::ProcessOpenGL( ProcessOpenGLStruct* pgl )
{
	if( pgl == nullptr )
		return FF_FAIL;
	const FFGLTextureStruct* input = nullptr;
	if( isEffect )
	{
		if( pgl->numInputTextures < 1 || pgl->inputTextures[ 0 ] == nullptr )
			return FF_FAIL;
		input = pgl->inputTextures[ 0 ];
	}

	ScopedGLState restore;
	const GLint* hostViewport = restore.saved.viewport;
	const int width           = input ? static_cast< int >( input->Width ) : hostViewport[ 2 ];
	const int height          = input ? static_cast< int >( input->Height ) : hostViewport[ 3 ];
	if( width <= 0 || height <= 0 )
		return FF_FAIL;
	glDisable( GL_BLEND );

	//-------------------------------------------------------------------
	// Time: the host's, as real elapsed seconds, frame to frame, in double.
	// A backwards or large step is a jump, and no time passes across it.
	//-------------------------------------------------------------------
	UpdateClock();
	if( settledJump )
	{
		lastNow     = -1.0;
		settledJump = false;
	}
	double dt = 0.0;
	if( lastNow >= 0.0 )
	{
		const double stepTime = floatClockForTest
		                            ? static_cast< double >( static_cast< float >( now ) - static_cast< float >( lastNow ) )
		                            : now - lastNow;
		if( stepTime >= 0.0 && stepTime <= kMaxFrameDelta )
			dt = stepTime;
	}
	lastNow = now;
	frameDt = dt;

	if( resetOnResizeForTest && lastWidth != 0 && ( width != lastWidth || height != lastHeight ) )
		plateClock.Reset();
	lastWidth  = width;
	lastHeight = height;

	//-------------------------------------------------------------------
	// The plates' angles: each its own accumulator (Controls.h), plus the
	// ring's manual position through the plate's gear, plus its phase.
	//-------------------------------------------------------------------
	double gears[ kPlates ];
	for( int i = 0; i < kPlates; ++i )
	{
		gears[ i ] = GearFromParam( params[ PlateParam( i, PL_GEAR ) ] );
		if( integerGearsForTest )
			gears[ i ] = std::round( gears[ i ] );
	}
	plateClock.Advance( gears, DriveFromParam( params[ PT_DRIVE ] ), dt );
	const double position = DrivePositionFromParam( params[ PT_DRIVE_POSITION ] );

	const int morph = OptionIndex( params[ PT_MORPH ], static_cast< int >( Morph::Count ) );
	int shape[ kPlates ], invert[ kPlates ];
	float slots[ kPlates ], widths[ kPlates ], twist[ kPlates ], angle[ kPlates ];
	for( int i = 0; i < kPlates; ++i )
	{
		shape[ i ]  = OptionIndex( params[ PlateParam( i, PL_SHAPE ) ], static_cast< int >( Shape::Count ) );
		invert[ i ] = params[ PlateParam( i, PL_INVERT ) ] > 0.5f ? 1 : 0;
		//Step is v0.1.0's whole count. Grow and Blend take the count as it is;
		//a whole number draws the same picture in all three.
		const double count = SlotsFromParam( params[ PlateParam( i, PL_SLOTS ) ] );
		slots[ i ]         = static_cast< float >( morph == static_cast< int >( Morph::Step ) ? std::round( count ) : count );
		widths[ i ] = static_cast< float >( WidthFromParam( params[ PlateParam( i, PL_WIDTH ) ] ) * widthScaleForTest );
		twist[ i ]  = static_cast< float >( TwistFromParam( params[ PlateParam( i, PL_TWIST ) ] ) * ( twistFlipForTest ? -1.0 : 1.0 ) );
		angles[ i ] = WrapTurns( plateClock.Accumulated( i ) + gears[ i ] * position
		                         + PhaseFromParam( params[ PlateParam( i, PL_PHASE ) ] ) );
		if( ringsInwardForTest && shape[ i ] == static_cast< int >( Shape::Rings ) )
			angles[ i ] = WrapTurns( -angles[ i ] );
		angle[ i ] = static_cast< float >( angles[ i ] );
	}

	const double halfShort = 0.5 * std::min( width, height );
	radiusPx               = SizeFromParam( params[ PT_SIZE ] ) * halfShort;
	centrePx[ 0 ]          = 0.5 * width * ( 1.0 + CentreFromParam( params[ PT_CENTRE_X ] ) );
	centrePx[ 1 ]          = 0.5 * height * ( 1.0 + CentreFromParam( params[ PT_CENTRE_Y ] ) );
	const double borePx    = BoreFromParam( params[ PT_BORE ] ) * radiusPx;
	const double halfPx    = 0.5 + SoftnessFromParam( params[ PT_SOFTNESS ] );

	double light[ 3 ];
	hueToRgb( params[ PT_LIGHT_HUE ], light );
	const double sat        = std::clamp( static_cast< double >( params[ PT_LIGHT_SAT ] ), 0.0, 1.0 );
	const double brightness = std::clamp( static_cast< double >( params[ PT_BRIGHTNESS ] ), 0.0, 1.0 );
	for( double& c : light )
		c = brightness * ( 1.0 + sat * ( c - 1.0 ) );

	//-------------------------------------------------------------------
	// One pass into the host's framebuffer.
	//-------------------------------------------------------------------
	glViewport( hostViewport[ 0 ], hostViewport[ 1 ], hostViewport[ 2 ], hostViewport[ 3 ] );
	ScopedShaderBinding shader( apertureShader.GetGLID() );
	glActiveTexture( GL_TEXTURE0 );
	glBindTexture( GL_TEXTURE_2D, input ? input->Handle : blankClip );
	apertureShader.Set( "InputTexture", 0 );
	apertureShader.Set( "ViewOrigin", static_cast< float >( hostViewport[ 0 ] ), static_cast< float >( hostViewport[ 1 ] ) );
	apertureShader.Set( "Centre", static_cast< float >( centrePx[ 0 ] ), static_cast< float >( centrePx[ 1 ] ) );
	apertureShader.Set( "RadiusPx", static_cast< float >( radiusPx ) );
	apertureShader.Set( "BorePx", static_cast< float >( borePx ) );
	apertureShader.Set( "HalfPx", static_cast< float >( halfPx ) );
	apertureShader.Set( "CombineMode", OptionIndex( params[ PT_COMBINE ], static_cast< int >( Combine::Count ) ) );
	apertureShader.Set( "RimMode", OptionIndex( params[ PT_RIM ], static_cast< int >( Rim::Count ) ) );
	apertureShader.Set( "MorphMode", morph );
	apertureShader.Set( "KeepRimForTest", keepRimForTest ? 1 : 0 );
	apertureShader.Set( "GrowPopsForTest", growPopsForTest ? 1 : 0 );
	apertureShader.Set( "BlendSwapForTest", blendSwapForTest ? 1 : 0 );
	glUniform1iv( location( apertureShader, "Shape" ), kPlates, shape );
	glUniform1fv( location( apertureShader, "Slots" ), kPlates, slots );
	glUniform1fv( location( apertureShader, "Width" ), kPlates, widths );
	glUniform1fv( location( apertureShader, "Twist" ), kPlates, twist );
	glUniform1fv( location( apertureShader, "Angle" ), kPlates, angle );
	glUniform1iv( location( apertureShader, "Invert" ), kPlates, invert );
	apertureShader.Set( "IsEffect", isEffect ? 1 : 0 );
	apertureShader.Set( "Backdrop", isEffect ? std::clamp( params[ PT_BACKDROP ], 0.0f, 1.0f ) : 0.0f );
	apertureShader.Set( "MixAmount", isEffect ? std::clamp( params[ PT_MIX ], 0.0f, 1.0f ) : 1.0f );
	apertureShader.Set( "LightColour", static_cast< float >( light[ 0 ] ), static_cast< float >( light[ 1 ] ),
	                    static_cast< float >( light[ 2 ] ) );
	apertureShader.Set( "MetalColour", kMetal[ 0 ], kMetal[ 1 ], kMetal[ 2 ] );
	apertureShader.Set( "PlateShade", isEffect ? 0.0f : std::clamp( params[ PT_PLATE_SHADE ], 0.0f, 1.0f ) );
	apertureShader.Set( "MirrorForTest", mirrorForTest ? 1 : 0 );
	apertureShader.Set( "PremultiplyForTest", premultiplyForTest ? 1 : 0 );
	quad.Draw();
	glBindTexture( GL_TEXTURE_2D, 0 );
	return FF_SUCCESS;
}

//---------------------------------------------------------------------------
FFResult RadialPlugin::DeInitGL()
{
	apertureShader.FreeGLResources();
	quad.Release();
	if( blankClip )
	{
		glDeleteTextures( 1, &blankClip );
		blankClip = 0;
	}
	return FF_SUCCESS;
}

FFResult RadialPlugin::SetTime( double time )
{
	hostTime = time;
	return FF_SUCCESS;
}

char* RadialPlugin::GetTextParameter( unsigned int index )
{
	if( index < hostOrder.size() && hostOrder[ index ] == PT_ABOUT_TEXT )
	{
		static const std::string text = stoatworks::about::textParam( 0 );
		return const_cast< char* >( text.c_str() );
	}
	return CFFGLPlugin::GetTextParameter( index );
}

FFResult RadialPlugin::SetTextParameter( unsigned int index, const char* value )
{
	if( index < hostOrder.size() && hostOrder[ index ] == PT_ABOUT_TEXT )
		return FF_SUCCESS;
	return CFFGLPlugin::SetTextParameter( index, value );
}

FFResult RadialPlugin::SetFloatParameter( unsigned int index, float value )
{
	if( index >= hostOrder.size() )
		return FF_FAIL;
	const unsigned int id = hostOrder[ index ];
	if( id >= PT_ABOUT_TEXT )
		return stoatworks::about::handleParam( id - PT_ABOUT_TEXT, value ) ? FF_SUCCESS : FF_FAIL;
	params[ id ] = value;
	return FF_SUCCESS;
}

float RadialPlugin::GetFloatParameter( unsigned int index )
{
	return index < hostOrder.size() ? params[ hostOrder[ index ] ] : 0.0f;
}

void RadialPlugin::SetById( unsigned int id, float value )
{
	const int host = HostIndexOf( id );
	if( host >= 0 )
		SetFloatParameter( static_cast< unsigned int >( host ), value );
}

} // namespace radial
