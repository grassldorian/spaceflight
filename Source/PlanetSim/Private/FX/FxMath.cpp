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
		case EPropellantKind::Hydrolox: return FLinearColor(1.0f, 0.82f, 0.74f);  // mostly from the Mach disks
		case EPropellantKind::Methalox: return FLinearColor(0.86f, 0.72f, 1.0f);
		case EPropellantKind::Hypergolic: return FLinearColor(1.0f, 0.55f, 0.42f);
		case EPropellantKind::Solid: return FLinearColor(1.0f, 0.82f, 0.55f);
		default: return FLinearColor(1.0f, 0.75f, 0.5f);
		}
	}

	double FlameLight(EPropellantKind Kind)
	{
		switch (Kind)
		{
		case EPropellantKind::Solid: return 1.3;
		case EPropellantKind::Kerolox: return 1.0;  // glowing soot
		case EPropellantKind::Hypergolic: return 0.3;
		case EPropellantKind::Methalox: return 0.25;
		case EPropellantKind::Hydrolox: return 0.12;
		default: return 0.6;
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

	FPlumeLook PlumeLook(EPropellantKind Kind)
	{
		FPlumeLook Look;
		switch (Kind)
		{
		case EPropellantKind::Kerolox:
			// Bright yellow-orange with sooty edges; the diamonds show faintly through the glow.
			Look = {FLinearColor(1.0f, 0.43f, 0.1f), FLinearColor(1.0f, 0.72f, 0.36f), FLinearColor(1.0f, 0.78f, 0.48f), 5.2, 4.0, 0.6, 0.75, 3.0};
			break;
		case EPropellantKind::Hydrolox:
			// Nearly transparent pale blue, with bright white-orange Mach disks at sea level.
			Look = {FLinearColor(0.32f, 0.42f, 1.0f), FLinearColor(0.7f, 0.76f, 1.0f), FLinearColor(1.0f, 0.72f, 0.5f), 0.25, 5.0, 0.3, 0.0, 0.0};
			break;
		case EPropellantKind::Methalox:
			// Blue-violet with pink-white diamonds.
			Look = {FLinearColor(0.34f, 0.34f, 1.0f), FLinearColor(0.75f, 0.68f, 1.0f), FLinearColor(1.0f, 0.62f, 0.72f), 0.8, 4.0, 0.4, 0.05, 0.25};
			break;
		case EPropellantKind::Hypergolic:
			Look = {FLinearColor(1.0f, 0.5f, 0.36f), FLinearColor(1.0f, 0.78f, 0.66f), FLinearColor(1.0f, 0.7f, 0.55f), 0.8, 1.2, 0.4, 0.15, 0.25};
			break;
		case EPropellantKind::Solid:
			// Dazzling white-yellow, full of burning aluminium; no visible cells.
			Look = {FLinearColor(1.0f, 0.75f, 0.45f), FLinearColor(1.0f, 0.95f, 0.85f), FLinearColor(1.0f, 0.9f, 0.7f), 5.6, 0.15, 0.85, 0.3, 2.0};
			break;
		default:
			Look = {FLinearColor(1.0f, 0.65f, 0.4f), FLinearColor(1.0f, 0.85f, 0.7f), FLinearColor(1.0f, 0.8f, 0.6f), 1.4, 1.2, 0.5, 0.2, 0.5};
			break;
		}
		return Look;
	}

	double ExitPressure(double IspSeaLevel, double IspVacuum)
	{
		const double Gap = IspVacuum > 0.0 ? 1.0 - IspSeaLevel / IspVacuum : 0.1;
		return FMath::Clamp(0.04 * 101325.0 / FMath::Max(Gap, 0.02), 2000.0, 150000.0);
	}

	namespace
	{
		constexpr double ExhaustGamma = 1.22;
		constexpr double ChamberPressure = 7.0e6;  // Pa

		// Isentropic Mach number from stagnation over static pressure.
		double MachFromPressureRatio(double P0OverP)
		{
			const double T = FMath::Pow(FMath::Max(P0OverP, 1.0001), (ExhaustGamma - 1.0) / ExhaustGamma);
			return FMath::Sqrt(2.0 / (ExhaustGamma - 1.0) * (T - 1.0));
		}

		// Nozzle area over throat area at a Mach number.
		double AreaRatio(double Mach)
		{
			const double Exponent = (ExhaustGamma + 1.0) / (2.0 * (ExhaustGamma - 1.0));
			return FMath::Pow(2.0 / (ExhaustGamma + 1.0) * (1.0 + 0.5 * (ExhaustGamma - 1.0) * Mach * Mach), Exponent) / Mach;
		}
	}

	FPlumeShape PlumeShape(double ExitRadius, double AmbientPressure, double ThrustFraction, EPropellantKind Kind, double ExitPressureAtFull)
	{
		FPlumeShape Shape;
		Shape.ExitRadius = FMath::Max(ExitRadius, 0.1);
		const double PressureRatio = FMath::Clamp(AmbientPressure / 101325.0, 0.0, 1.2);
		// The plume opens up quickly as the pressure falls: halfway open near 10 km.
		Shape.Expansion = FMath::Clamp(1.0 - FMath::Sqrt(PressureRatio), 0.0, 1.0);
		const double Throttle = FMath::Clamp(ThrustFraction, 0.0, 1.0);
		const double LengthFactor = FMath::Lerp(24.0, 36.0, Shape.Expansion) * (0.55 + 0.45 * Throttle);
		Shape.Length = Shape.ExitRadius * LengthFactor * (Kind == EPropellantKind::Solid ? 1.3 : 1.0);
		Shape.EndRadius = Shape.ExitRadius * FMath::Lerp(1.15, 7.0, Shape.Expansion);

		// Shock cells. Chamber and exit pressure both scale with the throttle.
		const double Chamber = ChamberPressure * FMath::Max(Throttle, 0.3);
		const double Exit = ExitPressureAtFull * FMath::Max(Throttle, 0.3);
		Shape.JetRadius = Shape.ExitRadius;
		if (AmbientPressure > 1.0)
		{
			Shape.PressureRatio = Exit / AmbientPressure;
			const double ExitMach = MachFromPressureRatio(Chamber / Exit);
			const double JetMach = MachFromPressureRatio(Chamber / AmbientPressure);
			Shape.JetRadius = Shape.ExitRadius * FMath::Sqrt(AreaRatio(JetMach) / AreaRatio(ExitMach));
			Shape.CellSpacing = 1.1 * 2.0 * Shape.JetRadius * FMath::Sqrt(FMath::Max(JetMach * JetMach - 1.0, 0.01));
			// The cells fade between pe/pa = 1.5 and 15 as the jet balloons out.
			Shape.CellVisibility = FMath::Clamp(1.0 - FMath::Loge(FMath::Max(Shape.PressureRatio, 1e-3) / 1.5) / FMath::Loge(10.0), 0.0, 1.0);
			Shape.MachDisk = FMath::Clamp(1.4 - Shape.PressureRatio, 0.0, 1.0);
			// The supersonic core, where the cells live, is a dozen or more jet diameters long.
			const double CoreLength = 2.0 * Shape.JetRadius * (5.0 + 2.5 * JetMach);
			Shape.Diamonds = Shape.CellVisibility > 0.02 ? FMath::Clamp(FMath::FloorToInt32(CoreLength / Shape.CellSpacing), 1, 8) : 0;
		}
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

	TArray<FCollar> CollarStations(const TArray<double>& Outline, double Step, int32 MaxCount)
	{
		TArray<FCollar> Found;
		const int32 Count = Outline.Num();
		if (Count < 4 || Step <= 0.0)
		{
			return Found;
		}
		double MaxRadius = 0.0;
		for (const double Radius : Outline)
		{
			MaxRadius = FMath::Max(MaxRadius, Radius);
		}
		// Slopes over half a body radius each way, so that steps and gaps between parts count as one turn.
		const int32 Window = FMath::Max(1, FMath::RoundToInt32(0.5 * MaxRadius / Step));
		TArray<double> Turn;
		Turn.SetNumZeroed(Count);
		const int32 Last = Count - 1 - FMath::Max(Window, FMath::RoundToInt32(MaxRadius / Step));
		for (int32 Index = Window; Index <= Last; ++Index)
		{
			const double Before = (Outline[Index] - Outline[Index - Window]) / (Window * Step);
			const double After = (Outline[Index + Window] - Outline[Index]) / (Window * Step);
			Turn[Index] = FMath::Atan(Before) - FMath::Atan(After);
		}
		for (int32 Index = Window; Index <= Last; ++Index)
		{
			bool bPeak = Turn[Index] > 0.08;
			for (int32 Other = FMath::Max(0, Index - 2 * Window); bPeak && Other <= FMath::Min(Count - 1, Index + 2 * Window); ++Other)
			{
				bPeak = Turn[Other] < Turn[Index] || (Turn[Other] == Turn[Index] && Other >= Index);
			}
			if (bPeak)
			{
				Found.Add({Index * Step, Outline[Index], FMath::Clamp(Turn[Index] / 0.35, 0.2, 1.0)});
			}
		}
		Found.Sort([](const FCollar& A, const FCollar& B) { return A.Strength * A.Radius > B.Strength * B.Radius; });
		Found.SetNum(FMath::Min(Found.Num(), MaxCount));
		return Found;
	}

	double MachConeSlope(double Mach)
	{
		return Mach > 1.0 ? 1.0 / FMath::Sqrt(Mach * Mach - 1.0) : 0.0;
	}

	double ShockWaveIntensity(double Mach, double AirDensity)
	{
		return FMath::SmoothStep(1.03, 1.25, Mach) * FMath::Clamp(AirDensity / 0.8, 0.0, 1.0);
	}
}
