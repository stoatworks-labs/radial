/**
    rdtest -- render Radial offline, and measure what the plates are doing.

    It drives the REAL plugin class, through the same ProcessOpenGL a host
    calls, on a synthetic clock, in a headless CGL context. Every check reads
    the picture the shipped shader drew and measures a property out of it --
    an open area, a window's centroid, a ring's radius -- against the closed
    form for the plates' geometry.

        rdtest --out /tmp/radial.png     the source, the defaults
        rdtest --over --out /tmp/o.png   the Over effect on the harness's card
        rdtest --list                    every parameter and its default
        rdtest --pipe [--frames N]       the source's frames, raw RGBA on stdout
        rdtest --over --pipe             raw frames in, raw frames out
        rdtest --film N                  N frames, raw RGBA on stdout
        rdtest --offline                 the checks that need no GL context (CI)

    `--script` is the fleet's cue format: `frame  Parameter Name  value` lines,
    held before the first key and after the last. A STANDARD (0..1) control is
    linear between its keys; an option, a boolean, an event or an integer STEPS.

    RDTEST_RENDERER=software asks for Apple's software renderer by id, on a Mac
    with a GPU: what a GPU-less CI runner falls back to.
*/

#include "Controls.h"
#include "Radial.h"

#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <zlib.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace radial;

namespace
{
uint32_t Pcg( uint32_t v )
{
	const uint32_t state = v * 747796405u + 2891336453u;
	const uint32_t word  = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
	return ( word >> 22u ) ^ word;
}

using Floats = std::vector< float >;
using Bytes  = std::vector< unsigned char >;


//---------------------------------------------------------------------------
// Reporting.
//---------------------------------------------------------------------------
int g_failures = 0;
int g_checks   = 0;

std::string fmt( const char* format, ... )
{
	char buffer[ 4096 ];
	va_list args;
	va_start( args, format );
	std::vsnprintf( buffer, sizeof( buffer ), format, args );
	va_end( args );
	return buffer;
}

void Check( bool condition, const std::string& message )
{
	++g_checks;
	std::printf( "  %s  %s\n", condition ? "ok  " : "FAIL", message.c_str() );
	if( !condition )
		++g_failures;
}

int Verdict()
{
	std::printf( "\n  %s\n", g_failures == 0 ? "PASS" : "FAIL" );
	return g_failures == 0 ? 0 : 1;
}

//---------------------------------------------------------------------------
// PNG. zlib ships with the OS.
//---------------------------------------------------------------------------
void putU32( Bytes& out, uint32_t value )
{
	out.push_back( static_cast< unsigned char >( value >> 24 ) );
	out.push_back( static_cast< unsigned char >( value >> 16 ) );
	out.push_back( static_cast< unsigned char >( value >> 8 ) );
	out.push_back( static_cast< unsigned char >( value ) );
}

void putChunk( Bytes& out, const char* type, const Bytes& data )
{
	putU32( out, static_cast< uint32_t >( data.size() ) );
	const size_t start = out.size();
	out.insert( out.end(), type, type + 4 );
	out.insert( out.end(), data.begin(), data.end() );
	uLong crc = crc32( 0L, Z_NULL, 0 );
	crc       = crc32( crc, out.data() + start, static_cast< uInt >( 4 + data.size() ) );
	putU32( out, static_cast< uint32_t >( crc ) );
}

/// `rgba` is floats, row 0 at the BOTTOM (GL's order); the file is written top
/// row first, which is the only place anything here flips. Written OVER BLACK
/// and opaque: the source's straight alpha is multiplied in (`straight`), the
/// Over's premultiplied output is written as it is.
bool writePng( const std::string& path, int width, int height, const Floats& rgba, bool straight = false )
{
	Bytes raw;
	raw.reserve( static_cast< size_t >( height ) * ( 1 + static_cast< size_t >( width ) * 4 ) );
	for( int y = height - 1; y >= 0; --y )
	{
		raw.push_back( 0 );
		for( int x = 0; x < width; ++x )
			for( int c = 0; c < 4; ++c )
			{
				const float* px = &rgba[ ( static_cast< size_t >( y ) * width + x ) * 4 ];
				const float v   = c == 3 ? 1.0f : ( straight ? px[ c ] * px[ 3 ] : px[ c ] );
				raw.push_back( static_cast< unsigned char >( std::lround( std::clamp( v, 0.0f, 1.0f ) * 255.0f ) ) );
			}
	}
	uLongf compressedSize = compressBound( static_cast< uLong >( raw.size() ) );
	Bytes compressed( compressedSize );
	if( compress2( compressed.data(), &compressedSize, raw.data(), static_cast< uLong >( raw.size() ), 6 ) != Z_OK )
		return false;
	compressed.resize( compressedSize );

	Bytes png = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	Bytes ihdr;
	putU32( ihdr, static_cast< uint32_t >( width ) );
	putU32( ihdr, static_cast< uint32_t >( height ) );
	ihdr.insert( ihdr.end(), { 8, 6, 0, 0, 0 } );
	putChunk( png, "IHDR", ihdr );
	putChunk( png, "IDAT", compressed );
	putChunk( png, "IEND", {} );
	FILE* file = std::fopen( path.c_str(), "wb" );
	if( !file )
		return false;
	const size_t written = std::fwrite( png.data(), 1, png.size(), file );
	std::fclose( file );
	return written == png.size();
}

//---------------------------------------------------------------------------
// The context. RDTEST_RENDERER=software asks for Apple's software renderer
// by id (plotter's recipe, via radar): what a GPU-less runner falls back to.
//---------------------------------------------------------------------------
bool g_software = false;

void Skip( const std::string& message )
{
	std::printf( "  skip  %s\n", message.c_str() );
}

CGLContextObj createContext()
{
	const CGLPixelFormatAttribute accelerated[] = {
		kCGLPFAOpenGLProfile, static_cast< CGLPixelFormatAttribute >( kCGLOGLPVersion_GL4_Core ),
		kCGLPFAAccelerated,
		kCGLPFAColorSize, static_cast< CGLPixelFormatAttribute >( 24 ),
		kCGLPFAAlphaSize, static_cast< CGLPixelFormatAttribute >( 8 ),
		static_cast< CGLPixelFormatAttribute >( 0 )
	};
	const CGLPixelFormatAttribute fallback[] = {
		kCGLPFAOpenGLProfile, static_cast< CGLPixelFormatAttribute >( kCGLOGLPVersion_GL4_Core ),
		kCGLPFAColorSize, static_cast< CGLPixelFormatAttribute >( 24 ),
		kCGLPFAAlphaSize, static_cast< CGLPixelFormatAttribute >( 8 ),
		static_cast< CGLPixelFormatAttribute >( 0 )
	};
	const CGLPixelFormatAttribute generic[] = {
		kCGLPFAOpenGLProfile, static_cast< CGLPixelFormatAttribute >( kCGLOGLPVersion_GL4_Core ),
		kCGLPFARendererID, static_cast< CGLPixelFormatAttribute >( kCGLRendererGenericFloatID ),
		kCGLPFAColorSize, static_cast< CGLPixelFormatAttribute >( 24 ),
		kCGLPFAAlphaSize, static_cast< CGLPixelFormatAttribute >( 8 ),
		static_cast< CGLPixelFormatAttribute >( 0 )
	};

	CGLPixelFormatObj format = nullptr;
	GLint formatCount        = 0;
	const char* renderer     = std::getenv( "RDTEST_RENDERER" );
	if( renderer != nullptr && std::strcmp( renderer, "software" ) == 0 )
	{
		if( CGLChoosePixelFormat( generic, &format, &formatCount ) != kCGLNoError || format == nullptr )
			return nullptr;
		g_software = true;
		std::fprintf( stderr, "rdtest: RDTEST_RENDERER=software, Apple's software renderer\n" );
	}
	else if( CGLChoosePixelFormat( accelerated, &format, &formatCount ) != kCGLNoError || format == nullptr )
	{
		if( CGLChoosePixelFormat( fallback, &format, &formatCount ) != kCGLNoError || format == nullptr )
			return nullptr;
	}
	CGLContextObj context = nullptr;
	const CGLError error  = CGLCreateContext( format, nullptr, &context );
	CGLDestroyPixelFormat( format );
	if( error != kCGLNoError )
		return nullptr;
	CGLSetCurrentContext( context );
	return context;
}

const char* kindName( unsigned int type )
{
	switch( type )
	{
	case FF_TYPE_BOOLEAN: return "bool";
	case FF_TYPE_EVENT: return "event";
	case FF_TYPE_OPTION: return "option";
	case FF_TYPE_BUFFER: return "buffer";
	case FF_TYPE_STANDARD: return "standard";
	case FF_TYPE_TEXT: return "text";
	case FF_TYPE_INTEGER: return "integer";
	default: return "other";
	}
}

/// A control whose value is a choice, a switch, a press or a count: cues
/// STEP between keys for these, and only a standard control ramps.
bool stepsBetweenCues( unsigned int type )
{
	return type == FF_TYPE_OPTION || type == FF_TYPE_BOOLEAN || type == FF_TYPE_EVENT || type == FF_TYPE_INTEGER;
}

//---------------------------------------------------------------------------
// The cue sheet.
//---------------------------------------------------------------------------
using Track = std::vector< std::pair< int, float > >;

std::map< std::string, Track > loadScript( std::istream& in, const std::string& path, std::string& error )
{
	std::map< std::string, Track > tracks;
	std::string line;
	int lineNumber = 0;
	while( std::getline( in, line ) )
	{
		++lineNumber;
		const size_t hash = line.find( '#' );
		if( hash != std::string::npos )
			line.erase( hash );
		std::istringstream words( line );
		int frame = 0;
		if( !( words >> frame ) )
			continue;
		std::vector< std::string > parts;
		std::string word;
		while( words >> word )
			parts.push_back( word );
		if( parts.size() < 2 )
		{
			error = path + ":" + std::to_string( lineNumber ) + ": expected `frame Parameter Name value`";
			return {};
		}
		const float value = std::strtof( parts.back().c_str(), nullptr );
		parts.pop_back();
		std::string name = parts.front();
		for( size_t i = 1; i < parts.size(); ++i )
			name += " " + parts[ i ];
		tracks[ name ].emplace_back( frame, value );
	}
	for( auto& entry : tracks )
		std::stable_sort( entry.second.begin(), entry.second.end(),
		                  []( const std::pair< int, float >& a, const std::pair< int, float >& b ) { return a.first < b.first; } );
	return tracks;
}

/// The value at `frame`: held before the first key and after the last; between
/// two keys linear if `ramp`, otherwise the earlier key's value until the
/// later key's frame.
float valueAt( const Track& track, int frame, bool ramp )
{
	if( track.empty() )
		return 0.0f;
	if( frame <= track.front().first )
		return track.front().second;
	if( frame >= track.back().first )
		return track.back().second;
	for( size_t i = 0; i + 1 < track.size(); ++i )
	{
		const auto& a = track[ i ];
		const auto& b = track[ i + 1 ];
		if( frame >= a.first && frame < b.first )
		{
			if( !ramp )
				return a.second;
			const float t = static_cast< float >( frame - a.first ) / static_cast< float >( b.first - a.first );
			return a.second + ( b.second - a.second ) * t;
		}
	}
	return track.back().second;
}

//---------------------------------------------------------------------------
// Pictures.
//---------------------------------------------------------------------------
double hash01( uint32_t a, uint32_t b = 0 )
{
	return Pcg( a * 2654435761u ^ Pcg( b + 0x9e3779b9u ) ) * ( 1.0 / 4294967296.0 );
}

/// The Over effect's card: a night street -- a dark ground, a lit skyline
/// along the top, bright windows, a ring, a coloured sign (saturated: luma
/// would miss it, the brightest channel does not). Rows bottom first.
Floats buildCard( int width, int height )
{
	Floats card( static_cast< size_t >( width ) * height * 4 );
	const double s = std::min( width, height );
	for( int y = 0; y < height; ++y )
		for( int x = 0; x < width; ++x )
		{
			const double u = ( x + 0.5 - 0.5 * width ) / s, v = ( y + 0.5 - 0.5 * height ) / s;
			double r = 0.04 + 0.03 * ( 0.5 + v ), g = r, b = r * 1.3;
			if( v > 0.22 && v < 0.42 )
			{
				const int block = static_cast< int >( std::floor( ( u + 2.0 ) * 14.0 ) );
				const int row   = static_cast< int >( std::floor( ( v - 0.22 ) * 40.0 ) );
				if( hash01( static_cast< uint32_t >( block * 31 + row ), 3 ) > 0.45 )
					r = g = b = 0.6 + 0.4 * hash01( static_cast< uint32_t >( block ), 4 );
			}
			const double rr = std::sqrt( ( u + 0.4 ) * ( u + 0.4 ) + ( v + 0.15 ) * ( v + 0.15 ) );
			if( std::fabs( rr - 0.14 ) < 0.02 )
				r = g = b = 0.95;
			if( std::fabs( u - 0.35 ) < 0.18 && std::fabs( v + 0.2 ) < 0.07 )
			{
				r = 0.05;
				g = 0.2;
				b = 0.95;
			}
			float* o = &card[ ( static_cast< size_t >( y ) * width + x ) * 4 ];
			o[ 0 ]   = static_cast< float >( r );
			o[ 1 ]   = static_cast< float >( g );
			o[ 2 ]   = static_cast< float >( b );
			o[ 3 ]   = 1.0f;
		}
	return card;
}

GLuint makeTexture( int width, int height, const float* pixels, GLint format = GL_RGBA32F )
{
	GLuint texture = 0;
	glGenTextures( 1, &texture );
	glBindTexture( GL_TEXTURE_2D, texture );
	glTexImage2D( GL_TEXTURE_2D, 0, format, width, height, 0, GL_RGBA, GL_FLOAT, pixels );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	glBindTexture( GL_TEXTURE_2D, 0 );
	return texture;
}

//---------------------------------------------------------------------------
// A rig: the real plugin, a float output framebuffer, a synthetic clock.
//---------------------------------------------------------------------------
struct Rig
{
	RadialPlugin plugin;
	int width = 0, height = 0;
	GLuint sourceTexture = 0, outputTexture = 0, outputFBO = 0;
	int frame          = 0;
	double fps         = 60.0;
	double clockOffset = 0.0;
	/// The host's clock unit: 1 sends seconds, 1000 milliseconds.
	double hostUnit = 1.0;

	ProcessOpenGLStruct process    = {};
	FFGLTextureStruct inputStruct  = {};
	FFGLTextureStruct* inputs[ 1 ] = { nullptr };

	explicit Rig( bool effect = false ) : plugin( effect )
	{
	}

	~Rig()
	{
		plugin.DeInitGL();
		release();
	}

	void release()
	{
		if( outputFBO )
			glDeleteFramebuffers( 1, &outputFBO );
		if( outputTexture )
			glDeleteTextures( 1, &outputTexture );
		if( sourceTexture )
			glDeleteTextures( 1, &sourceTexture );
		outputFBO = outputTexture = sourceTexture = 0;
	}

	bool attach( int w, int h, const Floats* picture )
	{
		width         = w;
		height        = h;
		outputTexture = makeTexture( width, height, nullptr );
		glGenFramebuffers( 1, &outputFBO );
		glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
		glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outputTexture, 0 );
		if( glCheckFramebufferStatus( GL_FRAMEBUFFER ) != GL_FRAMEBUFFER_COMPLETE )
			return false;
		process.HostFBO = outputFBO;
		if( plugin.IsEffect() )
		{
			const Floats card = picture ? *picture : buildCard( width, height );
			sourceTexture     = makeTexture( width, height, card.data() );
			inputStruct.Width = inputStruct.HardwareWidth = static_cast< FFUInt32 >( width );
			inputStruct.Height = inputStruct.HardwareHeight = static_cast< FFUInt32 >( height );
			inputStruct.Handle                              = sourceTexture;
			inputs[ 0 ]                                     = &inputStruct;
			process.numInputTextures                        = 1;
			process.inputTextures                           = inputs;
		}
		return true;
	}

	bool Init( int w, int h, const Floats* picture = nullptr, bool fixClock = true )
	{
		FFGLViewportStruct viewport = {};
		viewport.width              = static_cast< FFUInt32 >( w );
		viewport.height             = static_cast< FFUInt32 >( h );
		if( plugin.InitGL( &viewport ) != FF_SUCCESS )
		{
			std::fprintf( stderr, "InitGL failed -- see ~/Library/Logs/radial\n" );
			return false;
		}
		if( fixClock )
			plugin.SetClockScaleForTest( 1.0 );
		return attach( w, h, picture );
	}

	/// The host's raster changes under a running instance: no InitGL (Arena
	/// calls neither InitGL nor FF_RESIZE on a running clip).
	bool Resize( int w, int h, const Floats* picture = nullptr )
	{
		release();
		return attach( w, h, picture );
	}

	void Upload( const Floats& picture )
	{
		glBindTexture( GL_TEXTURE_2D, sourceTexture );
		glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_FLOAT, picture.data() );
		glBindTexture( GL_TEXTURE_2D, 0 );
	}

	void Set( unsigned int id, float value )
	{
		plugin.SetById( id, value );
	}

	double TimeOf( int f ) const
	{
		return clockOffset + static_cast< double >( f ) / fps;
	}

	bool Render( int frames = 1 )
	{
		for( int i = 0; i < frames; ++i )
		{
			plugin.SetTime( TimeOf( frame ) * hostUnit );
			++frame;
			glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
			glViewport( 0, 0, width, height );
			glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
			glClear( GL_COLOR_BUFFER_BIT );
			if( plugin.ProcessOpenGL( &process ) != FF_SUCCESS )
			{
				std::fprintf( stderr, "ProcessOpenGL failed\n" );
				return false;
			}
		}
		return true;
	}

	Floats Output() const
	{
		Floats pixels( static_cast< size_t >( width ) * height * 4 );
		glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
		glPixelStorei( GL_PACK_ALIGNMENT, 1 );
		glReadPixels( 0, 0, width, height, GL_RGBA, GL_FLOAT, pixels.data() );
		return pixels;
	}
};

//---------------------------------------------------------------------------
// Setting up a stack.
//---------------------------------------------------------------------------
/// Every plate off, the ring still and at 0, nothing soft, no bore, the
/// light plain white, no metal: what is left is the rim, alpha = coverage.
void quiet( Rig& rig )
{
	for( int i = 0; i < kPlates; ++i )
	{
		rig.Set( PlateParam( i, PL_SHAPE ), static_cast< float >( Shape::Off ) );
		rig.Set( PlateParam( i, PL_PHASE ), 0.0f );
		rig.Set( PlateParam( i, PL_INVERT ), 0.0f );
	}
	rig.Set( PT_DRIVE, 0.5f );//exactly still
	rig.Set( PT_DRIVE_POSITION, 0.0f );
	rig.Set( PT_SOFTNESS, 0.0f );
	rig.Set( PT_BORE, 0.0f );
	rig.Set( PT_COMBINE, static_cast< float >( Combine::Intersect ) );
	rig.Set( PT_RIM, static_cast< float >( Rim::Disc ) );
	rig.Set( PT_MORPH, static_cast< float >( Morph::Step ) );
	if( rig.plugin.IsEffect() )
	{
		rig.Set( PT_BACKDROP, 0.0f );
		rig.Set( PT_MIX, 1.0f );
	}
	else
	{
		rig.Set( PT_PLATE_SHADE, 0.0f );
		rig.Set( PT_LIGHT_SAT, 0.0f );
		rig.Set( PT_BRIGHTNESS, 1.0f );
	}
}

/// What a plate's controls REALLY are after the trip through a float 0..1
/// parameter: the expectations use these, never the literals asked for.
struct PlateTruth
{
	double width, twist, gear;
};

PlateTruth plate( Rig& rig, int i, Shape shape, double slots, double width, double twist = 0.0, double gear = 0.0,
                  bool invert = false )
{
	rig.Set( PlateParam( i, PL_SHAPE ), static_cast< float >( shape ) );
	rig.Set( PlateParam( i, PL_SLOTS ), ParamFromSlots( slots ) );
	rig.Set( PlateParam( i, PL_WIDTH ), ParamFromWidth( width ) );
	rig.Set( PlateParam( i, PL_TWIST ), ParamFromTwist( twist ) );
	rig.Set( PlateParam( i, PL_GEAR ), ParamFromGear( gear ) );
	rig.Set( PlateParam( i, PL_INVERT ), invert ? 1.0f : 0.0f );
	return PlateTruth { WidthFromParam( ParamFromWidth( width ) ), TwistFromParam( ParamFromTwist( twist ) ),
		                GearFromParam( ParamFromGear( gear ) ) };
}

//---------------------------------------------------------------------------
// Measuring the picture. Pixel (x, y)'s centre is at ( x + 1/2, y + 1/2 ),
// which is gl_FragCoord's; positions are relative to the plugin's centre and
// radii in units of its R.
//---------------------------------------------------------------------------
struct Moments
{
	double mass = 0.0, rho = 0.0, x = 0.0, y = 0.0;
	int partial = 0;///< pixels the coverage only partly fills
	double MeanRho() const
	{
		return mass > 0.0 ? rho / mass : 0.0;
	}
};

Moments moments( const Rig& rig, const Floats& out, double rhoMin, double rhoMax, int channel = 3 )
{
	Moments m;
	const double R = rig.plugin.RadiusPx(), cx = rig.plugin.CentreXPx(), cy = rig.plugin.CentreYPx();
	for( int y = 0; y < rig.height; ++y )
		for( int x = 0; x < rig.width; ++x )
		{
			const double px = x + 0.5 - cx, py = y + 0.5 - cy;
			const double rho = std::sqrt( px * px + py * py ) / R;
			if( rho < rhoMin || rho > rhoMax )
				continue;
			const double a = out[ ( static_cast< size_t >( y ) * rig.width + x ) * 4 + channel ];
			if( a <= 0.0 )
				continue;
			m.mass += a;
			m.rho += a * rho;
			m.x += a * px;
			m.y += a * py;
			if( a < 0.999 )
				++m.partial;
		}
	return m;
}

double sumChannel( const Floats& out, int channel = 3 )
{
	double s = 0.0;
	for( size_t i = channel; i < out.size(); i += 4 )
		s += out[ i ];
	return s;
}

double maxDifference( const Floats& a, const Floats& b, int channel = -1 )
{
	double worst = 0.0;
	for( size_t i = 0; i < a.size(); ++i )
		if( channel < 0 || static_cast< int >( i % 4 ) == channel )
			worst = std::max( worst, static_cast< double >( std::fabs( a[ i ] - b[ i ] ) ) );
	return worst;
}

//===========================================================================
// The checks.
//
// Each takes a Perturb. With every field at its default the check scores the
// plugin against the closed form; `--negative` sets one field at a time to a
// deliberately wrong MODEL (a test hook in the plugin, so the shipped shader
// draws the wrong thing) and requires the check to FAIL.
//===========================================================================
struct Perturb
{
	bool narrowWidth   = false;///< --area: every duty drawn at 80%
	bool twistFlip     = false;///< --crossing: every twist with its sign flipped
	bool ringsInward   = false;///< --rings: the rings travel inward
	bool integerGears  = false;///< --gear: gears rounded to whole numbers
	bool clockFloat    = false;///< --clock: elapsed time from the host clock in float
	bool lawFloat      = false;///< --clock-law: the plates accumulated in float
	bool overMirrored  = false;///< --over-check: the clip read mirrored
	bool premultiplied = false;///< --alpha: the source written premultiplied
	bool resizeResets  = false;///< --resize: the plates' angles reset on a resize
	bool cuesRamp      = false;///< --cues: every control ramps between keys
	bool keepRim       = false;///< --rim: Frame still cut off at the rim
	bool growPops      = false;///< --morph: Grow's new slot at its full width
	bool blendSwap     = false;///< --morph: Blend's weights swapped
};

using CheckFn = int ( * )( const Perturb& );

/// The rasters every check runs at: the one developed at, and CI's.
struct Raster
{
	int w, h;
};
std::vector< Raster > kRasters = { { 1280, 720 }, { 320, 180 } };

//===========================================================================
// --area: one plate of duty w fills w of the aperture.
//
// Along any circle about the centre an angular plate (Spokes, Spiral, Log
// Spiral) is open on exactly w of the circumference, so it is open on w of
// the disc. Rings are open on w of the disc too: the midpoint rule is exact
// for the area element 2 rho d rho, so the n annuli of width w / n centred on
// k / n hold exactly w of it (the two half-annuli at 0 and 1 included).
//
// The picture samples that at pixel centres, through a box filter that keeps
// each slot's integral. The bound is Koksma's: a coverage that runs through
// n periods round a circle varies by at most 2n there, the circle of radius r
// is sampled about 2 pi r times, so its mean is right to 2n / ( 2 pi r ), and
// over the disc ( weight 2 pi r ) the mean is right to 2n / ( pi R ); the rim
// adds 2 / R (its antialiased pixels, about 2 / R of the disc, each wrong by
// at most its own coverage, as a ratio over the plain disc they cancel to
// first order). Radial (Rings): the same, n periods across R.
//===========================================================================
int runArea( const Perturb& perturb )
{
	std::printf( "\n=== area: one plate of duty w fills w of the aperture, for every shape\n" );
	struct Case
	{
		Shape shape;
		int n;
		double w, twist;
		bool invert;
		const char* what;
	};
	const Case cases[] = {
		{ Shape::Spokes, 12, 0.30, 0.0, false, "Spokes 12 x 0.30" },
		{ Shape::Spiral, 7, 0.45, 1.3, false, "Spiral 7 x 0.45, twist 1.3" },
		{ Shape::LogSpiral, 5, 0.60, -0.8, false, "Log Spiral 5 x 0.60, twist -0.8" },
		{ Shape::Rings, 6, 0.35, 0.0, false, "Rings 6 x 0.35" },
		{ Shape::Spokes, 9, 0.30, 0.0, true, "Spokes 9 x 0.30, inverted (open 0.70)" },
	};
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		quiet( rig );
		rig.plugin.SetWidthScaleForTest( perturb.narrowWidth ? 0.8 : 1.0 );
		if( !rig.Render( 1 ) )
			return 1;
		const double disc = sumChannel( rig.Output() );
		const double R    = rig.plugin.RadiusPx();
		for( const Case& c : cases )
		{
			const PlateTruth truth = plate( rig, 0, c.shape, c.n, c.w, c.twist, 0.0, c.invert );
			if( !rig.Render( 1 ) )
				return 1;
			const double open   = sumChannel( rig.Output() ) / disc;
			const double expect = c.invert ? 1.0 - truth.width : truth.width;
			const double bound  = 2.0 * c.n / ( M_PI * R ) + 2.0 / R;
			Check( std::fabs( open - expect ) <= bound,
			       fmt( "%4dx%-4d %-38s open %.5f of the disc, expect %.5f (off %.1e, bound %.1e at R = %.0f px)", raster.w,
			            raster.h, c.what, open, expect, std::fabs( open - expect ), bound, R ) );
		}
	}
	return Verdict();
}

//===========================================================================
// --rim: Frame takes the rim away and changes nothing else.
//
// With every plate Off the stack is all open, so Frame lights every pixel of
// the raster, corners included, and Disc none past the rim. With plates in,
// Frame and Disc are the same picture inside the rim (the rim's antialiased
// band, R +- 2 px, left out), and outside it the plates carry on: an angular
// plate of duty w is open on w of every whole circle, and the corners, though
// not whole circles, are open on w to within 0.1 at 12 slots.
//===========================================================================
int runRim( const Perturb& perturb )
{
	std::printf( "\n=== rim: Frame fills the raster, and inside the rim it is Disc's picture\n" );
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		rig.plugin.SetKeepRimForTest( perturb.keepRim );
		quiet( rig );
		rig.Set( PT_RIM, static_cast< float >( Rim::Frame ) );
		if( !rig.Render( 1 ) )
			return 1;
		Floats out    = rig.Output();
		double lowest = 1.0;
		for( size_t i = 3; i < out.size(); i += 4 )
			lowest = std::min( lowest, static_cast< double >( out[ i ] ) );
		Check( lowest >= 1.0 - 1e-6, fmt( "%4dx%-4d Frame, every plate Off: the dimmest pixel is %.6f, expect 1", raster.w,
		                                  raster.h, lowest ) );

		const PlateTruth truth = plate( rig, 0, Shape::Spokes, 12, 0.3 );
		plate( rig, 1, Shape::Spiral, 9, 0.5, 1.2, 1.0 );
		rig.Set( PT_DRIVE_POSITION, 0.13f );
		rig.Set( PT_RIM, static_cast< float >( Rim::Frame ) );
		rig.Render( 1 );
		const Floats frameOut = rig.Output();
		rig.Set( PT_RIM, static_cast< float >( Rim::Disc ) );
		rig.Render( 1 );
		const Floats discOut = rig.Output();
		const double R = rig.plugin.RadiusPx(), cx = rig.plugin.CentreXPx(), cy = rig.plugin.CentreYPx();
		double inside = 0.0, outsideDisc = 0.0;
		for( int y = 0; y < raster.h; ++y )
			for( int x = 0; x < raster.w; ++x )
			{
				const double r = std::hypot( x + 0.5 - cx, y + 0.5 - cy );
				const size_t at = ( static_cast< size_t >( y ) * raster.w + x ) * 4 + 3;
				if( r < R - 2.0 )
					inside = std::max( inside, static_cast< double >( std::fabs( frameOut[ at ] - discOut[ at ] ) ) );
				else if( r > R + 2.0 )
					outsideDisc = std::max( outsideDisc, static_cast< double >( discOut[ at ] ) );
			}
		Check( inside <= 1e-6 && outsideDisc <= 1e-6,
		       fmt( "%4dx%-4d two plates: Frame vs Disc inside the rim, worst pixel %.1e; Disc past the rim, brightest %.1e",
		            raster.w, raster.h, inside, outsideDisc ) );

		plate( rig, 1, Shape::Off, 9, 0.5 );
		rig.Set( PT_RIM, static_cast< float >( Rim::Frame ) );
		rig.Render( 1 );
		const Floats spokes = rig.Output();
		double sum = 0.0;
		int count  = 0;
		for( int y = 0; y < raster.h; ++y )
			for( int x = 0; x < raster.w; ++x )
				if( std::hypot( x + 0.5 - cx, y + 0.5 - cy ) > R + 2.0 )
				{
					sum += spokes[ ( static_cast< size_t >( y ) * raster.w + x ) * 4 + 3 ];
					++count;
				}
		const double open = count ? sum / count : 0.0;
		Check( count > 0 && std::fabs( open - truth.width ) <= 0.1,
		       fmt( "%4dx%-4d Frame, Spokes 12 x 0.30: open %.4f of the raster past the rim (%d px), expect %.2f +- 0.1",
		            raster.w, raster.h, open, count, truth.width ) );
	}
	return Verdict();
}

//===========================================================================
// --morph: a count between two whole numbers.
//
//   - Step rounds: 11.7 and 12.3 draw 12's picture exactly.
//   - Grow and Blend at a whole count draw Step's picture (Blend exactly; Grow
//     through a different float path, to a few float ulps of the angle).
//   - Both keep the plate's duty: every period of Grow's train is open on w
//     of itself, the last, part-period one included, and Blend mixes two
//     pictures each open on w. So --area's bound holds at any count.
//   - Both are continuous: a hair past a whole count k, and a hair short of
//     k + 1, each is that whole count's picture. Blend moves by the hair
//     itself; Grow's slots move by at most d / k turns, 2 pi R d / k pixels
//     at the rim, and a box filter a pixel wide moves by no more than its
//     edges do, two to a slot.
//===========================================================================
int runMorph( const Perturb& perturb )
{
	std::printf( "\n=== morph: Step rounds, Grow and Blend keep the duty and arrive at each whole count\n" );
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		rig.plugin.SetGrowPopsForTest( perturb.growPops );
		rig.plugin.SetBlendSwapForTest( perturb.blendSwap );
		quiet( rig );
		auto draw = [ & ]( Morph morph, Shape shape, double n, double w, double twist = 0.0 ) {
			rig.Set( PT_MORPH, static_cast< float >( morph ) );
			const PlateTruth truth = plate( rig, 0, shape, n, w, twist );
			rig.Render( 1 );
			return std::make_pair( rig.Output(), truth );
		};
		const Floats step12 = draw( Morph::Step, Shape::Spokes, 12, 0.3 ).first;
		const double stepLow  = maxDifference( draw( Morph::Step, Shape::Spokes, 11.7, 0.3 ).first, step12, 3 );
		const double stepHigh = maxDifference( draw( Morph::Step, Shape::Spokes, 12.3, 0.3 ).first, step12, 3 );
		const double grow12   = maxDifference( draw( Morph::Grow, Shape::Spokes, 12, 0.3 ).first, step12, 3 );
		const double blend12  = maxDifference( draw( Morph::Blend, Shape::Spokes, 12, 0.3 ).first, step12, 3 );
		//Grow evaluates the same field by another float path. The angle is a
		//float in turns, right to a few of its ulps (2^-24), and a box n / (4 pi r)
		//periods wide turns a shift of the field into 2^-24 x 2 pi r of coverage
		//per ulp at the rim: eight ulps, both paths', is the bound.
		const double floatBound = 8.0 * std::ldexp( 1.0, -24 ) * 2.0 * M_PI * rig.plugin.RadiusPx();
		Check( stepLow == 0.0 && stepHigh == 0.0 && grow12 <= floatBound && blend12 == 0.0,
		       fmt( "%4dx%-4d whole counts: Step 11.7 / 12.3 vs 12 %.1e / %.1e; Grow 12 %.1e (bound %.1e); Blend 12 %.1e",
		            raster.w, raster.h, stepLow, stepHigh, grow12, floatBound, blend12 ) );

		//Duty, through --area's normalisation: the plain disc first.
		quiet( rig );
		rig.Render( 1 );
		const double disc = sumChannel( rig.Output() );
		const double R    = rig.plugin.RadiusPx();
		struct DutyCase
		{
			Shape shape;
			double n, w, twist;
			const char* what;
		};
		const DutyCase duties[] = {
			{ Shape::Spokes, 2.5, 0.30, 0.0, "Spokes 2.5 x 0.30" },
			{ Shape::Spokes, 12.2, 0.30, 0.0, "Spokes 12.2 x 0.30" },
			{ Shape::Spiral, 7.3, 0.45, 1.3, "Spiral 7.3 x 0.45, twist 1.3" },
			{ Shape::LogSpiral, 4.6, 0.60, -0.8, "Log Spiral 4.6 x 0.60, twist -0.8" },
			{ Shape::Rings, 6.4, 0.35, 0.0, "Rings 6.4 x 0.35" },
		};
		for( Morph morph : { Morph::Grow, Morph::Blend } )
			for( const DutyCase& c : duties )
			{
				const auto [ out, truth ] = draw( morph, c.shape, c.n, c.w, c.twist );
				const double open  = sumChannel( out ) / disc;
				const double bound = 2.0 * std::ceil( c.n ) / ( M_PI * R ) + 2.0 / R;
				Check( std::fabs( open - truth.width ) <= bound,
				       fmt( "%4dx%-4d %-5s %-34s open %.5f of the disc, expect %.5f (off %.1e, bound %.1e)", raster.w,
				            raster.h, MorphName( morph ), c.what, open, truth.width, std::fabs( open - truth.width ),
				            bound ) );
			}

		//Continuity at each end of the step from 12 to 13.
		const double hair = 1e-4;
		for( Shape shape : { Shape::Spokes, Shape::Spiral, Shape::Rings } )
		{
			const double twist = shape == Shape::Spiral ? 0.9 : 0.0;
			const Floats at12  = draw( Morph::Step, shape, 12, 0.3, twist ).first;
			const Floats at13  = draw( Morph::Step, shape, 13, 0.3, twist ).first;
			for( Morph morph : { Morph::Grow, Morph::Blend } )
			{
				const double past  = maxDifference( draw( morph, shape, 12 + hair, 0.3, twist ).first, at12, 3 );
				const double short_ = maxDifference( draw( morph, shape, 13 - hair, 0.3, twist ).first, at13, 3 );
				const double bound = morph == Morph::Blend ? 2.0 * hair + 1e-4
				                                           : 2.0 * 2.0 * M_PI * R * hair / 12.0 * ( 1.0 + std::fabs( twist ) ) + 1e-3;
				Check( past <= bound && short_ <= bound,
				       fmt( "%4dx%-4d %-5s %-7s 12 + %.0e vs 12: %.1e; 13 - %.0e vs 13: %.1e (bound %.1e)", raster.w,
				            raster.h, MorphName( morph ), ShapeName( shape ), hair, past, hair, short_, bound ) );
			}
		}
	}
	return Verdict();
}

//===========================================================================
// --crossing: the lens. A spoke (n = 1, at angle 0, fixed) under a spiral cam
// (n = 1, twist T, geared 1 to the ring) at ring position p. In ( angle in
// turns, rho ) the spoke is the strip |a| <= w/2 and the cam the strip
// |a - p - T rho| <= w/2 (mod 1): their crossing is the parallelogram centred
// on a = 0, rho* = ( m - p ) / T for the whole m that puts it inside the rim,
// with rho spread as the sum of two uniforms of width w / |T| -- a triangle,
// variance ( w / T )^2 / 6.
//
// So, out of the picture, measured:
//   - the window's coverage-weighted mean radius. The area element is
//     2 pi R^2 rho, so it is E[ rho^2 ] / E[ rho ] = rho* + ( w / T )^2 / ( 6 rho* )
//     -- to half a pixel, 0.5 / R. The window's own antialiased edges are
//     symmetric about its centre to first order; half a pixel is the bound on
//     what the pixel grid's sampling of a blob can move its centroid.
//   - its angle. The window leans along the cam: with u the angle and v the
//     cam's offset (both uniform on +-w/2), rho = rho* + ( u - v ) / T, so
//     Cov( angle, rho ) = w^2 / ( 12 T ) turns. The Cartesian centroid weights
//     by rho twice (the area element and y = rho sin a), so its angle is
//     2 Cov / rho* = pi w^2 / ( 3 T rho* ) rad (third moments vanish by
//     symmetry) -- to half a pixel at rho*, 0.5 / ( rho* R ) rad.
//   - its area: 2 pi R^2 rho* x w x w / |T|, to a quarter of the partly
//     covered pixels (a product of two edge coverages differs from the
//     covered area of their intersection by at most 1/4 in any pixel).
//===========================================================================
int runCrossing( const Perturb& perturb )
{
	std::printf( "\n=== crossing: spokes under a spiral cam -- the window slides along the spoke as rho* = ( m - p ) / T\n" );
	//The spoke's Phase puts the window in every octant of the angle (the
	//shader reduces to the first octant and reflects: a reflection that is
	//wrong in one octant must move a window).
	struct Case
	{
		double twist, position, spoke;
	};
	const Case cases[] = { { 1.0, 0.3, 0.0 },   { 1.0, 0.5, 0.0 },   { 1.0, 0.7, 0.0 },   { -1.0, 0.35, 0.0 },
		                   { -1.0, 0.65, 0.0 }, { 0.5, 0.6, 0.0 },   { 0.5, 0.75, 0.0 },  { 1.0, 0.1, 0.6 },
		                   { -1.0, 0.7, 0.2 },  { 1.0, 0.1, 0.33 },  { -1.0, 0.9, 0.4 },  { -1.0, 0.9, 0.58 },
		                   { 1.0, 0.3, 0.71 },  { -1.0, 0.2, 0.83 }, { 1.0, 0.45, 0.95 } };
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		quiet( rig );
		rig.plugin.SetTwistFlipForTest( perturb.twistFlip );
		for( const Case& c : cases )
		{
			plate( rig, 0, Shape::Spokes, 1, 0.04 );
			rig.Set( PlateParam( 0, PL_PHASE ), static_cast< float >( c.spoke ) );
			const PlateTruth cam = plate( rig, 1, Shape::Spiral, 1, 0.04, c.twist, 1.0 );
			rig.Set( PT_DRIVE_POSITION, static_cast< float >( c.position ) );
			if( !rig.Render( 1 ) )
				return 1;
			const double R     = rig.plugin.RadiusPx();
			const double p     = DrivePositionFromParam( static_cast< float >( c.position ) ) * cam.gear;
			const double phi   = PhaseFromParam( static_cast< float >( c.spoke ) );
			//The crossing: a = phi on the spoke and phi - p - T rho = m.
			double star = -1.0;
			int found   = 0;
			for( int m = -4; m <= 4; ++m )
			{
				const double rho = ( phi - p - m ) / cam.twist;
				if( rho > 0.0 && rho < 1.0 )
				{
					star = rho;
					++found;
				}
			}
			if( found != 1 || star < 0.15 || star > 0.85 )
			{
				Check( false, fmt( "case T %+.1f p %.2f spoke %.2f has %d crossings, not one well inside the rim", cam.twist,
				                   c.position, c.spoke, found ) );
				continue;
			}
			const double w     = cam.width;
			const double spread = ( w / cam.twist ) * ( w / cam.twist ) / 6.0;
			const double expectRho  = star + spread / star;
			const double expectArea = 2.0 * M_PI * R * R * star * w * w / std::fabs( cam.twist );
			//Off the hub, where every slot converges and the plates fade to
			//their duty.
			const Moments m       = moments( rig, rig.Output(), 0.1, 1.01 );
			const double turned   = std::atan2( m.y, m.x ) - 2.0 * M_PI * phi;
			const double angle    = std::remainder( turned, 2.0 * M_PI );
			const double expectAngle = M_PI * w * w / ( 3.0 * cam.twist * star );
			const double rhoBound = 0.5 / R, angleBound = 0.5 / ( star * R );
			const double areaBound = 0.25 * m.partial;
			Check( std::fabs( m.MeanRho() - expectRho ) <= rhoBound && std::fabs( angle - expectAngle ) <= angleBound
			           && std::fabs( m.mass - expectArea ) <= areaBound,
			       fmt( "%4dx%-4d T %+.1f p %.2f spoke %.2f: rho %.5f, expect %.5f (off %.2f px, bound 0.5); angle %+.5f rad, expect %+.5f (bound "
			            "%.5f); area %.1f px, expect %.1f (bound %.1f)",
			            raster.w, raster.h, cam.twist, c.position, c.spoke, m.MeanRho(), expectRho, std::fabs( m.MeanRho() - expectRho ) * R,
			            angle, expectAngle, angleBound, m.mass, expectArea, areaBound ) );
		}
	}
	return Verdict();
}

//===========================================================================
// --rings: a ring plate turned by t turns moves its rings out by t / n of the
// radius. n = 1, duty w, at position p: one ring centred on rho* = p, open on
// |rho - p| <= w / 2, so its coverage-weighted mean radius is
// rho* + ( w^2 / 12 ) / rho*, to half a pixel. n = 2: the inner ring of two,
// at p / 2, measured inside rho < 1/2.
//===========================================================================
int runRings( const Perturb& perturb )
{
	std::printf( "\n=== rings: rings travel outward 1 / n of the radius per turn\n" );
	struct Case
	{
		int n;
		double position;
	};
	const Case cases[] = { { 1, 0.25 }, { 1, 0.5 }, { 1, 0.8 }, { 2, 0.3 }, { 2, 0.7 } };
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		quiet( rig );
		rig.plugin.SetRingsInwardForTest( perturb.ringsInward );
		for( const Case& c : cases )
		{
			const PlateTruth ring = plate( rig, 0, Shape::Rings, c.n, 0.06, 0.0, 1.0 );
			rig.Set( PT_DRIVE_POSITION, static_cast< float >( c.position ) );
			if( !rig.Render( 1 ) )
				return 1;
			const double R      = rig.plugin.RadiusPx();
			const double turned = DrivePositionFromParam( static_cast< float >( c.position ) ) * ring.gear;
			const double star   = turned / c.n;
			const double width  = ring.width / c.n;
			const double expect = star + width * width / 12.0 / star;
			const Moments m     = moments( rig, rig.Output(), 0.02, c.n == 1 ? 1.01 : 0.5 );
			Check( std::fabs( m.MeanRho() - expect ) <= 0.5 / R,
			       fmt( "%4dx%-4d n %d, turned %.2f: ring at rho %.5f, expect %.5f (off %.2f px, bound 0.5)", raster.w, raster.h,
			            c.n, turned, m.MeanRho(), expect, std::fabs( m.MeanRho() - expect ) * R ) );
		}
	}
	return Verdict();
}

//===========================================================================
// --gear: a plate geared g turns g times the ring. Spokes n = 6, duty 1/2,
// g = 0.75 (not a whole number: a shared, wrapped drive phase would get it
// wrong). One slot period of the plate is 1 / n turn, so after the ring turns
// 1 / ( n g ) the picture is the same, and after half that the slots and the
// bars have swapped: the two pictures add up to the plain disc.
//
// Tolerance: the angle reaches the shader as a float, wrong by at most an
// ulp of 1 (2^-24 turn), the angle the pixel computes by 2e-8 rad (A&S
// 4.4.49) plus a few ulps; the field n ( a - A ) carries that times n, and
// the coverage moves at most 1 / ( 2h ) per period, h = n / ( 4 pi R ) the
// box at the rim (the smallest). So 8 x 2^-24 x n / ( 2h ), with a floor of
// 1e-5 for the clamp and the division.
//===========================================================================
int runGear( const Perturb& perturb )
{
	std::printf( "\n=== gear: a plate geared 0.75 repeats after 1 / ( n g ) turns of the ring and inverts after half that\n" );
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		quiet( rig );
		rig.plugin.SetIntegerGearsForTest( perturb.integerGears );
		if( !rig.Render( 1 ) )
			return 1;
		const Floats disc   = rig.Output();
		const int n         = 6;
		const PlateTruth t  = plate( rig, 0, Shape::Spokes, n, 0.5, 0.0, 0.75 );
		const double R      = rig.plugin.RadiusPx();
		const double h      = n / ( 4.0 * M_PI * R );
		const double bound  = std::max( 1e-5, 8.0 * std::ldexp( 1.0, -24 ) * n / ( 2.0 * h ) );
		const double p0     = 0.1;
		const double period = 1.0 / ( n * t.gear );
		rig.Set( PT_DRIVE_POSITION, static_cast< float >( p0 ) );
		rig.Render( 1 );
		const Floats a = rig.Output();
		rig.Set( PT_DRIVE_POSITION, static_cast< float >( p0 + period ) );
		rig.Render( 1 );
		const Floats b = rig.Output();
		rig.Set( PT_DRIVE_POSITION, static_cast< float >( p0 + 0.5 * period ) );
		rig.Render( 1 );
		const Floats c = rig.Output();
		Floats sum( a.size() );
		for( size_t i = 0; i < a.size(); ++i )
			sum[ i ] = a[ i ] + c[ i ];
		const double repeat = maxDifference( a, b, 3 );
		const double invert = maxDifference( sum, disc, 3 );
		//And the picture DID move in between, or the two above prove nothing.
		const double moved = maxDifference( a, c, 3 );
		Check( repeat <= bound && invert <= bound && moved > 0.5,
		       fmt( "%4dx%-4d after 1/(n g) = %.4f turn: worst pixel %.1e; after half: a + b vs the disc %.1e (bound %.1e); "
		            "and it moved (%.2f)",
		            raster.w, raster.h, period, repeat, invert, bound, moved ) );
	}
	return Verdict();
}

//===========================================================================
// --clock: at Resolume's ~499 million ms (a float resolves 32 ms there) the
// plates turn by Drive x Gear x elapsed, each by its own gear, exactly.
//===========================================================================
int runClock( const Perturb& perturb )
{
	std::printf( "\n=== clock: a host clock at 499,000,000 ms turns each plate by Drive x Gear x elapsed\n" );
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h, nullptr, false ) )
			return 1;
		quiet( rig );
		const PlateTruth spokes = plate( rig, 0, Shape::Spokes, 12, 0.3, 0.0, -0.5 );
		const PlateTruth cam    = plate( rig, 1, Shape::Spiral, 12, 0.3, 0.75, 1.5 );
		rig.plugin.SetFloatClockForTest( perturb.clockFloat );
		rig.hostUnit    = 1000.0;//milliseconds
		rig.clockOffset = 499000.0;
		//The unit vote needs the wall clock to agree: the first frames are
		//paced in real time, as a host would pace them, with the ring still.
		int paced = 0;
		while( rig.plugin.ClockScale() == 0.0 && paced < 60 )
		{
			rig.Render( 1 );
			std::this_thread::sleep_for( std::chrono::microseconds( 16667 ) );
			++paced;
		}
		rig.Render( 2 );
		const bool voted = rig.plugin.ClockScale() == 0.001;
		const double asked = 0.08;
		rig.Set( PT_DRIVE, ParamFromDrive( asked ) );
		const double speed = DriveFromParam( ParamFromDrive( asked ) );
		double worstDt     = 0.0;
		constexpr int kFrames = 600;
		for( int f = 0; f < kFrames; ++f )
		{
			rig.Render( 1 );
			worstDt = std::max( worstDt, std::fabs( rig.plugin.LastDt() - 1.0 / 60.0 ) );
		}
		const double elapsed = kFrames / 60.0;
		double worstAngle    = 0.0;
		for( int i = 0; i < 2; ++i )
		{
			const double gear  = i == 0 ? spokes.gear : cam.gear;
			const double ideal = WrapTurns( gear * speed * elapsed );
			double off         = std::fabs( rig.plugin.PlateAngle( i ) - ideal );
			off                = std::min( off, 1.0 - off );
			worstAngle         = std::max( worstAngle, off );
		}
		const Floats moving = rig.Output();
		//The same angles reached by hand: a still ring turned to Drive x
		//elapsed. The two pictures are the same picture.
		Rig still;
		if( !still.Init( raster.w, raster.h ) )
			return 1;
		quiet( still );
		plate( still, 0, Shape::Spokes, 12, 0.3, 0.0, -0.5 );
		plate( still, 1, Shape::Spiral, 12, 0.3, 0.75, 1.5 );
		still.Set( PT_DRIVE_POSITION, static_cast< float >( speed * elapsed ) );
		still.Render( 1 );
		const double picture = maxDifference( moving, still.Output(), 3 );
		//Double at 4.99e8 ms: an ulp is 6e-8 ms, so a frame's dt is right to
		//1e-10 s, and 600 of them carry at most 600 x 1e-10 x 0.12 turns.
		//The picture: the hand-turned angle is a float parameter (2^-24).
		Check( voted && worstDt <= 1e-9 && worstAngle <= 1e-8 && picture <= 2e-3,
		       fmt( "%4dx%-4d the vote settled on ms (%s, after %d paced frames); every dt within %.1e s of 1/60 (bound 1e-9); "
		            "after %.0f s at %.4f turns/s the plates (gears -0.5, 1.5) are %.1e turn from Drive x Gear x t (bound 1e-8); "
		            "the picture matches the ring turned by hand to %.1e",
		            raster.w, raster.h, voted ? "yes" : "NO", paced, worstDt, elapsed, speed, worstAngle, picture ) );
	}
	return Verdict();
}

//===========================================================================
// --clock-law (no GL): the plates' accumulators over a million frames.
//===========================================================================
int runClockLaw( const Perturb& perturb )
{
	std::printf( "\n=== clock-law: a million frames at 60 fps, four plates at gears 1, 0.75, -2.5, 3.3\n" );
	const double gears[ kPlates ] = { 1.0, 0.75, -2.5, 3.3 };
	const double speed            = 0.37;
	PlateClock clock;
	constexpr int kFrames = 1000000;
	for( int f = 0; f < kFrames; ++f )
	{
		if( perturb.lawFloat )
			clock.AdvanceFloat( gears, speed, 1.0 / 60.0 );
		else
			clock.Advance( gears, speed, 1.0 / 60.0 );
	}
	double worst = 0.0;
	for( int i = 0; i < kPlates; ++i )
	{
		//The closed form, reduced exactly: gear x speed x N / 60 in long double.
		const long double ideal = static_cast< long double >( gears[ i ] ) * speed * kFrames / 60.0L;
		const double wrapped    = static_cast< double >( ideal - std::floor( ideal ) );
		double off              = std::fabs( clock.Accumulated( i ) - wrapped );
		off                     = std::min( off, 1.0 - off );
		worst                   = std::max( worst, off );
	}
	//Each frame adds a double < 1 and reduces it: at most an ulp of 1
	//(2.2e-16) of error each, so 1e6 frames are right to 2.2e-10.
	Check( worst <= 1e-9, fmt( "after %d frames every plate is %.1e turn from gear x speed x t (bound 1e-9)", kFrames, worst ) );
	Check( WrapTurns( -1e-18 ) == 0.0 && WrapTurns( 2.25 ) == 0.25 && WrapTurns( -0.25 ) == 0.75,
	       "WrapTurns keeps [0, 1): -1e-18 -> 0, 2.25 -> 0.25, -0.25 -> 0.75" );
	return Verdict();
}

//===========================================================================
// --over-check: the Over is the clip through the stack.
//   Mix 0: the clip, bit for bit (texelFetch, x 1.0 exactly).
//   Mix 1, Backdrop 0: the clip x the source's coverage (the same shader's
//     arithmetic for both: to 4 float ulps of the clip).
//   Mix 1, Backdrop 1: the clip, to 2 ulps (light + ( 1 - light ) rounds).
//===========================================================================
int runOver( const Perturb& perturb )
{
	std::printf( "\n=== over: the clip through the stack\n" );
	for( const Raster& raster : kRasters )
	{
		Rig over( true ), source;
		if( !over.Init( raster.w, raster.h ) || !source.Init( raster.w, raster.h ) )
			return 1;
		for( Rig* rig : { &over, &source } )
		{
			quiet( *rig );
			plate( *rig, 0, Shape::Spokes, 10, 0.35 );
			plate( *rig, 1, Shape::Spiral, 10, 0.35, 0.8, 1.0 );
			rig->Set( PT_DRIVE_POSITION, 0.3f );
		}
		over.plugin.SetMirrorForTest( perturb.overMirrored );
		const Floats card = buildCard( raster.w, raster.h );
		source.Render( 1 );
		const Floats light = source.Output();
		over.Set( PT_MIX, 0.0f );
		over.Render( 1 );
		const double mix0 = maxDifference( over.Output(), card );
		over.Set( PT_MIX, 1.0f );
		over.Render( 1 );
		Floats expect( card.size() );
		for( size_t i = 0; i < card.size(); ++i )
			expect[ i ] = card[ i ] * light[ i - i % 4 + 3 ];
		const double through = maxDifference( over.Output(), expect );
		over.Set( PT_BACKDROP, 1.0f );
		over.Render( 1 );
		const double backdrop = maxDifference( over.Output(), card );
		Check( mix0 == 0.0 && through <= 4.0 * FLT_EPSILON && backdrop <= 2.0 * FLT_EPSILON,
		       fmt( "%4dx%-4d Mix 0 is the clip (worst %.1e, want 0); the clip x the coverage (worst %.1e, bound %.1e); "
		            "Backdrop 1 is the clip (worst %.1e, bound %.1e)",
		            raster.w, raster.h, mix0, through, 4.0 * FLT_EPSILON, backdrop, 2.0 * FLT_EPSILON ) );
	}
	return Verdict();
}

//===========================================================================
// --alpha: the source is STRAIGHT alpha (Arena reads an FFGL source as
// straight): wherever anything is lit its colour is the light's, however
// little of the pixel is lit, and past the rim nothing is.
//===========================================================================
int runAlpha( const Perturb& perturb )
{
	std::printf( "\n=== alpha: the source is straight alpha -- the light's colour at every coverage, nothing past the rim\n" );
	for( const Raster& raster : kRasters )
	{
		Rig rig;
		if( !rig.Init( raster.w, raster.h ) )
			return 1;
		quiet( rig );
		rig.plugin.SetPremultiplyForTest( perturb.premultiplied );
		plate( rig, 0, Shape::Spokes, 16, 0.3 );
		plate( rig, 1, Shape::LogSpiral, 9, 0.4, 0.6, 1.0 );
		rig.Set( PT_LIGHT_HUE, 0.6f );
		rig.Set( PT_LIGHT_SAT, 0.8f );
		rig.Set( PT_BRIGHTNESS, 0.9f );
		rig.Set( PT_DRIVE_POSITION, 0.2f );
		rig.Render( 1 );
		const Floats out = rig.Output();
		//The light colour, as Radial.cpp computes it: hue 0.6 is 3.6 sixths.
		const double hue    = 6.0 * static_cast< double >( 0.6f );
		const double tri[3] = { std::clamp( std::fabs( hue - 3.0 ) - 1.0, 0.0, 1.0 ), std::clamp( 2.0 - std::fabs( hue - 2.0 ), 0.0, 1.0 ),
			                    std::clamp( 2.0 - std::fabs( hue - 4.0 ), 0.0, 1.0 ) };
		const double sat = 0.8f, bright = 0.9f;
		double worst = 0.0, outside = 0.0;
		int partial  = 0;
		const double R = rig.plugin.RadiusPx(), cx = rig.plugin.CentreXPx(), cy = rig.plugin.CentreYPx();
		for( int y = 0; y < rig.height; ++y )
			for( int x = 0; x < rig.width; ++x )
			{
				const float* p = &out[ ( static_cast< size_t >( y ) * rig.width + x ) * 4 ];
				const double r = std::hypot( x + 0.5 - cx, y + 0.5 - cy );
				if( r > R + 1.0 )
					outside = std::max( outside, static_cast< double >( p[ 3 ] ) );
				if( p[ 3 ] <= 0.0f )
					continue;
				if( p[ 3 ] < 0.999f )
					++partial;
				for( int c = 0; c < 3; ++c )
					worst = std::max( worst, std::fabs( p[ c ] - bright * ( 1.0 + sat * ( tri[ c ] - 1.0 ) ) ) );
			}
		//( light x colour ) / light: two roundings of a float in 0..1.
		Check( worst <= 4.0 * FLT_EPSILON && outside == 0.0 && partial > 100,
		       fmt( "%4dx%-4d over every lit pixel (%d of them partly lit) the colour is the light's to %.1e (bound %.1e); "
		            "past the rim alpha is %.1e (want 0)",
		            raster.w, raster.h, partial, worst, 4.0 * FLT_EPSILON, outside ) );
	}
	return Verdict();
}

//===========================================================================
// --resize: the host's raster changes under a running instance (Arena calls
// neither InitGL nor FF_RESIZE on a running clip). The plates carry on from
// where they were: 120 frames at 1280x720 then 60 at 640x360 is 180 frames
// at 640x360, angle for angle and pixel for pixel.
//===========================================================================
int runResize( const Perturb& perturb )
{
	std::printf( "\n=== resize: the plates keep turning across a change of raster\n" );
	auto setUp = [ & ]( Rig& rig ) {
		quiet( rig );
		plate( rig, 0, Shape::Spokes, 12, 0.3, 0.0, -0.5 );
		plate( rig, 1, Shape::Spiral, 12, 0.3, 0.75, 1.5 );
		rig.Set( PT_DRIVE, ParamFromDrive( 0.3 ) );
		rig.plugin.SetResetOnResizeForTest( perturb.resizeResets );
	};
	Rig moved, fresh;
	if( !moved.Init( 1280, 720 ) || !fresh.Init( 640, 360 ) )
		return 1;
	setUp( moved );
	setUp( fresh );
	moved.Render( 120 );
	moved.Resize( 640, 360 );
	moved.Render( 60 );
	fresh.Render( 180 );
	double worst = 0.0;
	for( int i = 0; i < kPlates; ++i )
		worst = std::max( worst, std::fabs( moved.plugin.PlateAngle( i ) - fresh.plugin.PlateAngle( i ) ) );
	const double picture = maxDifference( moved.Output(), fresh.Output() );
	//The same doubles added in the same order: equal, bit for bit.
	Check( worst == 0.0 && picture == 0.0,
	       fmt( "1280x720 for 120 frames then 640x360 for 60 vs 640x360 for 180: angles differ by %.1e, pixels by %.1e (want 0)",
	            worst, picture ) );
	return Verdict();
}

//===========================================================================
// --cues (no GL): a standard control ramps between keys; an option, a
// boolean, an event or an integer STEPS (holds each key until the next).
//===========================================================================
int runCues( const Perturb& perturb )
{
	std::printf( "\n=== cues: standard controls ramp, choices and counts step\n" );
	std::istringstream sheet( "0 Plate 1 Shape 1\n10 Plate 1 Shape 4\n0 Size 0.2\n10 Size 0.6\n" );
	std::string error;
	const auto tracks = loadScript( sheet, "cues", error );
	RadialPlugin plugin( false );
	bool shapeSteps = false, sizeRamps = false;
	for( unsigned int i = 0; i < plugin.ParamCount(); ++i )
	{
		const std::string name = plugin.GetParamName( i );
		const auto track       = tracks.find( name );
		if( track == tracks.end() )
			continue;
		const bool ramp = perturb.cuesRamp || !stepsBetweenCues( plugin.GetParamType( i ) );
		const float mid = valueAt( track->second, 5, ramp );
		if( name == "Plate 1 Shape" )
			shapeSteps = mid == 1.0f;
		if( name == "Size" )
			sizeRamps = std::fabs( mid - 0.4f ) < 1e-6f;
	}
	Check( error.empty() && shapeSteps && sizeRamps,
	       fmt( "half-way between keys an option holds its first key (%s) and a standard control is half-way (%s)",
	            shapeSteps ? "yes" : "NO", sizeRamps ? "yes" : "NO" ) );
	return Verdict();
}

//===========================================================================
// --names (no GL)
//===========================================================================
int runNames( const Perturb& )
{
	std::printf( "\n=== names: every parameter unique (as Arena addresses them, too) and within FFGL's 16 characters\n" );
	for( bool effect : { false, true } )
	{
		RadialPlugin plugin( effect );
		std::map< std::string, int > seen, address;
		int longNames = 0, dupes = 0, clashes = 0;
		for( unsigned int i = 0; i < plugin.ParamCount(); ++i )
		{
			const std::string name = plugin.GetParamName( i ) ? plugin.GetParamName( i ) : "";
			if( name.size() > 16 )
			{
				std::printf( "    too long: %s\n", name.c_str() );
				++longNames;
			}
			if( seen[ name ]++ > 0 )
				++dupes;
			//Arena's OSC/REST address: lower case, spaces removed.
			std::string key;
			for( char c : name )
				if( c != ' ' )
					key += static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
			if( address[ key ]++ > 0 )
				++clashes;
		}
		const unsigned int aboutFirst = plugin.ParamCount() - stoatworks::about::kParamCount;
		const bool aboutLast          = std::string( plugin.GetParamName( aboutFirst ) ) == "About";
		Check( longNames == 0 && dupes == 0 && clashes == 0 && aboutLast,
		       fmt( "%s: %u parameters, %d too long, %d duplicated, %d clashing addresses; the About block is last (%s)",
		            effect ? "SW Radial Over" : "SW Radial", plugin.ParamCount(), longNames, dupes, clashes, aboutLast ? "yes" : "NO" ) );
	}
	return Verdict();
}

struct NamedParameter
{
	std::string name;
	unsigned int index;
	float value;
	unsigned int type;
};

std::vector< NamedParameter > listParameters( RadialPlugin& plugin )
{
	std::vector< NamedParameter > list;
	for( unsigned int i = 0; i < plugin.ParamCount(); ++i )
	{
		const char* const name = plugin.GetParamName( i );
		list.push_back( NamedParameter { name ? name : "?", i, plugin.GetFloatParameter( i ), plugin.GetParamType( i ) } );
	}
	return list;
}

bool applySetting( RadialPlugin& plugin, const std::string& assignment, std::string& error )
{
	const size_t equals = assignment.find( '=' );
	if( equals == std::string::npos )
	{
		error = "expected Name=Value";
		return false;
	}
	const std::string name  = assignment.substr( 0, equals );
	const std::string value = assignment.substr( equals + 1 );
	for( const NamedParameter& parameter : listParameters( plugin ) )
		if( parameter.name == name )
		{
			//An option by its element's name ("Plate 1 Shape=Rings").
			if( parameter.type == FF_TYPE_OPTION )
				for( unsigned int e = 0; e < 16; ++e )
				{
					const char* element = plugin.GetParamElementName( parameter.index, e );
					if( element != nullptr && value == element )
					{
						plugin.SetFloatParameter( parameter.index, static_cast< float >( e ) );
						return true;
					}
				}
			//Anything else must be wholly a number: strtof( "Rings" ) is 0,
			//silently, and a render that looks deliberate would be wrong
			//(polyhedral's trap).
			char* end     = nullptr;
			const float v = std::strtof( value.c_str(), &end );
			if( value.empty() || end == nullptr || *end != '\0' )
			{
				error = "'" + value + "' is not a number" + ( parameter.type == FF_TYPE_OPTION ? " or one of the option's names" : "" );
				return false;
			}
			plugin.SetFloatParameter( parameter.index, v );
			return true;
		}
	error = "no parameter called '" + name + "' (try --list)";
	return false;
}

struct Cue
{
	Track track;
	bool ramp;
};

/// The cue sheet bound to a plugin's parameters, or an error naming the cue.
bool bindScript( RadialPlugin& plugin, const std::string& path, std::map< unsigned int, Cue >& out, std::string& error )
{
	std::ifstream file( path );
	if( !file )
	{
		error = "cannot open " + path;
		return false;
	}
	const std::map< std::string, Track > tracks = loadScript( file, path, error );
	if( !error.empty() )
		return false;
	const std::vector< NamedParameter > known = listParameters( plugin );
	for( const auto& entry : tracks )
	{
		bool found = false;
		for( const NamedParameter& parameter : known )
			if( parameter.name == entry.first )
			{
				out[ parameter.index ] = Cue { entry.second, !stepsBetweenCues( parameter.type ) };
				found                  = true;
			}
		if( !found )
		{
			error = "script names '" + entry.first + "', which is not a parameter (try --list)";
			return false;
		}
	}
	return true;
}

//===========================================================================
// --pipe and --film. Raw RGBA, top row first, on the synthetic clock.
//===========================================================================
/// `readStdin`: the Over effect's frames come in on stdin, one out per one in,
/// until a partial frame or EOF. Otherwise frames are made -- `count` of them,
/// or, with `count` 0, until the reader hangs up (so that mode only ever ends
/// with exit 1; use a count for a take that can end cleanly).
int runPipe( bool effect, int width, int height, double fps, const std::string& scriptPath, int count, bool readStdin,
             const std::vector< std::string >& settings )
{
	Rig rig( effect );
	rig.fps = fps;
	if( !rig.Init( width, height ) )
		return 1;
	for( const std::string& setting : settings )
	{
		std::string error;
		if( !applySetting( rig.plugin, setting, error ) )
		{
			std::fprintf( stderr, "--set %s: %s\n", setting.c_str(), error.c_str() );
			return 2;
		}
	}
	//A misspelt cue that silently did nothing would film a take that looks
	//deliberate and is wrong: refuse any name that is not a parameter.
	std::map< unsigned int, Cue > automation;
	if( !scriptPath.empty() )
	{
		std::string error;
		if( !bindScript( rig.plugin, scriptPath, automation, error ) )
		{
			std::fprintf( stderr, "%s\n", error.c_str() );
			return 2;
		}
	}

	Bytes in( static_cast< size_t >( width ) * height * 4 );
	Floats picture( in.size() );
	for( int index = 0; readStdin || count <= 0 || index < count; ++index )
	{
		if( readStdin )
		{
			size_t filled = 0;
			while( filled < in.size() )
			{
				const ssize_t got = read( STDIN_FILENO, in.data() + filled, in.size() - filled );
				if( got <= 0 )
					break;
				filled += static_cast< size_t >( got );
			}
			//A partial frame is the end of the stream, never a frame.
			if( filled < in.size() )
			{
				if( filled > 0 )
					std::fprintf( stderr, "partial frame at the end (%zu of %zu bytes): dropped\n", filled, in.size() );
				break;
			}
			for( int y = 0; y < height; ++y )
				for( int x = 0; x < width * 4; ++x )
					picture[ static_cast< size_t >( height - 1 - y ) * width * 4 + x ] = in[ static_cast< size_t >( y ) * width * 4 + x ] / 255.0f;
			if( effect )
				rig.Upload( picture );
		}

		//Through the plugin's own setter, so a cue moves what a slider would.
		for( const auto& cue : automation )
			rig.plugin.SetFloatParameter( cue.first, valueAt( cue.second.track, index, cue.second.ramp ) );
		if( !rig.Render( 1 ) )
			return 1;

		const Floats out = rig.Output();
		Bytes bytes( in.size() );
		for( int y = 0; y < height; ++y )
			for( int x = 0; x < width * 4; ++x )
			{
				//The source is STRAIGHT alpha: written over black, alpha opaque.
				const float* px = &out[ static_cast< size_t >( height - 1 - y ) * width * 4 + ( x - x % 4 ) ];
				const float v   = effect ? px[ x % 4 ] : ( x % 4 == 3 ? 1.0f : px[ x % 4 ] * px[ 3 ] );
				bytes[ static_cast< size_t >( y ) * width * 4 + x ] = static_cast< unsigned char >( std::lround( std::clamp( v, 0.0f, 1.0f ) * 255.0f ) );
			}
		size_t written = 0;
		while( written < bytes.size() )
		{
			const ssize_t put = write( STDOUT_FILENO, bytes.data() + written, bytes.size() - written );
			//The reader has gone (`| head -c 1`, ffmpeg dying). SIGPIPE is
			//ignored in main(), so this is EPIPE and not a silent 141: say so
			//and stop, rather than render on into a closed pipe.
			if( put <= 0 )
			{
				std::fprintf( stderr, "stdout closed at frame %d\n", index );
				return 1;
			}
			written += static_cast< size_t >( put );
		}
	}
	return 0;
}

//===========================================================================
// --bench
//===========================================================================
int runState( const Perturb& )
{
	std::printf( "\n=== state: the GL state the host hands over is the state it gets back\n" );
	for( bool effect : { false, true } )
	{
		Rig rig( effect );
		if( !rig.Init( 320, 180 ) )
			return 1;
		GLuint hostArray = 0, hostBuffer = 0;
		glGenVertexArrays( 1, &hostArray );
		glGenBuffers( 1, &hostBuffer );
		int problems = 0;
		std::string what;
		for( int frame = 0; frame < 3; ++frame )
		{
			glBindFramebuffer( GL_FRAMEBUFFER, rig.outputFBO );
			glViewport( 7, 5, 300, 170 );
			glBindVertexArray( hostArray );
			glBindBuffer( GL_ARRAY_BUFFER, hostBuffer );
			glEnable( GL_BLEND );
			glBlendFuncSeparate( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO );
			glClearColor( 0.2f, 0.3f, 0.4f, 0.5f );
			glEnable( GL_SCISSOR_TEST );
			glScissor( 0, 0, 320, 180 );
			glActiveTexture( GL_TEXTURE0 );
			glUseProgram( 0 );
			rig.plugin.SetTime( frame / 60.0 );
			if( rig.plugin.ProcessOpenGL( &rig.process ) != FF_SUCCESS )
				return 1;
			GLint viewport[ 4 ] = {}, array = 0, buffer = 0, program = 0, unit = 0, fbo = 0, src = 0, dst = 0;
			GLfloat clear[ 4 ]   = {};
			GLboolean mask[ 4 ]  = {};
			glGetIntegerv( GL_VIEWPORT, viewport );
			glGetIntegerv( GL_VERTEX_ARRAY_BINDING, &array );
			glGetIntegerv( GL_ARRAY_BUFFER_BINDING, &buffer );
			glGetIntegerv( GL_CURRENT_PROGRAM, &program );
			glGetIntegerv( GL_ACTIVE_TEXTURE, &unit );
			glGetIntegerv( GL_FRAMEBUFFER_BINDING, &fbo );
			glGetIntegerv( GL_BLEND_SRC_RGB, &src );
			glGetIntegerv( GL_BLEND_DST_RGB, &dst );
			glGetFloatv( GL_COLOR_CLEAR_VALUE, clear );
			glGetBooleanv( GL_COLOR_WRITEMASK, mask );
			auto expect = [ & ]( bool ok, const char* name ) {
				if( !ok )
				{
					++problems;
					what += std::string( " " ) + name;
				}
			};
			expect( viewport[ 0 ] == 7 && viewport[ 1 ] == 5 && viewport[ 2 ] == 300 && viewport[ 3 ] == 170, "viewport" );
			expect( array == static_cast< GLint >( hostArray ), "vertex-array" );
			expect( buffer == static_cast< GLint >( hostBuffer ), "array-buffer" );
			expect( program == 0, "program" );
			expect( unit == GL_TEXTURE0, "active-unit" );
			expect( fbo == static_cast< GLint >( rig.outputFBO ), "framebuffer" );
			expect( glIsEnabled( GL_BLEND ) && src == GL_SRC_ALPHA && dst == GL_ONE_MINUS_SRC_ALPHA, "blend" );
			expect( glIsEnabled( GL_SCISSOR_TEST ), "scissor" );
			expect( clear[ 0 ] == 0.2f && clear[ 1 ] == 0.3f && clear[ 2 ] == 0.4f && clear[ 3 ] == 0.5f, "clear-colour" );
			expect( mask[ 0 ] && mask[ 1 ] && mask[ 2 ] && mask[ 3 ], "colour-mask" );
			for( int u = 0; u < 10; ++u )
			{
				GLint bound = 0;
				glActiveTexture( static_cast< GLenum >( GL_TEXTURE0 + u ) );
				glGetIntegerv( GL_TEXTURE_BINDING_2D, &bound );
				expect( bound == 0, "texture-unit" );
			}
			glActiveTexture( GL_TEXTURE0 );
		}
		glDisable( GL_SCISSOR_TEST );
		glDisable( GL_BLEND );
		glBindVertexArray( 0 );
		glBindBuffer( GL_ARRAY_BUFFER, 0 );
		glDeleteVertexArrays( 1, &hostArray );
		glDeleteBuffers( 1, &hostBuffer );
		Check( problems == 0, fmt( "%s, three frames: viewport, vertex array, array buffer, program, active unit, framebuffer, "
		                           "blend, scissor, clear colour, colour mask, ten texture units (%d wrong:%s)",
		                           effect ? "Over" : "source", problems, what.empty() ? " none" : what.c_str() ) );
	}
	return Verdict();
}

//===========================================================================
// --bench
//===========================================================================
int runBench()
{
	struct Size
	{
		int w, h;
		const char* name;
	};
	const Size sizes[] = { { 1280, 720, "720p" }, { 1920, 1080, "1080p" }, { 3840, 2160, "4K" } };
	std::printf( "\n=== bench: after 60 frames of warm-up, each frame timed with glFinish both sides\n" );
	struct Case
	{
		bool effect;
		bool fourPlates;
		const char* what;
	};
	const Case cases[] = { { false, false, "defaults (2 plates)" }, { true, false, "defaults (2 plates)" },
		                   { false, true, "4 plates, Softness" } };
	for( const Case& c : cases )
		for( const Size& size : sizes )
		{
			Rig rig( c.effect );
			if( !rig.Init( size.w, size.h ) )
				return 1;
			if( c.fourPlates )
			{
				rig.Set( PlateParam( 2, PL_SHAPE ), static_cast< float >( Shape::Rings ) );
				rig.Set( PlateParam( 3, PL_SHAPE ), static_cast< float >( Shape::LogSpiral ) );
				rig.Set( PT_SOFTNESS, 0.3f );
			}
			if( !rig.Render( 60 ) )
				return 1;
			glFinish();
			constexpr int kTimed = 120;
			std::vector< double > times;
			for( int f = 0; f < kTimed; ++f )
			{
				const auto start = std::chrono::steady_clock::now();
				if( !rig.Render( 1 ) )
					return 1;
				glFinish();
				times.push_back( std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - start ).count() );
			}
			double mean = 0.0;
			for( double t : times )
				mean += t / kTimed;
			std::sort( times.begin(), times.end() );
			std::printf( "  %-15s %-22s %-6s median %5.2f ms/frame, mean %5.2f, worst %5.2f  (median %4.1f%% of a 60 fps frame)\n",
			             c.effect ? "SW Radial Over" : "SW Radial", c.what, size.name, times[ kTimed / 2 ], mean, times.back(),
			             100.0 * times[ kTimed / 2 ] / ( 1000.0 / 60.0 ) );
		}
	return 0;
}

struct CheckEntry
{
	const char* flag;
	CheckFn run;
	bool offline;///< needs no GL context
};

const std::vector< CheckEntry >& checks()
{
	static const std::vector< CheckEntry > list = {
		{ "area", runArea, false },   { "crossing", runCrossing, false }, { "rings", runRings, false },
		{ "gear", runGear, false },   { "clock", runClock, false },       { "clock-law", runClockLaw, true },
		{ "over", runOver, false },   { "alpha", runAlpha, false },       { "resize", runResize, false },
		{ "cues", runCues, true },    { "names", runNames, true },        { "state", runState, false },
		{ "rim", runRim, false },     { "morph", runMorph, false },
	};
	return list;
}

bool isOffline( const std::string& flag )
{
	for( const CheckEntry& c : checks() )
		if( flag == c.flag )
			return c.offline;
	return false;
}

//===========================================================================
// --negative
//===========================================================================
int runNegative( bool offlineOnly = false )
{
	struct Case
	{
		const char* name;
		CheckFn check;
		Perturb perturb;
		const char* what;
	};
	std::vector< Case > cases;
	auto add = [ & ]( const char* name, CheckFn fn, const char* what, std::function< void( Perturb& ) > set ) {
		Perturb p;
		set( p );
		cases.push_back( { name, fn, p, what } );
	};
	add( "area", runArea, "every plate's duty drawn at 80%", []( Perturb& p ) { p.narrowWidth = true; } );
	add( "crossing", runCrossing, "every twist applied with its sign flipped", []( Perturb& p ) { p.twistFlip = true; } );
	add( "rings", runRings, "the rings travel inward", []( Perturb& p ) { p.ringsInward = true; } );
	add( "gear", runGear, "gears rounded to whole numbers", []( Perturb& p ) { p.integerGears = true; } );
	add( "clock", runClock, "elapsed time from the host clock in float", []( Perturb& p ) { p.clockFloat = true; } );
	add( "clock-law", runClockLaw, "the plates accumulated in float", []( Perturb& p ) { p.lawFloat = true; } );
	add( "over", runOver, "the clip read mirrored", []( Perturb& p ) { p.overMirrored = true; } );
	add( "alpha", runAlpha, "the source written premultiplied", []( Perturb& p ) { p.premultiplied = true; } );
	add( "resize", runResize, "the plates' angles reset on a resize", []( Perturb& p ) { p.resizeResets = true; } );
	add( "cues", runCues, "every control ramps between keys", []( Perturb& p ) { p.cuesRamp = true; } );
	add( "rim", runRim, "Frame still cut off at the rim", []( Perturb& p ) { p.keepRim = true; } );
	add( "morph", runMorph, "Grow's new slot appears at its full width", []( Perturb& p ) { p.growPops = true; } );
	add( "morph", runMorph, "Blend's cross-fade weights swapped", []( Perturb& p ) { p.blendSwap = true; } );

	if( offlineOnly )
		cases.erase( std::remove_if( cases.begin(), cases.end(), []( const Case& c ) { return !isOffline( c.name ); } ), cases.end() );

	int unfalsifiable = 0;
	for( const Case& c : cases )
	{
		std::printf( "\n=== negative control: %s -- %s\n", c.name, c.what );
		const int before = g_failures;
		g_failures       = 0;
		c.check( c.perturb );
		const int observed = g_failures;
		g_failures         = before;
		if( observed > 0 )
			std::printf( "  ok    %s failed %d check%s, as it must\n", c.name, observed, observed == 1 ? "" : "s" );
		else
		{
			std::printf( "  FAIL  %s PASSED against a wrong model -- it cannot fail, so it is not a check\n", c.name );
			++unfalsifiable;
		}
	}
	std::printf( "\nnegative controls: %zu wrong models, %d of them undetected\n", cases.size(), unfalsifiable );
	std::printf( "\n  %s\n", unfalsifiable == 0 ? "PASS" : "FAIL" );
	return unfalsifiable == 0 ? 0 : 1;
}
} // namespace

//---------------------------------------------------------------------------
int main( int argc, char** argv )
{
	std::string outPath = "/tmp/radial.png";
	std::vector< std::string > settings;
	int width = 1280, height = 720, frames = 120;
	double fps  = 60.0;
	bool effect = false;
	std::string mode, scriptPath, clipPath;
	int filmFrames = -1;
	bool sizeGiven = false, framesGiven = false;

	for( int i = 1; i < argc; ++i )
	{
		const std::string argument = argv[ i ];
		const bool hasNext         = i + 1 < argc;
		if( argument == "--help" || argument == "-h" )
		{
			std::printf( "rdtest -- render Radial offline and measure its plates\n\n"
			             "  --out PATH        render and write a PNG (default /tmp/radial.png)\n"
			             "  --over            the Over effect, on the harness's night-street card\n"
			             "  --clip FILE       (with --over --out) a raw RGBA frame of --size to use as the clip\n"
			             "  --size WxH        render size (default 1280x720)\n"
			             "  --frames N        frames before reading back (default 120: 2 s)\n"
			             "  --fps N           the synthetic clock's rate (default 60)\n"
			             "  --set \"Name=V\"    set a parameter by its display name (options by name or index). Repeatable.\n"
			             "  --list            every parameter and its default\n"
			             "  --pipe            raw RGBA out: the source makes --frames N (0/absent: until the\n"
			             "                    reader hangs up); the Over effect takes frames in on stdin\n"
			             "  --film N          N frames, raw RGBA on stdout (the Over on its card)\n"
			             "  --script PATH     cues for --pipe/--film: 'frame Name value'\n\n"
			             "  checks: --area --crossing --rings --gear --clock --over-check --alpha --resize --state\n"
			             "          no GL: --clock-law --cues --names     --negative   --bench\n"
			             "  --offline         the checks and negative controls that need no GL context (CI)\n" );
			return 0;
		}
		else if( argument == "--out" && hasNext )
			outPath = argv[ ++i ];
		else if( argument == "--set" && hasNext )
			settings.push_back( argv[ ++i ] );
		else if( argument == "--frames" && hasNext )
		{
			frames      = std::atoi( argv[ ++i ] );
			framesGiven = true;
		}
		else if( argument == "--fps" && hasNext )
			fps = std::strtod( argv[ ++i ], nullptr );
		else if( argument == "--over" )
			effect = true;
		else if( argument == "--clip" && hasNext )
			clipPath = argv[ ++i ];
		else if( argument == "--pipe" )
			mode = "pipe";
		else if( argument == "--film" && hasNext )
		{
			mode       = "film";
			filmFrames = std::max( 1, std::atoi( argv[ ++i ] ) );
		}
		else if( argument == "--script" && hasNext )
			scriptPath = argv[ ++i ];
		else if( argument == "--list" )
			mode = "list";
		else if( argument == "--size" && hasNext )
		{
			const std::string value = argv[ ++i ];
			const size_t cross      = value.find( 'x' );
			if( cross != std::string::npos )
			{
				width  = std::atoi( value.substr( 0, cross ).c_str() );
				height = std::atoi( value.substr( cross + 1 ).c_str() );
			}
			sizeGiven = true;
		}
		else if( argument == "--over-check" )
			mode = "over";
		else if( argument.rfind( "--", 0 ) == 0 )
			mode = argument.substr( 2 );
		else
		{
			std::fprintf( stderr, "unknown argument '%s' (try --help)\n", argument.c_str() );
			return 2;
		}
	}
	if( width <= 0 || height <= 0 || !( fps > 0.0 ) )
	{
		std::fprintf( stderr, "--size and --fps must be positive\n" );
		return 2;
	}
	//A check given --size runs at that raster alone (the software pass).
	if( sizeGiven )
		kRasters = { { width, height } };

	if( mode == "list" )
	{
		RadialPlugin plugin( effect );
		std::printf( "%-3s %-18s %-9s %s\n", "id", "name", "kind", "default" );
		for( const NamedParameter& parameter : listParameters( plugin ) )
			std::printf( "%-3u %-18s %-9s %.4f\n", parameter.index, parameter.name.c_str(), kindName( parameter.type ), parameter.value );
		return 0;
	}

	//A reader that hangs up must end --pipe/--film with exit 1 and a message,
	//not SIGPIPE's silent 141: ignored here, the write fails with EPIPE.
	std::signal( SIGPIPE, SIG_IGN );

	if( mode == "offline" )
	{
		int failed = 0;
		for( const CheckEntry& check : checks() )
			if( check.offline )
				failed |= check.run( Perturb {} );
		failed |= runNegative( true );
		std::printf( "\n  offline: the checks that need no GL context. The picture checks were NOT run --\n"
		             "  tools/verify.sh runs them against a real driver, at 320x180 and above, and again on the software renderer.\n"
		             "\n  %s\n", failed == 0 ? "PASS" : "FAIL" );
		return failed == 0 ? 0 : 1;
	}
	for( const CheckEntry& check : checks() )
		if( mode == check.flag && check.offline )
			return check.run( Perturb {} );

	CGLContextObj context = createContext();
	if( context == nullptr )
	{
		std::fprintf( stderr, "could not create an OpenGL 4.1 core context\n" );
		return 1;
	}

	int result = 0;
	bool ran   = false;
	for( const CheckEntry& check : checks() )
		if( mode == check.flag )
		{
			result = check.run( Perturb {} );
			ran    = true;
		}

	if( ran )
		;
	else if( mode == "pipe" )
		result = runPipe( effect, width, height, fps, scriptPath, framesGiven ? frames : 0, effect, settings );
	else if( mode == "film" )
		result = runPipe( effect, width, height, fps, scriptPath, filmFrames, false, settings );
	else if( mode == "negative" )
		result = runNegative();
	else if( mode == "bench" )
		result = runBench();
	else if( !mode.empty() )
	{
		std::fprintf( stderr, "unknown mode --%s (try --help)\n", mode.c_str() );
		result = 2;
	}
	else
	{
		Rig rig( effect );
		rig.fps = fps;
		Floats card;
		if( effect && !clipPath.empty() )
		{
			std::ifstream file( clipPath, std::ios::binary );
			Bytes raw( static_cast< size_t >( width ) * height * 4 );
			if( !file.read( reinterpret_cast< char* >( raw.data() ), static_cast< std::streamsize >( raw.size() ) ) )
			{
				std::fprintf( stderr, "--clip %s: not %dx%d RGBA\n", clipPath.c_str(), width, height );
				return 2;
			}
			card.resize( raw.size() );
			for( int y = 0; y < height; ++y )
				for( int x = 0; x < width * 4; ++x )
					card[ static_cast< size_t >( height - 1 - y ) * width * 4 + x ] = raw[ static_cast< size_t >( y ) * width * 4 + x ] / 255.0f;
		}
		else if( effect )
			card = buildCard( width, height );
		if( !rig.Init( width, height, effect ? &card : nullptr ) )
			result = 1;
		else
		{
			for( const std::string& setting : settings )
			{
				std::string error;
				if( !applySetting( rig.plugin, setting, error ) )
				{
					std::fprintf( stderr, "--set %s: %s\n", setting.c_str(), error.c_str() );
					return 2;
				}
			}
			if( !rig.Render( std::max( frames, 1 ) ) )
				result = 1;
			else if( writePng( outPath, width, height, rig.Output(), !effect ) )
				std::printf( "wrote %s -- %dx%d, %d frames at %g fps (%.2f s)\n", outPath.c_str(), width, height, frames, fps,
				             frames / fps );
			else
				result = 1;
		}
	}

	CGLSetCurrentContext( nullptr );
	CGLDestroyContext( context );
	return result;
}
