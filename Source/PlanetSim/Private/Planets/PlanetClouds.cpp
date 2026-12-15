#include "Planets/PlanetClouds.h"

#include "CloudPass.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "PlanetSim.h"

#include "Flight/QualitySettings.h"
#include "Planets/PlanetWeather.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"

namespace PlanetCloudsPrivate
{
	TAutoConsoleVariable<int32> CVarNewClouds(TEXT("ps.NewClouds"), 1, TEXT("1: our own cloud pass near the camera; 0: the engine's volumetric clouds."));

	constexpr double DriftSpeed = 8.0;       // m/s, eastwards, at the equator
	constexpr double FastestDrift = 400.0;   // m/s of real time, whatever the warp

	UTextureRenderTarget2D* MakeTarget(UObject* Outer, const TCHAR* Name, int32 Size, ETextureRenderTargetFormat Format)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Outer, Name, RF_Transient);
		Target->RenderTargetFormat = Format;
		Target->ClearColor = FLinearColor::Transparent;
		Target->bAutoGenerateMips = false;
		Target->bCanCreateUAV = true;
		Target->AddressX = TA_Clamp;
		Target->AddressY = TA_Clamp;
		Target->Filter = TF_Bilinear;
		Target->InitAutoFormat(Size, Size);
		Target->UpdateResourceImmediate(true);
		return Target;
	}
}

bool UPlanetClouds::IsOn()
{
	return PlanetCloudsPrivate::CVarNewClouds.GetValueOnGameThread() != 0;
}

void UPlanetClouds::Update(const AUniverseDirector& Director, const UPlanetWeather& Weather, const FTransform& Earth, double RadiusKm, double Ut, float Share)
{
	using namespace PlanetCloudsPrivate;
	if (!bLoaded)
	{
		bLoaded = true;
		Shape = LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Noise/T_CloudShape.T_CloudShape"));
		Cover = LoadObject<UTextureRenderTarget2D>(nullptr, TEXT("/Game/PlanetSim/Sky/RT_CloudCover.RT_CloudCover"));
		if (Cover)
		{
			Cover->bCanCreateUAV = true;
			Cover->UpdateResource();  // (the texture itself is made again, with that)
		}
		Parameters = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/PlanetSim/Materials/MPC_PlanetSim.MPC_PlanetSim"));
		Billows = LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Noise/T_CloudBillows.T_CloudBillows"));
		Feathers = LoadObject<UTexture>(nullptr, TEXT("/Game/PlanetSim/Noise/T_CloudFeathers.T_CloudFeathers"));
		if (!Shape || !Billows || !Feathers)
		{
			UE_LOG(LogPlanetSim, Error, TEXT("Clouds: T_CloudShape, T_CloudBillows or T_CloudFeathers is missing (Tools/ue.ps1 content, group cloudgrid)"));
		}
	}
	if (!Shadows)
	{
		Shadows = MakeTarget(this, TEXT("CloudShade"), PlanetSimClouds::ShadeSize, RTF_RGBA16f);
		ShadowFrames = MakeTarget(this, TEXT("CloudShadeFrames"), 4, RTF_RGBA32f);
	}
	const UWorld* World = Director.GetWorld();
	if (!World || !World->Scene || !Shape || !Billows || !Feathers || Share <= 0.0f)
	{
		Stop();
		return;
	}

	// The wind carries them: a function of the time alone, so that saves show the same clouds, except
	// that under time warp they only go as fast as one can watch.
	const double PerSecond = DriftSpeed * 0.001 / RadiusKm;
	if (CarriedUt < 0.0)
	{
		Carried = FMath::Fmod(Ut * PerSecond, UE_DOUBLE_TWO_PI);
	}
	else
	{
		const double Most = FastestDrift * 0.001 / RadiusKm * FMath::Min(static_cast<double>(World->GetDeltaSeconds()), 0.1);
		Carried = FMath::Fmod(Carried + FMath::Clamp((Ut - CarriedUt) * PerSecond, -Most, Most), UE_DOUBLE_TWO_PI);
	}
	CarriedUt = Ut;

	PlanetSimClouds::FFrame Frame;
	Frame.Scene = World->Scene;
	Frame.Centre = Earth.GetLocation();
	// Body-fixed axes in the world: Unreal's local y is mirrored.
	const FVector X = Earth.GetUnitAxis(EAxis::X), Y = -Earth.GetUnitAxis(EAxis::Y);
	Frame.AxisX = X * FMath::Cos(Carried) + Y * FMath::Sin(Carried);
	Frame.AxisY = Y * FMath::Cos(Carried) - X * FMath::Sin(Carried);
	Frame.AxisZ = Earth.GetUnitAxis(EAxis::Z);
	Frame.Carried = Carried;
	Frame.RadiusKm = RadiusKm;
	const FVector Sun = Director.GetSunDirection();
	const FVector Camera = (Director.GetCameraLocation() - Frame.Centre) * (0.001 / PlanetSim::UnrealUnitsPerMeter);
	const FVector Here(FVector::DotProduct(Camera, Frame.AxisX), FVector::DotProduct(Camera, Frame.AxisY), FVector::DotProduct(Camera, Frame.AxisZ));
	const FVector SunHere(FVector::DotProduct(Sun, Frame.AxisX), FVector::DotProduct(Sun, Frame.AxisY), FVector::DotProduct(Sun, Frame.AxisZ));
	const double SunHeight = FVector::DotProduct(Here.GetSafeNormal(), SunHere);
	Frame.ToLight = Sun;
	if (const UMaterialParameterCollectionInstance* Values = Parameters ? World->GetParameterCollectionInstance(Parameters) : nullptr)
	{
		FLinearColor Moon, Cyclone;
		// Once no cloud in view can see the Sun any more, the Moon lights them. From orbit one sees far round the planet.
		const double Round = FMath::Max(FMath::Acos(FMath::Clamp(RadiusKm / FMath::Max(Here.Size(), RadiusKm), 0.0, 1.0)) - 0.25, 0.0);
		const double Night = FMath::Sin(FMath::Min(0.16 + Round, UE_DOUBLE_HALF_PI));
		if (Values->GetVectorParameterValue(TEXT("MoonShine"), Moon))
		{
			Frame.ToMoon = FVector(Moon.R, Moon.G, Moon.B);
			Frame.MoonBright = Moon.A;
			if (SunHeight < -Night)
			{
				Frame.ToLight = Frame.ToMoon;
				Frame.Moonlight = FMath::Max(Moon.A * static_cast<float>(FMath::SmoothStep(Night, Night + 0.06, -SunHeight)), 1.0e-6f);
			}
		}
		if (Values->GetVectorParameterValue(TEXT("CloudCyclone"), Cyclone))
		{
			Frame.Cyclone = FVector4f(Cyclone.R, Cyclone.G, Cyclone.B, Cyclone.A);
		}
	}
	{
		const double Longitude = FMath::Atan2(Here.Y, Here.X) + Carried;
		const weather::WeatherSample Overhead = Weather.Sample(FMath::RadiansToDegrees(FMath::Asin(Here.GetSafeNormal().Z)),
			FMath::RadiansToDegrees(FMath::Atan2(FMath::Sin(Longitude), FMath::Cos(Longitude))));
		const double Height = Here.Size() - RadiusKm;
		const double Low = FMath::SmoothStep(0.45, 1.0, Overhead.low) * FMath::Lerp(0.8, 1.0, Overhead.convective) * (1.0 - FMath::SmoothStep(0.5, 4.0, Height));
		const double Mid = 0.5 * FMath::SmoothStep(0.4, 1.0, Overhead.mid) * (1.0 - FMath::SmoothStep(2.0, 4.0, Height));
		const float Covered = static_cast<float>((1.0 - (1.0 - Low) * (1.0 - Mid)) * Share);
		// The sky's blue comes through a deck as grey, and about half of it.
		const FLinearColor Wanted = FMath::Lerp(FLinearColor::White, FLinearColor(0.95f, 0.66f, 0.42f), Covered);
		const float Step = bShown ? FMath::Min(World->GetDeltaSeconds() * 0.5f, 1.0f) : 1.0f;
		Ambient = FMath::Lerp(Ambient, Wanted, Step);
	}
	Flash(Weather, Here, SunHere, RadiusKm, World->GetDeltaSeconds());
	for (int32 Index = 0; Index < 2; ++Index)
	{
		// Two or three strokes within a third of a second.
		const FFlash& F = Flashes[Index];
		const double Stroke = FMath::Fmod(F.Age, 0.11) / 0.11;
		const double Bright = F.Age < 0.33 ? F.Strength * FMath::Exp(-3.0 * Stroke) * (1.0 - F.Age / 0.4) : 0.0;
		Frame.Flashes[Index] = FVector4f(FVector3f(F.Place), static_cast<float>(Bright));
	}
	Frame.Share = Share;
	Frame.WeatherMaps = Weather.GetBuildCount();
	Frame.WeatherTime = Weather.GetMapUt();
	Frame.WeatherA = Weather.GetMapA();
	Frame.WeatherB = Weather.GetMapB();
	Frame.Shape = Shape;
	Frame.Billows = Billows;
	Frame.Feathers = Feathers;
	Frame.Shade = Shadows;
	Frame.ShadeFrames = ShadowFrames;
	Frame.Cover = Cover;
	// Dearest is the view from some 35 km up: every ray goes through the maps, and there are clouds all over the picture, but
	// they are large in it, so fewer rays will do. From higher up the small ones would get blurred.
	static const float Rays[] = {0.5f, 0.75f, 1.0f, 1.0f}, RaysAbove[] = {0.42f, 0.6f, 0.85f, 1.0f};
	static const int32 Work[] = {3, 4, 8, 12};
	const int32 Level = FMath::Clamp(PlanetSimQuality::GetLevel(EQualityOption::Clouds), 0, 3);
	const double Altitude = Here.Size() - RadiusKm;
	Frame.RaysPerPixel = FMath::Lerp(Rays[Level], RaysAbove[Level], static_cast<float>(FMath::SmoothStep(24.0, 32.0, Altitude) * (1.0 - FMath::SmoothStep(45.0, 80.0, Altitude))));
	Frame.Work = Work[Level];
	PlanetSimClouds::Show(Frame);
	bShown = true;
	ShownShare = Share;

	LogTimer -= World->GetDeltaSeconds();
	if (LogTimer <= 0.0f)
	{
		LogTimer = 30.0f;
		UE_LOG(LogPlanetSim, Log, TEXT("Clouds near the camera: %s"), *PlanetSimClouds::Describe());
	}
}

void UPlanetClouds::Flash(const UPlanetWeather& Weather, const FVector& Camera, const FVector& Sun, double RadiusKm, double Seconds)
{
	for (FFlash& F : Flashes)
	{
		F.Age += Seconds;
	}
	NextFlash -= Seconds;
	if (NextFlash > 0.0)
	{
		return;
	}
	NextFlash = Random.FRandRange(0.3, 2.5);
	const FVector Up = Camera.GetSafeNormal();
	const FVector Side = FVector::CrossProduct(Up, FMath::Abs(Up.Z) < 0.9 ? FVector::ZAxisVector : FVector::XAxisVector).GetSafeNormal();
	for (int32 Try = 0; Try < 4; ++Try)
	{
		const double Angle = Random.FRandRange(0.0, UE_DOUBLE_TWO_PI), Far = Random.FRandRange(5.0, 90.0);
		const FVector Place = (Up * RadiusKm + (Side * FMath::Cos(Angle) + FVector::CrossProduct(Up, Side) * FMath::Sin(Angle)) * Far).GetSafeNormal();
		if (FVector::DotProduct(Place, Sun) > -0.09)
		{
			continue;  // not by day: there they would only be a flicker
		}
		// The weather is fixed to the ground, the clouds have drifted over it.
		const double Longitude = FMath::Atan2(Place.Y, Place.X) + Carried;
		const weather::WeatherSample Sample = Weather.Sample(FMath::RadiansToDegrees(FMath::Asin(Place.Z)), FMath::RadiansToDegrees(FMath::Atan2(FMath::Sin(Longitude), FMath::Cos(Longitude))));
		if (Sample.low > 0.4 && Sample.convective > 0.72)
		{
			FFlash& F = Flashes[Flashes[0].Age > Flashes[1].Age ? 0 : 1];
			F.Place = Place * (RadiusKm + Random.FRandRange(2.0, 6.0));
			F.Age = 0.0;
			F.Strength = Random.FRandRange(1.5, 6.0);
			return;
		}
	}
}

void UPlanetClouds::Shade(UMaterialInstanceDynamic& SunClouds) const
{
	// (Not IsReady: that is false for moments whenever a box is made anew, and the shadows would flicker.)
	SunClouds.SetScalarParameterValue(TEXT("Near"), bShown && PlanetSimClouds::AreShadowsDrawn() ? ShownShare : 0.0f);
	if (Shadows && ShadowFrames)
	{
		SunClouds.SetTextureParameterValue(TEXT("NearShade"), Shadows);
		SunClouds.SetTextureParameterValue(TEXT("NearFrames"), ShadowFrames);
		SunClouds.SetVectorParameterValue(TEXT("CloudTurn"), FLinearColor(static_cast<float>(FMath::Cos(Carried)), static_cast<float>(FMath::Sin(Carried)), 0.0f, 0.0f));
	}
}

void UPlanetClouds::Stop()
{
	if (bShown)
	{
		bShown = false;
		ShownShare = 0.0f;
		Ambient = FLinearColor::White;
		PlanetSimClouds::Hide();
	}
}

bool UPlanetClouds::IsReady() const
{
	return !bShown || !FApp::CanEverRender() || PlanetSimClouds::IsReady();
}

void UPlanetClouds::BeginDestroy()
{
	Stop();
	Super::BeginDestroy();
}
