// Pure functions behind the visual effects: colours and shapes from physical
// quantities. No actors or components, so they can be unit tested.
#pragma once

#include "CoreMinimal.h"

#include "Vessel/PartDefinition.h"

namespace PlanetSimFx
{
	enum class EPropellantKind : uint8
	{
		Kerolox,     // LOX + RP-1: yellow-orange, sooty
		Hydrolox,    // LOX + LH2: faint blue, pink shock diamonds
		Methalox,    // LOX + LCH4: blue-violet
		Hypergolic,  // NTO + UDMH/hydrazine: pale orange-pink
		Solid,       // bright white-orange, thick smoke
		Jet,         // a jet's afterburner: violet with yellow-white diamonds, no smoke
		Other,
	};

	PLANETSIM_API EPropellantKind PropellantKind(const vessel::EngineModule& Engine);
	// Linear colour of the light an engine's flame casts round it (before brightness), and how bright it is (kerolox 1).
	PLANETSIM_API FLinearColor PlumeColor(EPropellantKind Kind);
	PLANETSIM_API double FlameLight(EPropellantKind Kind);
	// How much smoke an engine leaves at sea level (0 none .. 1 solid motor).
	PLANETSIM_API double SmokeAmount(EPropellantKind Kind);

	// Black-body colour of a temperature (linear RGB, brightest channel 1).
	PLANETSIM_API FLinearColor BlackBodyColor(double Kelvin);
	// Emissive colour of hot metal: nothing below ~750 K, then dull red through
	// orange to yellow-white, getting much brighter as it heats.
	PLANETSIM_API FLinearColor HeatGlow(double Kelvin);

	// How a propellant's flame looks: colours (linear, before brightness) and the
	// strength of each part of the plume.
	struct FPlumeLook
	{
		FLinearColor Flame;    // the flame body
		FLinearColor Core;     // the hot core just behind the nozzle
		FLinearColor Shock;    // shock diamonds and Mach disks
		double FlameStrength = 1.0;
		double ShockStrength = 1.0;
		double Turbulence = 0.5;  // how much the edge breaks up
		double Soot = 0.0;        // reddening of the outer flame downstream (kerosene soot)
		double Opaque = 0.0;      // how much it hides what lies behind, per exit radius
	};
	PLANETSIM_API FPlumeLook PlumeLook(EPropellantKind Kind);

	// Nozzle exit pressure (Pa) estimated from an engine's sea-level and vacuum Isp:
	// the gap between them gives the exit area, and exit pressure scales with thrust
	// per exit area. Sea-level engines come out near 40 kPa, vacuum engines near 10.
	PLANETSIM_API double ExitPressure(double IspSeaLevel, double IspVacuum);

	// Shape of an engine plume. At sea level the air squeezes the exhaust into a
	// narrow column with shock diamonds; as the air thins it spreads into a wide,
	// long, faint cone.
	//
	// Shock cells: the jet leaves the nozzle at exit pressure pe and adjusts to the
	// ambient pressure pa through a train of oblique shocks and expansions. Its
	// fully expanded Mach number Mj and radius follow from isentropic flow (gamma
	// 1.22, 7 MPa chamber), and the cell length is Pack and Tam's
	// 1.1 Dj sqrt(Mj^2 - 1): about 2.4 exit diameters for a sea-level engine at
	// liftoff, 5 at 10 km, 11 at 20 km, where the jet is so underexpanded that the
	// cells fade out. A strongly overexpanded jet (pe well below pa) shows Mach disks.
	struct FPlumeShape
	{
		double ExitRadius = 1.0;   // m, at the nozzle
		double EndRadius = 1.0;    // m, at the far end
		double Length = 10.0;      // m
		double Brightness = 1.0;   // emissive scale of the core
		int32 Diamonds = 0;        // shock cells drawn along the column
		double Expansion = 0.0;    // 0 sea level .. 1 vacuum
		double PressureRatio = 0.0;   // pe / pa (0 in vacuum)
		double JetRadius = 1.0;       // m, the fully expanded jet
		double CellSpacing = 0.0;     // m, shock-cell length (0 in vacuum)
		double CellVisibility = 0.0;  // 0..1: the cells fade as the jet becomes underexpanded
		double MachDisk = 0.0;        // 0..1 strength of the Mach disks
	};
	PLANETSIM_API FPlumeShape PlumeShape(double ExitRadius, double AmbientPressure, double ThrustFraction, EPropellantKind Kind,
		double ExitPressure = 40000.0);
	// A jet's afterburner, lit this far (0..1): short, with a close row of shock diamonds.
	PLANETSIM_API FPlumeShape ReheatShape(double NozzleRadius, double AmbientPressure, double Reheat);
	// Radius (m) at fraction S along the plume (0 nozzle, 1 end).
	PLANETSIM_API double PlumeRadius(const FPlumeShape& Shape, double S);
	// Brightness (0..1+) at fraction S, with shock diamonds as bright bands.
	PLANETSIM_API double PlumeBrightness(const FPlumeShape& Shape, double S);

	// How the air round a falling craft glows (M_Plasma, Shaders/Public/Reentry.ush).
	struct FReentryLook
	{
		double Strength = 0.0;    // 0 none, 1 full; it goes on above, slower
		double Brightness = 0.0;
		double WakeLength = 0.0;  // m
		FLinearColor Hot;         // at the shock wave
		FLinearColor Flames;      // off the edges
		FLinearColor Wake;        // what stays behind
	};
	// From the heat flux where the air is stopped (W/m^2) and the air speed (m/s, as at the real planets' size);
	// the craft as the air meets it (m): how thick, how long along the flow, how far out from its middle.
	PLANETSIM_API FReentryLook ReentryLook(double HeatFlux, double AirSpeed, double Thickness, double Length, double Reach);
	// The same as a level (0..1), for sound, shaking and the like.
	PLANETSIM_API double PlasmaIntensity(double HeatFlux);
	// Vapour cone strength (0..1): a transonic effect in dense air.
	PLANETSIM_API double VaporConeIntensity(double Mach, double AirDensity);

	// Where the air speeds up around a body near the speed of sound, and its moisture condenses: behind
	// each shoulder (a nose meeting a tank, a wider stage's end).
	struct FCollar
	{
		double X = 0.0;         // m behind the front
		double Radius = 0.0;    // m, of the body there
		double Strength = 0.0;  // 0..1: how sharply the body turns away
		double Reach = 0.0;     // m from the axis at its widest; 0: as far as its strength says
	};
	// Outline: the body's radius every Step metres from the front back. The strongest first, at most
	// MaxCount, none where the body ends (the exhaust is there).
	PLANETSIM_API TArray<FCollar> CollarStations(const TArray<double>& Outline, double Step, int32 MaxCount);

	// Slope (radius per length) of the shock waves off a supersonic body: the Mach cone, whose half
	// angle is asin(1 / M). 0 at or below the speed of sound.
	PLANETSIM_API double MachConeSlope(double Mach);
	// How much those waves show (0..1): they need dense air, and stand out from about Mach 1.1.
	PLANETSIM_API double ShockWaveIntensity(double Mach, double AirDensity);
}
