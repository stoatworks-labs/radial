#include "Controls.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace radial
{
namespace
{
double clamp01( float v )
{
	return std::clamp( static_cast< double >( v ), 0.0, 1.0 );
}
double linear( float v, double low, double high )
{
	return low + ( high - low ) * clamp01( v );
}
float inverseLinear( double value, double low, double high )
{
	return static_cast< float >( std::clamp( ( value - low ) / ( high - low ), 0.0, 1.0 ) );
}
constexpr double kMaxDrive = 2.0;
constexpr double kSizeLow = 0.05, kSizeHigh = 1.5;
} // namespace

const std::vector< unsigned int >& HostOrder( bool effect )
{
	auto build = []( bool over ) {
		std::vector< unsigned int > order = { PT_SIZE,    PT_RIM,   PT_BORE,  PT_CENTRE_X,       PT_CENTRE_Y,
			                                  PT_COMBINE, PT_SOFTNESS, PT_MORPH, PT_DRIVE, PT_DRIVE_POSITION };
		for( unsigned int id = PT_PLATE_FIRST; id <= PT_PLATE_LAST; ++id )
			order.push_back( id );
		if( over )
			order.insert( order.end(), { PT_BACKDROP, PT_MIX } );
		else
			order.insert( order.end(), { PT_LIGHT_HUE, PT_LIGHT_SAT, PT_BRIGHTNESS, PT_PLATE_SHADE } );
		for( unsigned int id = PT_ABOUT_TEXT; id < PT_COUNT; ++id )
			order.push_back( id );
		return order;
	};
	static const std::vector< unsigned int > source = build( false ), over = build( true );
	return effect ? over : source;
}

const char* GroupOf( unsigned int id )
{
	static const char* const plates[ kPlates ] = { "Plate 1", "Plate 2", "Plate 3", "Plate 4" };
	if( id <= PT_MORPH )
		return "Aperture";
	if( id <= PT_DRIVE_POSITION )
		return "Drive";
	if( id <= PT_PLATE_LAST )
		return plates[ ( id - PT_PLATE_FIRST ) / PL_COUNT ];
	if( id <= PT_MIX )
		return "Look";
	return "About";
}

const char* NameOf( unsigned int id )
{
	if( id >= PT_PLATE_FIRST && id <= PT_PLATE_LAST )
	{
		//Built once: the host keeps the pointers.
		static const std::vector< std::string > names = [] {
			static const char* const fields[ PL_COUNT ] = { "Shape", "Count", "Width", "Twist", "Gear", "Phase", "Invert" };
			std::vector< std::string > list;
			for( int plate = 0; plate < kPlates; ++plate )
				for( int field = 0; field < PL_COUNT; ++field )
					list.push_back( "Plate " + std::to_string( plate + 1 ) + " " + fields[ field ] );
			return list;
		}();
		return names[ id - PT_PLATE_FIRST ].c_str();
	}
	switch( id )
	{
	case PT_SIZE: return "Size";
	case PT_RIM: return "Rim";
	case PT_MORPH: return "Slot Morph";
	case PT_BORE: return "Bore";
	case PT_CENTRE_X: return "Centre X";
	case PT_CENTRE_Y: return "Centre Y";
	case PT_COMBINE: return "Combine";
	case PT_SOFTNESS: return "Softness";
	case PT_DRIVE: return "Drive";
	case PT_DRIVE_POSITION: return "Drive Position";
	case PT_LIGHT_HUE: return "Light Hue";
	case PT_LIGHT_SAT: return "Light Saturation";
	case PT_BRIGHTNESS: return "Brightness";
	case PT_PLATE_SHADE: return "Plate Shade";
	case PT_BACKDROP: return "Backdrop";
	case PT_MIX: return "Mix";
	default: return "?";
	}
}

const char* ShapeName( Shape shape )
{
	switch( shape )
	{
	case Shape::Off: return "Off";
	case Shape::Spokes: return "Spokes";
	case Shape::Spiral: return "Spiral";
	case Shape::LogSpiral: return "Log Spiral";
	case Shape::Rings: return "Rings";
	default: return "?";
	}
}

const char* CombineName( Combine combine )
{
	switch( combine )
	{
	case Combine::Intersect: return "Intersect";
	case Combine::Union: return "Union";
	case Combine::Exclusive: return "Exclusive";
	default: return "?";
	}
}

const char* RimName( Rim rim )
{
	switch( rim )
	{
	case Rim::Disc: return "Disc";
	case Rim::Frame: return "Frame";
	default: return "?";
	}
}

const char* MorphName( Morph morph )
{
	switch( morph )
	{
	case Morph::Step: return "Step";
	case Morph::Grow: return "Grow";
	case Morph::Blend: return "Blend";
	default: return "?";
	}
}

double SizeFromParam( float v )
{
	return linear( v, kSizeLow, kSizeHigh );
}
float ParamFromSize( double size )
{
	return inverseLinear( size, kSizeLow, kSizeHigh );
}
double BoreFromParam( float v )
{
	return clamp01( v );
}
double CentreFromParam( float v )
{
	return linear( v, -1.0, 1.0 );
}
double SoftnessFromParam( float v )
{
	const double s = clamp01( v );
	return 64.0 * s * s;
}
double DriveFromParam( float v )
{
	const double x = 2.0 * clamp01( v ) - 1.0;
	return std::copysign( kMaxDrive * x * x, x );
}
float ParamFromDrive( double turnsPerSecond )
{
	const double x = std::sqrt( std::min( std::fabs( turnsPerSecond ) / kMaxDrive, 1.0 ) );
	return static_cast< float >( 0.5 + 0.5 * std::copysign( x, turnsPerSecond ) );
}
double DrivePositionFromParam( float v )
{
	return clamp01( v );
}
double WidthFromParam( float v )
{
	return linear( v, 0.02, 0.98 );
}
float ParamFromWidth( double width )
{
	return inverseLinear( width, 0.02, 0.98 );
}
double TwistFromParam( float v )
{
	return linear( v, -3.0, 3.0 );
}
float ParamFromTwist( double turns )
{
	return inverseLinear( turns, -3.0, 3.0 );
}
double GearFromParam( float v )
{
	return linear( v, -4.0, 4.0 );
}
float ParamFromGear( double ratio )
{
	return inverseLinear( ratio, -4.0, 4.0 );
}
double PhaseFromParam( float v )
{
	return clamp01( v );
}
double SlotsFromParam( float v )
{
	return linear( v, kMinSlots, kMaxSlots );
}
float ParamFromSlots( double slots )
{
	return inverseLinear( slots, kMinSlots, kMaxSlots );
}

int OptionIndex( float value, int count )
{
	return std::clamp( static_cast< int >( std::lround( value ) ), 0, count - 1 );
}

double WrapTurns( double turns )
{
	double w = turns - std::floor( turns );
	//floor( -1e-18 ) is -1, and -1e-18 + 1 rounds to exactly 1.
	return w >= 1.0 ? 0.0 : w;
}

} // namespace radial
