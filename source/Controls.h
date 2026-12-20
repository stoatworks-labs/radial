#pragma once

#include "StoatworksAboutLinks.h"

#include <vector>

/**
    The host's parameters, and what they mean in the plates' units.

    Every ranged parameter the host sees is 0..1, because `SetParamInfo` clamps
    an `FF_TYPE_STANDARD` default into 0..1 before `SetParamRange` could widen
    it. The conversions live in Controls.cpp, one function per control. Option,
    boolean and event parameters hold the element value itself. A plate's slot
    count (host name `Plate N Count`) is a STANDARD 0..1 over 1..48, so a host
    can ramp it; Slot Morph says what a count between two whole numbers draws.

    Units: turns (one full revolution = 1), turns per second, slot periods, and
    radii as fractions of the aperture's radius R.
*/
namespace radial
{
constexpr int kPlates = 4;

/// One plate's controls, in the order they repeat. A plate's ParamId is
/// `PT_PLATE_FIRST + plate * PL_COUNT + field`.
enum PlateField : unsigned int
{
	PL_SHAPE = 0,
	PL_SLOTS,
	PL_WIDTH,
	PL_TWIST,
	PL_GEAR,
	PL_PHASE,
	PL_INVERT,
	PL_COUNT
};

/**
    Every control either plugin has, by what it is -- NOT by the index a host
    sees. Each plugin declares its own subset, densely, in the order of
    `HostOrder()`, with the About block LAST in both (radar's shape).
*/
enum ParamId : unsigned int
{
	// -- Aperture ------------------------------------------------------------
	PT_SIZE = 0,
	PT_RIM,  ///< Disc: the plates end at the rim. Frame: they fill the raster.
	PT_BORE,
	PT_CENTRE_X,
	PT_CENTRE_Y,
	PT_COMBINE,
	PT_SOFTNESS,
	PT_MORPH,///< what a slot count between two whole numbers draws

	// -- Drive ---------------------------------------------------------------
	PT_DRIVE,
	PT_DRIVE_POSITION,

	// -- Plate 1..4 ----------------------------------------------------------
	PT_PLATE_FIRST,
	PT_PLATE_LAST = PT_PLATE_FIRST + kPlates * PL_COUNT - 1,

	// -- Look ----------------------------------------------------------------
	PT_LIGHT_HUE,  ///< source only
	PT_LIGHT_SAT,  ///< source only
	PT_BRIGHTNESS, ///< source only
	PT_PLATE_SHADE,///< source only: the closed plates as metal
	PT_BACKDROP,   ///< Over only: how much of the clip the closed plates let through
	PT_MIX,        ///< Over only

	// -- The Stoatworks About block: a text line, then one button per link.
	PT_ABOUT_TEXT,
	PT_COUNT = PT_ABOUT_TEXT + 1 + stoatworks::about::kButtonCount
};

constexpr unsigned int PlateParam( int plate, PlateField field )
{
	return PT_PLATE_FIRST + static_cast< unsigned int >( plate ) * PL_COUNT + field;
}

/// The ids a plugin declares, in the order the host sees them. Host index i is
/// `HostOrder( effect )[ i ]`. The About block is last in both.
const std::vector< unsigned int >& HostOrder( bool effect );

/// The group each control is shown under.
const char* GroupOf( unsigned int id );

/// The display name of a control ("Plate 2 Twist" for a plate's).
const char* NameOf( unsigned int id );

enum class Shape
{
	Off = 0,  ///< the plate is not in the stack
	Spokes,   ///< n straight radial slots
	Spiral,   ///< n Archimedean cam slots: Twist turns across the radius
	LogSpiral,///< n equiangular slots: Twist turns per doubling of the radius
	Rings,    ///< n concentric slots, travelling outward as the plate turns
	Count
};
const char* ShapeName( Shape shape );

enum class Combine
{
	Intersect = 0,///< lit where every plate is open: the lens
	Union,        ///< lit where any plate is open
	Exclusive,    ///< lit where an odd number of plates are open
	Count
};
const char* CombineName( Combine combine );

enum class Rim
{
	Disc = 0,///< the plates are a disc of radius R: nothing outside the rim
	Frame,   ///< no rim: the plates run on to every edge of the raster
	Count
};
const char* RimName( Rim rim );

enum class Morph
{
	Step = 0,///< the count is rounded to a whole number: v0.1.0's picture
	Grow,    ///< the slots spread evenly and the next one grows in at the seam
	Blend,   ///< a cross-fade between the two whole counts either side
	Count
};
const char* MorphName( Morph morph );

constexpr int kMinSlots = 1, kMaxSlots = 48;

//---------------------------------------------------------------------------
// The mappings.
//---------------------------------------------------------------------------

/// The aperture's radius as a fraction of half the raster's SHORT side:
/// 0.05 to 1.5 (past 1 the rim leaves the frame).
double SizeFromParam( float v );
float ParamFromSize( double size );
/// The open hole at the centre, as a fraction of the aperture's radius.
double BoreFromParam( float v );
/// The centre's offset, -1..1 of half the raster's width (X) or height (Y).
double CentreFromParam( float v );
/// Extra blur along each slot's normal, in pixels: 0 to 64, quadratically.
double SoftnessFromParam( float v );
/// The ring's speed in turns per second: 0 at the centre, +-2 at the ends,
/// quadratically on each side so slow drives have room.
double DriveFromParam( float v );
float ParamFromDrive( double turnsPerSecond );
/// A manual turn of the ring, 0..1 turns.
double DrivePositionFromParam( float v );
/// A plate's open fraction of its slot period: 0.02 to 0.98.
double WidthFromParam( float v );
float ParamFromWidth( double width );
/// A spiral's twist: -3 to 3 turns (across the radius, or per doubling).
double TwistFromParam( float v );
float ParamFromTwist( double turns );
/// A plate's gear ratio to the drive ring: -4 to 4.
double GearFromParam( float v );
float ParamFromGear( double ratio );
/// A plate's fixed rotation, 0..1 turns.
double PhaseFromParam( float v );
/// A plate's slot count, 1 to 48, continuous (Step rounds it, in Radial.cpp).
double SlotsFromParam( float v );
float ParamFromSlots( double slots );

int OptionIndex( float value, int count );

/// Reduce turns to [0, 1), in double.
double WrapTurns( double turns );

/**
    The plates' angles over time. No GL, so `rdtest --clock-law` checks it in
    CI.

    Each plate keeps its OWN accumulated angle, in double, reduced to [0, 1)
    every frame. A plate geared g at a non-integer ratio cannot share one wrapped
    drive phase: fract( g x fract( phi ) ) is not fract( g x phi ) once phi has
    wrapped. Resolume's clock reaches ~499 million ms, where a float resolves
    32 ms; the elapsed time arrives here already as a double difference.
*/
class PlateClock
{
public:
	void Advance( const double gear[ kPlates ], double turnsPerSecond, double dt )
	{
		if( !( dt > 0.0 ) || turnsPerSecond == 0.0 )
			return;
		for( int i = 0; i < kPlates; ++i )
			accumulated[ i ] = WrapTurns( accumulated[ i ] + gear[ i ] * turnsPerSecond * dt );
	}
	/// --clock-law's negative control: the same, accumulated in float.
	void AdvanceFloat( const double gear[ kPlates ], double turnsPerSecond, double dt )
	{
		for( int i = 0; i < kPlates; ++i )
		{
			float a = static_cast< float >( accumulated[ i ] );
			a += static_cast< float >( gear[ i ] ) * static_cast< float >( turnsPerSecond ) * static_cast< float >( dt );
			accumulated[ i ] = static_cast< double >( a - static_cast< float >( static_cast< int >( a ) ) );
		}
	}
	double Accumulated( int plate ) const
	{
		return accumulated[ plate ];
	}
	void Reset()
	{
		for( double& a : accumulated )
			a = 0.0;
	}

private:
	double accumulated[ kPlates ] = {};
};

} // namespace radial
