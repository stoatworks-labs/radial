#include "Shaders.h"

namespace radial::shaders
{
const char* const kVersion = "#version 410 core\n";

//===========================================================================
// The library. No #version, no main.
//===========================================================================
const char* const kCommon = R"(
const float TAU = 6.283185307179586;
const float LN2 = 0.6931471805599453;

//The angle of p in TURNS, in [-1/2, 1/2]. No atan: GLSL 4.10 promises no
//accuracy for the trig built-ins (and Apple's software renderer's sin widened
//radar's beam by 3%). Abramowitz & Stegun 4.4.49 on the first octant, error at
//most 2e-8 radians, then the octant's symmetries, which are exact.
float turnsOf( vec2 p )
{
	vec2 m    = abs( p );
	float big = max( m.x, m.y );
	if( big <= 0.0 )
		return 0.0;
	float z  = min( m.x, m.y ) / big;
	float z2 = z * z;
	float t  = z * ( 1.0 + z2 * ( -0.3333314528 + z2 * ( 0.1999355085 + z2 * ( -0.1420889944
	         + z2 * ( 0.1065626393 + z2 * ( -0.0752896400 + z2 * ( 0.0429096138
	         + z2 * ( -0.0161657367 + z2 * 0.0028662257 ) ) ) ) ) ) ) );
	t = t / TAU;
	if( m.y > m.x )
		t = 0.25 - t;
	if( p.x < 0.0 )
		t = 0.5 - t;
	if( p.y < 0.0 )
		t = -t;
	return t;
}

//The integral of a pulse train of duty w (open on [0, w) of every period)
//from 0 to g: whole periods, then the part of this one.
float pulseIntegral( float g, float w )
{
	float whole = floor( g );
	return whole * w + min( g - whole, w );
}

//The open fraction of a slot field f (slot centres at the integers) over a
//box HalfWidth periods either side: the EXACT box filter of the pulse train
//along the field's gradient. A box many periods wide is the duty to within
//1 / ( 8 HalfWidth ), so past 64 periods it is the duty and no float has to
//hold a floor of a huge number.
float slotCoverage( float f, float halfWidth, float w )
{
	float g = f + 0.5 * w;
	if( halfWidth > 64.0 )
		return w;
	if( halfWidth < 1e-6 )
		return fract( g ) < w ? 1.0 : 0.0;
	return ( pulseIntegral( g + halfWidth, w ) - pulseIntegral( g - halfWidth, w ) ) / ( 2.0 * halfWidth );
}
)";

const char* const kQuadVertex = R"(
layout( location = 0 ) in vec4 vPosition;
layout( location = 1 ) in vec2 vUV;
out vec2 uv;
void main()
{
	gl_Position = vPosition;
	uv          = vUV;
}
)";

//===========================================================================
// The aperture. Shapes: 0 Off, 1 Spokes, 2 Spiral, 3 Log Spiral, 4 Rings.
// Angles are turns, reduced to [0, 1) on the CPU in double. Each field f is in
// slot periods and Grad is |grad f| in periods per pixel, in closed form:
//   Spokes      f = n ( a - A )             |grad f| = n / ( TAU r )
//   Spiral      f = n ( a - A - T rho )     |grad f| = n sqrt( ( 1 / TAU r )^2 + ( T / R )^2 )
//   Log Spiral  f = n ( a - A - T log2 rho) |grad f| = n sqrt( ( 1 / TAU r )^2 + ( T / r ln 2 )^2 )
//   Rings       f = n rho - A               |grad f| = n / R
// with rho = r / R. The two terms of a spiral's gradient are perpendicular
// (one along the circle, one along the radius), so they add in quadrature.
//===========================================================================
const char* const kApertureFragment = R"(
uniform vec2 ViewOrigin;
uniform vec2 Centre;      //pixels, from the raster's bottom-left
uniform float RadiusPx;   //the rim
uniform float BorePx;     //the open hole at the centre
uniform float HalfPx;     //the filter's half-width: half a pixel, plus Softness
uniform int CombineMode;  //0 Intersect, 1 Union, 2 Exclusive
uniform int Shape[ 4 ];
uniform float Slots[ 4 ];
uniform float Width[ 4 ];
uniform float Twist[ 4 ];
uniform float Angle[ 4 ];
uniform int Invert[ 4 ];

uniform int IsEffect;
uniform sampler2D InputTexture;
uniform float Backdrop;
uniform float MixAmount;
uniform vec3 LightColour;
uniform vec3 MetalColour;
uniform float PlateShade;
uniform int MirrorForTest;      //--over-check's negative control
uniform int PremultiplyForTest; //--alpha's negative control

out vec4 FragColour;

float plateCoverage( int i, float r, float a )
{
	float n       = Slots[ i ];
	float rho     = r / RadiusPx;
	float rr      = max( r, 1e-4 );
	float across  = 1.0 / ( TAU * rr );
	float f, grad;
	if( Shape[ i ] == 1 )
	{
		f    = n * ( a - Angle[ i ] );
		grad = n * across;
	}
	else if( Shape[ i ] == 2 )
	{
		float k = Twist[ i ] / RadiusPx;
		f       = n * ( a - Angle[ i ] - Twist[ i ] * rho );
		grad    = n * sqrt( across * across + k * k );
	}
	else if( Shape[ i ] == 3 )
	{
		float k = Twist[ i ] / ( rr * LN2 );
		f       = n * ( a - Angle[ i ] - Twist[ i ] * log2( max( rho, 1e-6 ) ) );
		grad    = n * sqrt( across * across + k * k );
	}
	else
	{
		f    = n * rho - Angle[ i ];
		grad = n / RadiusPx;
	}
	float c = slotCoverage( f, grad * HalfPx, Width[ i ] );
	return Invert[ i ] == 1 ? 1.0 - c : c;
}

void main()
{
	vec2 pix = gl_FragCoord.xy - ViewOrigin;
	vec2 p   = pix - Centre;
	float r  = length( p );
	float a  = turnsOf( p );

	float open = 1.0;
	bool first = true;
	for( int i = 0; i < 4; ++i )
	{
		if( Shape[ i ] == 0 )
			continue;
		float c = plateCoverage( i, r, a );
		if( first )
			open = c;
		else if( CombineMode == 0 )
			open = open * c;
		else if( CombineMode == 1 )
			open = 1.0 - ( 1.0 - open ) * ( 1.0 - c );
		else
			open = open + c - 2.0 * open * c;
		first = false;
	}

	//The bore is cut through every plate; the rim bounds everything. Both are
	//edges of a disc, filtered across the same box as the slots.
	float bore  = clamp( ( BorePx - r ) / ( 2.0 * HalfPx ) + 0.5, 0.0, 1.0 );
	open        = 1.0 - ( 1.0 - open ) * ( 1.0 - bore );
	float disc  = clamp( ( RadiusPx - r ) / ( 2.0 * HalfPx ) + 0.5, 0.0, 1.0 );
	float light = open * disc;

	if( IsEffect == 1 )
	{
		//Premultiplied in, premultiplied out: the clip scaled, colour and
		//alpha alike. texelFetch, so Mix 0 is the clip bit for bit.
		ivec2 at = ivec2( pix );
		if( MirrorForTest == 1 )
			at.x = textureSize( InputTexture, 0 ).x - 1 - at.x;
		vec4 clip = texelFetch( InputTexture, at, 0 );
		float k   = light + ( 1.0 - light ) * Backdrop;
		FragColour = clip * mix( 1.0, k, MixAmount );
	}
	else
	{
		//STRAIGHT alpha: Arena reads an FFGL source's output as straight. The
		//colour is the light's where the light is, the metal's where only the
		//metal is, and the light's where nothing is.
		float metal = ( 1.0 - open ) * disc * PlateShade;
		float alpha = light + metal;
		vec3 rgb    = alpha > 0.0 ? ( light * LightColour + metal * MetalColour ) / alpha : LightColour;
		if( PremultiplyForTest == 1 )
			rgb *= alpha;
		FragColour = vec4( rgb, alpha );
	}
}
)";

std::string Assemble( const char* piece )
{
	return std::string( kVersion ) + kCommon + piece;
}

} // namespace radial::shaders
