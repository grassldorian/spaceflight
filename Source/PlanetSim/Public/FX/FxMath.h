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
		Other,
	};

	PLANETSIM_API EPropellantKind PropellantKind(const vessel::EngineModule& Engine);
	// Linear colour of an engine's flame (before brightness).
	PLANETSIM_API FLinearColor PlumeColor(EPropellantKind Kind);
	// How much smoke an engine leaves at sea level (0 none .. 1 solid motor).
	PLANETSIM_API double SmokeAmount(EPropellantKind Kind);

	// Black-body colour of a temperature (linear RGB, brightest channel 1).
	PLANETSIM_API FLinearColor BlackBodyColor(double Kelvin);
	// Emissive colour of hot metal: nothing below ~750 K, then dull red through
	// orange to yellow-white, getting much brighter as it heats.
	PLANETSIM_API FLinearColor HeatGlow(double Kelvin);

	// Shape of an engine plume. At sea level the air squeezes the exhaust into a
	// narrow column with shock diamonds; as the air thins it spreads into a wide,
	// long, faint cone.
	struct FPlumeShape
	{
		double ExitRadius = 1.0;   // m, at the nozzle
		double EndRadius = 1.0;    // m, at the far end
		double Length = 10.0;      // m
		double Brightness = 1.0;   // emissive scale of the core
		int32 Diamonds = 0;        // shock diamonds along the column
		double Expansion = 0.0;    // 0 sea level .. 1 vacuum
	};
	PLANETSIM_API FPlumeShape PlumeShape(double ExitRadius, double AmbientPressure, double ThrustFraction, EPropellantKind Kind);
	// Radius (m) at fraction S along the plume (0 nozzle, 1 end).
	PLANETSIM_API double PlumeRadius(const FPlumeShape& Shape, double S);
	// Brightness (0..1+) at fraction S, with shock diamonds as bright bands.
	PLANETSIM_API double PlumeBrightness(const FPlumeShape& Shape, double S);

	// Plasma sheath colour against air speed: orange below ~7 km/s, shifting
	// through pink to violet towards 11 km/s.
	PLANETSIM_API FLinearColor PlasmaColor(double AirSpeed);
	// Sheath strength (0..1) from the stagnation heat flux (W/m^2).
	PLANETSIM_API double PlasmaIntensity(double HeatFlux);
	// Vapour cone strength (0..1): a transonic effect in dense air.
	PLANETSIM_API double VaporConeIntensity(double Mach, double AirDensity);
}
