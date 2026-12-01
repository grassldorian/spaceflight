#include "FX/FxMath.h"

namespace PlanetSimFx
{
	EPropellantKind PropellantKind(const vessel::EngineModule& Engine)
	{
		bool bLox = false, bRp1 = false, bLh2 = false, bMethane = false, bHypergolic = false, bSolid = false;
		for (const std::pair<vessel::Resource, double>& Propellant : Engine.propellants)
		{
			switch (Propellant.first)
			{
			case vessel::Resource::LOX: bLox = true; break;
			case vessel::Resource::RP1: bRp1 = true; break;
			case vessel::Resource::LH2: bLh2 = true; break;
			case vessel::Resource::LCH4: bMethane = true; break;
			case vessel::Resource::NTO:
			case vessel::Resource::UDMH:
			case vessel::Resource::Hydrazine: bHypergolic = true; break;
			case vessel::Resource::SolidFuel: bSolid = true; break;
			default: break;
			}
		}
		if (bSolid) return EPropellantKind::Solid;
		if (bLh2) return EPropellantKind::Hydrolox;
		if (bMethane) return EPropellantKind::Methalox;
		if (bHypergolic) return EPropellantKind::Hypergolic;
		if (bLox || bRp1) return EPropellantKind::Kerolox;
		return EPropellantKind::Other;
	}

	FLinearColor PlumeColor(EPropellantKind Kind)
	{
		switch (Kind)
		{
		case EPropellantKind::Kerolox: return FLinearColor(1.0f, 0.62f, 0.25f);
		case EPropellantKind::Hydrolox: return FLinearColor(0.55f, 0.62f, 1.0f);
		case EPropellantKind::Methalox: return FLinearColor(0.42f, 0.5f, 1.0f);
		case EPropellantKind::Hypergolic: return FLinearColor(1.0f, 0.55f, 0.42f);
		case EPropellantKind::Solid: return FLinearColor(1.0f, 0.82f, 0.55f);
		default: return FLinearColor(1.0f, 0.75f, 0.5f);
		}
	}

	double SmokeAmount(EPropellantKind Kind)
	{
		switch (Kind)
		{
		case EPropellantKind::Solid: return 1.0;
		case EPropellantKind::Kerolox: return 0.35;
		case EPropellantKind::Hypergolic: return 0.25;
		default: return 0.1;  // steam
		}
	}

	FLinearColor BlackBodyColor(double Kelvin)
	{
		// Fit of the Planck locus in sRGB (T. Helland), valid 1000-40000 K.
		const double T = FMath::Clamp(Kelvin, 1000.0, 40000.0) / 100.0;
		const double R = T <= 66.0 ? 255.0 : 329.698727446 * FMath::Pow(T - 60.0, -0.1332047592);
		const double G = T <= 66.0 ? 99.4708025861 * FMath::Loge(T) - 161.1195681661 : 288.1221695283 * FMath::Pow(T - 60.0, -0.0755148492);
		const double B = T >= 66.0 ? 255.0 : (T <= 19.0 ? 0.0 : 138.5177312231 * FMath::Loge(T - 10.0) - 305.0447927307);
		const FColor Srgb(static_cast<uint8>(FMath::Clamp(R, 0.0, 255.0)), static_cast<uint8>(FMath::Clamp(G, 0.0, 255.0)),
			static_cast<uint8>(FMath::Clamp(B, 0.0, 255.0)));
		const FLinearColor Linear = FLinearColor::FromSRGBColor(Srgb);
		const float Max = FMath::Max3(Linear.R, Linear.G, Linear.B);
		return Max > 0.0f ? FLinearColor(Linear.R / Max, Linear.G / Max, Linear.B / Max) : FLinearColor::Black;
	}

	FLinearColor HeatGlow(double Kelvin)
	{
		if (Kelvin <= 750.0)
		{
			return FLinearColor::Black;
		}
		// Radiance grows steeply with temperature; keep it in a range auto exposure handles.
		const double Brightness = FMath::Min(40.0, 4.0 * FMath::Pow((Kelvin - 750.0) / 750.0, 2.5));
		return BlackBodyColor(Kelvin) * static_cast<float>(Brightness);
	}

	FPlumeShape PlumeShape(double ExitRadius, double AmbientPressure, double ThrustFraction, EPropellantKind Kind)
	{
		FPlumeShape Shape;
		Shape.ExitRadius = FMath::Max(ExitRadius, 0.1);
		const double PressureRatio = FMath::Clamp(AmbientPressure / 101325.0, 0.0, 1.2);
		// The plume opens up quickly as the pressure falls: halfway open near 10 km.
		Shape.Expansion = FMath::Clamp(1.0 - FMath::Sqrt(PressureRatio), 0.0, 1.0);
		const double Throttle = FMath::Clamp(ThrustFraction, 0.0, 1.0);
		const double LengthFactor = FMath::Lerp(9.0, 24.0, Shape.Expansion) * (0.55 + 0.45 * Throttle);
		Shape.Length = Shape.ExitRadius * LengthFactor * (Kind == EPropellantKind::Solid ? 1.4 : 1.0);
		Shape.EndRadius = Shape.ExitRadius * FMath::Lerp(1.15, 7.0, Shape.Expansion);
		Shape.Diamonds = Shape.Expansion < 0.7 ? FMath::RoundToInt32(5.0 * (1.0 - Shape.Expansion / 0.7)) : 0;
		const double KindBrightness = Kind == EPropellantKind::Hydrolox ? 0.45 : Kind == EPropellantKind::Methalox ? 0.6 : Kind == EPropellantKind::Solid ? 1.4 : 1.0;
		// The same light spread over a wider cone looks fainter.
		Shape.Brightness = KindBrightness * (0.4 + 0.6 * Throttle) / (1.0 + 7.0 * Shape.Expansion);
		return Shape;
	}

	double PlumeRadius(const FPlumeShape& Shape, double S)
	{
		const double T = FMath::Clamp(S, 0.0, 1.0);
		// In vacuum the gas fans out right at the nozzle; at sea level it stays a column.
		const double Profile = FMath::Pow(T, FMath::Lerp(1.0, 0.45, Shape.Expansion));
		return Shape.ExitRadius + (Shape.EndRadius - Shape.ExitRadius) * Profile;
	}

	double PlumeBrightness(const FPlumeShape& Shape, double S)
	{
		const double T = FMath::Clamp(S, 0.0, 1.0);
		double Brightness = FMath::Pow(1.0 - T, 1.3);
		for (int32 Index = 0; Index < Shape.Diamonds; ++Index)
		{
			// Diamonds sit along the first 60% of the column, fading with distance.
			const double Centre = 0.6 * (Index + 0.6) / Shape.Diamonds;
			const double Width = 0.035;
			Brightness += 0.9 * (1.0 - Centre) * FMath::Exp(-FMath::Square((T - Centre) / Width));
		}
		return Brightness;
	}

	FLinearColor PlasmaColor(double AirSpeed)
	{
		const FLinearColor Orange(1.0f, 0.42f, 0.12f);
		const FLinearColor Pink(1.0f, 0.35f, 0.45f);
		const FLinearColor Violet(0.8f, 0.35f, 1.0f);
		if (AirSpeed <= 7500.0)
		{
			return Orange;
		}
		if (AirSpeed <= 9500.0)
		{
			return FMath::Lerp(Orange, Pink, static_cast<float>((AirSpeed - 7500.0) / 2000.0));
		}
		return FMath::Lerp(Pink, Violet, static_cast<float>(FMath::Clamp((AirSpeed - 9500.0) / 1500.0, 0.0, 1.0)));
	}

	double PlasmaIntensity(double HeatFlux)
	{
		return FMath::Clamp((HeatFlux - 5.0e4) / 6.0e5, 0.0, 1.0);
	}

	double VaporConeIntensity(double Mach, double AirDensity)
	{
		const double Bell = FMath::Exp(-FMath::Square((Mach - 1.0) / 0.08));
		return Bell * FMath::Clamp((AirDensity - 0.25) / 0.5, 0.0, 1.0);
	}
}
