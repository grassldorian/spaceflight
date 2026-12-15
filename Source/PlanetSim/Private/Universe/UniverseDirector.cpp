#include "Universe/UniverseDirector.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "MaterialShared.h"
#include "SceneInterface.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"

#include "Astro/Atmosphere.h"
#include "Astro/Eclipse.h"
#include "Astro/Maneuvers.h"
#include "Astro/Planner.h"
#include "Astro/Soi.h"
#include "Astro/Time.h"
#include "Astro/Trajectory.h"
#include "Flight/KeyBindings.h"
#include "Flight/ManeuverAutopilot.h"
#include "Flight/QualitySettings.h"
#include "Flight/MapView.h"
#include "FX/FxManager.h"
#include "Planets/CelestialBodyActor.h"
#include "Planets/LaunchPadActor.h"
#include "Planets/Runway.h"
#include "Planets/SiteActor.h"
#include "Planets/PlanetClouds.h"
#include "Planets/PlanetWeather.h"
#include "Planets/AuroraActor.h"
#include "Planets/SkyActor.h"
#include "Planets/TerrainSubsystem.h"
#include "PlanetSim.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselAirplane.h"
#include "Vessels/VesselData.h"

#include <cmath>

namespace UniverseDirectorPrivate
{
	// Dev aid for screenshots: the active vessel hangs still relative to the ground (no
	// gravity, no motion), so mid-air views show the scene rather than a fall.
	TAutoConsoleVariable<int32> CVarHoverVessel(TEXT("ps.HoverVessel"), 0,
		TEXT("1: hold the active vessel still relative to the ground (screenshots)."), ECVF_Cheat);

	// Re-centring thresholds (frame-local offset of the active vessel).
	constexpr double FreeFallRecenterDistance = 1000.0;  // m
	constexpr double FreeFallRecenterSpeed = 5.0;        // m/s
	constexpr double RotatingRecenterDistance = 2000.0;  // m
	constexpr double RotatingRecenterSpeed = 300.0;      // m/s
	// A plane near the ground moves through the world instead: moving the world past it each frame moves every
	// tree and piece of ground with it. Only beyond what it flies down low does the world follow it, and once it
	// has slowed down again the world stands still again (for the landing, too).
	constexpr double PlaneDriftFrom = 800.0;             // m/s over the ground
	constexpr double PlaneDriftUntil = 600.0;            // m/s
	constexpr double FrameSwitchHysteresis = 5000.0;     // m

	// Vessels farther than this from the active one go on rails; they come back
	// within UnpackDistance (hysteresis).
	constexpr double PackDistance = 2500.0;    // m
	constexpr double UnpackDistance = 2200.0;  // m

	// Bodies farther than this are drawn in scaled space: shrunk and moved in to
	// half the render distance so they keep their apparent size, which keeps every actor
	// well inside Unreal's large-world bounds.
	constexpr float ShaftStrength = 0.05f;

	TAutoConsoleVariable<float> CVarHaze(TEXT("ps.Haze"), 1.0f,
		TEXT("How hazy the Earth's air is: 1 follows the weather where the camera is."), ECVF_Default);
	// Haze particles over the engine's default, whose optical depth is 0.005: real air has 0.05
	// (a clear day, seeing 100 km) to 0.15. The sky has one value for the whole Earth.
	constexpr double CleanHaze = 8.0;
	double WeatherHaze(const weather::WeatherSample& Air)
	{
		return FMath::Min(CleanHaze + 5.0 * Air.low * Air.low + 12.0 * Air.precipitation, 20.0);
	}
	TAutoConsoleVariable<float> CVarEclipseSky(TEXT("ps.EclipseSky"), 0.035f,
		TEXT("How bright the air is in the middle of a total eclipse, as a share of daylight."), ECVF_Default);
	TAutoConsoleVariable<float> CVarNightLight(TEXT("ps.NightLight"), 0.3f,
		TEXT("Brightness of moonlight on the Earth (the full Moon's) and of earthshine on the Moon (0: off)."), ECVF_Default);
	constexpr double MaxRenderDistance = 1.0e9;       // m (the default; AUniverseDirector::RenderDistance)
	constexpr double ScaledSpaceFraction = 0.5;       // of the render distance

	// Must match MaxPhysicsDeltaTime in DefaultEngine.ini: physics never simulates
	// more than this per frame, so universal time must not advance more either.
	constexpr double MaxPhysicsStep = 0.1;     // s
	constexpr double MaxRailsRealDelta = 0.1;  // s of real time per frame while on rails

	constexpr double TrajectoryRefresh = 0.25;  // real seconds between trajectory predictions
	// Below this a vessel has sunk or fallen through the surface; impacts and
	// splashdowns are handled by the vessels' own contact model.
	// The sky's sphere lies below the lowest land (the Dead Sea's shore, Hellas): the engine puts whatever
	// is under it in shadow, and whatever is on it in rounding errors.
	double AtmosphereFloorKm(astro::BodyId Body)
	{
		return Body == astro::BodyId::Mars ? 3.6 : 0.45;
	}

	constexpr double LostAltitude = -200.0;     // m
	constexpr double SiteVisibleFrom = 60000.0; // m: the launch complex is drawn from this far
	constexpr double WarpLeadSeconds = 60.0;    // warp-to-node stops this long before the burn starts

	// Below this altitude the frame rotates with the body (pad and ground stand still).
	double RotatingFrameAltitude(astro::BodyId Body)
	{
		const astro::BodyInfo& Info = astro::GetBody(Body);
		return Info.atmosphereHeight > 0.0 ? 0.7 * Info.atmosphereHeight : 0.01 * Info.meanRadius;
	}


	std::vector<astro::BodyId> ChildrenOf(astro::BodyId Body)
	{
		return astro::ChildBodies(Body);
	}

	// Frame-local state of a body's centre of mass.
	astro::FrameState ReadFrameState(UPrimitiveComponent* Body)
	{
		const FVector Velocity = Body->IsSimulatingPhysics() ? Body->GetPhysicsLinearVelocity() : FVector::ZeroVector;
		return {PlanetSim::ToAstro(Body->GetCenterOfMass()), PlanetSim::ToAstroVelocity(Velocity)};
	}

	astro::Mat3d UnrealRotationToAstro(const FQuat& Rotation)
	{
		return PlanetSim::ToAstro(Rotation).ToMatrix();
	}
}

// ---------------------------------------------------------------------------

UUniversePostPhysicsComponent::UUniversePostPhysicsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UUniversePostPhysicsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (AUniverseDirector* Director = Cast<AUniverseDirector>(GetOwner()))
	{
		Director->PostPhysicsTick(DeltaTime);
	}
}

// ---------------------------------------------------------------------------

AUniverseDirector::AUniverseDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	PostPhysics = CreateDefaultSubobject<UUniversePostPhysicsComponent>(TEXT("PostPhysics"));

	SunLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunLight"));
	SunLight->SetupAttachment(Root);
	SunLight->SetMobility(EComponentMobility::Movable);
	SunLight->bAtmosphereSunLight = true;
	// Otherwise the engine dims and reddens all sunlight by what the air does to it on the ground
	// where world Z is up - which here is anywhere: from orbit the ship, the sea and the land were
	// lit as at sunset under air lit by the noon Sun. Per pixel, each place has its own sunlight
	// (and none in the planet's shadow).
	SunLight->bPerPixelAtmosphereTransmittance = true;
	// The Sun's real angular size softens shadows; contact shadows ground small detail;
	// cascades cover a rocket close up; bright sun shafts bloom when it is in view.
	SunLight->LightSourceAngle = 0.5357f;
	SunLight->ContactShadowLength = 0.03f;
	SunLight->DynamicShadowDistanceMovableLight = 40000.0f;
	SunLight->DynamicShadowCascades = 4;
	SunLight->CascadeDistributionExponent = 2.4f;
	SunLight->bEnableLightShaftBloom = true;
	SunLight->BloomScale = UniverseDirectorPrivate::ShaftStrength;
	// The shafts come from the bright air round the Sun. Its disc is 30 times brighter than that, and
	// smeared a few steps along the rays it made a square white blob against a darker sky.
	SunLight->BloomMaxBrightness = 3.0f;
	// Clouds shade the ground, the vessel and the sky beneath them (switched on once
	// the cloud material's shaders are ready, see UpdateClouds).
	SunLight->bCastCloudShadows = false;
	SunLight->CloudShadowStrength = 1.0f;
	SunLight->CloudShadowOnSurfaceStrength = 0.82f;  // the rest is light that comes through and round the clouds
	SunLight->CloudShadowOnAtmosphereStrength = 1.0f;
	SunLight->CloudShadowExtent = 40.0f;   // km around the camera
	SunLight->CloudShadowMapResolutionScale = 4.0f;  // x 512, limited by the preset (QualitySettings)
	SunLight->bCastShadowsOnClouds = true;
	SunLight->bCastShadowsOnAtmosphere = true;

	SunLight->ForwardShadingPriority = 1;

	// Moonlight, earthshine and the red light in a lunar eclipse, on vessels: the terrain and the
	// clouds work out their own (PSNightLight), so it lights only what is in its channel.
	ShineLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("ShineLight"));
	ShineLight->SetupAttachment(Root);
	ShineLight->SetMobility(EComponentMobility::Movable);
	ShineLight->bAtmosphereSunLight = false;
	ShineLight->CastShadows = false;
	ShineLight->LightingChannels.bChannel0 = false;
	ShineLight->LightingChannels.bChannel1 = true;
	ShineLight->SetVisibility(false);

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(Root);
	Atmosphere->TransformMode = ESkyAtmosphereTransformMode::PlanetCenterAtComponentTransform;
	Atmosphere->BottomRadius = static_cast<float>(astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0 - UniverseDirectorPrivate::AtmosphereFloorKm(astro::BodyId::Earth));
	Atmosphere->AtmosphereHeight = 100.0f;                                                                      // km

	// Darkens the air in the Moon's shadow as seen from above (M_EclipseAir).
	EclipseAir = CreateDefaultSubobject<UPostProcessComponent>(TEXT("EclipseAir"));
	EclipseAir->SetupAttachment(Root);
	EclipseAir->bUnbound = true;
	EclipseAir->bEnabled = false;

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(Root);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->SourceType = ESkyLightSourceType::SLS_CapturedScene;
	// The engine blacks out the sky below world Z, which is not "down" here: the world's axes are
	// the planet's (or the ecliptic's). It took the southern or northern half of the real sky away.
	SkyLight->bLowerHemisphereIsBlack = false;

	// Earth's volumetric cloud layer is created once its material's shaders exist
	// (UpdateClouds): a cloud component with an uncompiled material trips the
	// engine's cloud shadow pass.
}

UUniverseSubsystem* AUniverseDirector::GetUniverse() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UUniverseSubsystem>() : nullptr;
}

double AUniverseDirector::GetUniversalTime() const
{
	const UUniverseSubsystem* Universe = GetUniverse();
	return Universe ? Universe->GetUniversalTime() : UUniverseSubsystem::DefaultStartTime();
}

void AUniverseDirector::InitializeAtLaunchSite(double LatitudeDeg, double LongitudeDeg)
{
	const double Latitude = FMath::DegreesToRadians(LatitudeDeg);
	const double Longitude = FMath::DegreesToRadians(LongitudeDeg);
	const astro::BodyInfo& Earth = astro::GetBody(astro::BodyId::Earth);
	ConfigureAtmosphere(astro::BodyId::Earth);
	LaunchSiteBodyFixed = astro::LatLonAltToBodyFixed(Latitude, Longitude, 0.0, Earth.meanRadius);
	LaunchSiteAxes = astro::EastNorthUp(Latitude, Longitude);
	Frame = astro::ReferenceFrame::MakeRotating(astro::BodyId::Earth, LaunchSiteBodyFixed, LaunchSiteAxes, GetUniversalTime());
	if (Fx)
	{
		Fx->ClearAll();
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = this;

	const UTerrainSubsystem* Terrains = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTerrainSubsystem>() : nullptr;
	ACelestialBodyActor* EarthActor = GetWorld()->SpawnActor<ACelestialBodyActor>(Params);
	EarthActor->Setup(astro::BodyId::Earth, Terrains ? Terrains->GetTerrain(astro::BodyId::Earth) : nullptr, FLinearColor(0.04f, 0.10f, 0.28f));
	Bodies.Add(EarthActor);

	ACelestialBodyActor* MoonActor = GetWorld()->SpawnActor<ACelestialBodyActor>(Params);
	MoonActor->Setup(astro::BodyId::Moon, Terrains ? Terrains->GetTerrain(astro::BodyId::Moon) : nullptr, FLinearColor(0.30f, 0.30f, 0.29f));
	Bodies.Add(MoonActor);

	// The other planets: colour maps where we have them, flat colours otherwise.
	const TPair<astro::BodyId, FLinearColor> Planets[] = {
		{astro::BodyId::Mercury, FLinearColor(0.42f, 0.40f, 0.38f)}, {astro::BodyId::Venus, FLinearColor(0.85f, 0.78f, 0.6f)},
		{astro::BodyId::Mars, FLinearColor(0.65f, 0.38f, 0.22f)}, {astro::BodyId::Jupiter, FLinearColor(0.78f, 0.68f, 0.55f)},
		{astro::BodyId::Saturn, FLinearColor(0.82f, 0.74f, 0.56f)}, {astro::BodyId::Uranus, FLinearColor(0.62f, 0.84f, 0.88f)},
		{astro::BodyId::Neptune, FLinearColor(0.32f, 0.46f, 0.92f)}};
	for (const TPair<astro::BodyId, FLinearColor>& Planet : Planets)
	{
		ACelestialBodyActor* Actor = GetWorld()->SpawnActor<ACelestialBodyActor>(Params);
		Actor->Setup(Planet.Key, Terrains ? Terrains->GetTerrain(Planet.Key) : nullptr, Planet.Value);
		Bodies.Add(Actor);
	}

	Sky = GetWorld()->SpawnActor<ASkyActor>(Params);
	Sky->Setup();

	Aurora = GetWorld()->SpawnActor<AAuroraActor>(Params);
	Aurora->Setup();

	LaunchPad = GetWorld()->SpawnActor<ALaunchPadActor>(Params);
	LaunchPad->Setup(astro::BodyId::Earth, Latitude, Longitude);

	Site = GetWorld()->SpawnActor<ASiteActor>(Params);
	Site->Setup(astro::BodyId::Earth, Latitude, Longitude);
	EarthActor->SetSite(*Site);

	MapView = GetWorld()->SpawnActor<AMapView>(Params);
	MapView->SetDirector(this);

	Fx = GetWorld()->SpawnActor<AFxManager>(Params);
	Fx->SetDirector(this);

	SetupWeather();
	UpdateScene();
}

void AUniverseDirector::SetupWeather()
{
	if (!Weather)
	{
		Weather = NewObject<UPlanetWeather>(this);
		Weather->Initialize(GetUniversalTime());
	}
	PlanetParameters = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/PlanetSim/Materials/MPC_PlanetSim.MPC_PlanetSim"), nullptr,
		LOAD_NoWarn | LOAD_Quiet);
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_VolumetricClouds.M_VolumetricClouds"),
			nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		CloudMaterial = UMaterialInstanceDynamic::Create(Base, this);
#if WITH_EDITOR
		// Editor builds compile shaders on demand, but the cloud shadow pass can't wait for
		// them, and nothing requests them before the clouds are drawn: compile the whole
		// shader map now (slow only the first time; a packaged game ships them compiled).
		if (UMaterial* CloudBase = Base->GetMaterial())
		{
			CloudBase->CacheShaders(EMaterialShaderPrecompileMode::Synchronous);
		}
#endif
		// Light deep inside towers: with less, their shaded sides are black from orbit and look like
		// holes in the sky from afar. (Set here, as a change in the material means 25 minutes of compiling.)
		CloudMaterial->SetScalarParameterValue(TEXT("MultiScattering"), 0.75f);
		CloudMaterial->SetScalarParameterValue(TEXT("MultiScatteringOcclusion"), 0.22f);
		CloudMaterial->SetScalarParameterValue(TEXT("Albedo"), 1.0f);
		CloudMaterial->SetTextureParameterValue(TEXT("WeatherA"), Weather->GetMapA());
		CloudMaterial->SetTextureParameterValue(TEXT("WeatherB"), Weather->GetMapB());
		// Not given to the cloud component until its shaders exist (UpdateClouds).
	}
	if (ACelestialBodyActor* EarthActor = GetBodyActor(astro::BodyId::Earth))
	{
		EarthActor->SetWeatherMap(Weather->GetMapA(), Weather->GetMapB());
	}
}

double AUniverseDirector::GetHeightAboveGround(const FVector& WorldLocation) const
{
	const ACelestialBodyActor* Actor = GetBodyActor(Frame.Body());
	if (!Actor)
	{
		return 1.0e9;
	}
	const FTransform& Body = Actor->GetRootComponent()->GetComponentTransform();
	const astro::Vec3d Local = PlanetSim::ToAstro(Body.InverseTransformVectorNoScale(WorldLocation - Body.GetLocation()));
	const double Altitude = Local.Length() - astro::GetBody(Frame.Body()).meanRadius;
	const terrain::TerrainModel* Surface = GetTerrain(Frame.Body());
	if (!Surface || Altitude > Surface->MaxSurfaceHeight() + 1000.0)
	{
		return Altitude;
	}
	const double Ground = Surface->SurfaceHeight(Local.Normalized(), Surface->Settings().finestFeature);
	return Altitude - (Surface->HasOcean() ? FMath::Max(Ground, 0.0) : Ground);
}

bool AUniverseDirector::AreCloudShadowsDrawn() const
{
	return SunCloudsMaterial && SunLight->LightFunctionMaterial == SunCloudsMaterial;
}
bool AUniverseDirector::IsCloudShadowMapOn() const
{
	return SunLight && SunLight->bCastCloudShadows;
}


bool AUniverseDirector::IsSunShadowed() const
{
	return SunLight->LightFunctionMaterial != nullptr && bBodyShadow;  // (M_SunClouds draws the clouds' too)
}

void AUniverseDirector::UpdateSunShadows(double Ut, bool bAtmosphereVisible)
{
	using namespace UniverseDirectorPrivate;
	const FVector Camera = GetCameraLocation();
	const FVector ToSun = GetSunDirection();
	const double SunDistance = (astro::BodyStateRelativeTo(Frame.Body(), astro::BodyId::Sun, Ut).position + Frame.Origin(Ut).position).Length();
	const double SunRadius = FMath::Asin(FMath::Min(astro::GetBody(astro::BodyId::Sun).meanRadius / FMath::Max(SunDistance, 1.0), 1.0));

	struct FOccluder
	{
		FVector CentreKm;
		double RadiusKm = 0.0;
		double ShareHere = 1.0;
		bool bNear = false;
	};
	TArray<FOccluder> Occluders;
	FLinearColor EarthBody(0.0f, 0.0f, 0.0f, 0.0f);
	for (const ACelestialBodyActor* Actor : Bodies)
	{
		// Bodies in scaled space are drawn where they aren't.
		if (!Actor || Actor->GetActorScale3D().X < 0.999)
		{
			continue;
		}
		FOccluder Body;
		Body.CentreKm = (Actor->GetActorLocation() - Camera) * 1e-5;
		Body.RadiusKm = astro::GetBody(Actor->GetBody()).meanRadius * 1e-3;
		const double Distance = FMath::Max(Body.CentreKm.Size(), 1e-3);
		const double Cover = FMath::Asin(FMath::Min(Body.RadiusKm / Distance, 1.0));
		const double Separation = FMath::Atan2(FVector::CrossProduct(Body.CentreKm, ToSun).Size(), FVector::DotProduct(Body.CentreKm, ToSun));
		Body.ShareHere = astro::VisibleShare(SunRadius, Cover, Separation);
		if (Actor->GetBody() == astro::BodyId::Earth)
		{
			EarthBody = FLinearColor(static_cast<float>(Body.CentreKm.X), static_cast<float>(Body.CentreKm.Y), static_cast<float>(Body.CentreKm.Z), static_cast<float>(Body.RadiusKm));
		}
		if (bAtmosphereVisible && Actor->GetBody() == AtmosphereBody)
		{
			continue;  // the sky atmosphere draws its planet's own shadow, as far as the Moon
		}
		// In its shadow or beside it: the vessel is never far from the camera.
		Body.bNear = Separation < Cover + 0.03;
		bool bOnOther = false;
		for (const ACelestialBodyActor* Other : Bodies)
		{
			if (Other && Other != Actor && Other->GetActorScale3D().X > 0.999)
			{
				const FVector From = (Other->GetActorLocation() - Actor->GetActorLocation()) * 1e-5;
				const double Along = -FVector::DotProduct(From, ToSun);
				const double Miss = (From + ToSun * Along).Size();
				bOnOther |= Along > 0.0 && Miss < Body.RadiusKm + Along * SunRadius + astro::GetBody(Other->GetBody()).meanRadius * 1e-3;
			}
		}
		if (Body.bNear || bOnOther)
		{
			Occluders.Add(Body);
		}
	}
	Occluders.Sort([](const FOccluder& A, const FOccluder& B) { return A.ShareHere < B.ShareHere; });

	// In the air, what the Moon takes from here it takes from the whole sky around: the light itself dims.
	double Here = 1.0;
	double AirHeightKm = 0.0;
	double Totality = 0.0;
	EclipseShare = 1.0;
	if (const ACelestialBodyActor* Air = bAtmosphereVisible ? GetBodyActor(AtmosphereBody) : nullptr)
	{
		// As high as this would be in real air (so are the heights below).
		const double HeightKm = ((Camera - Air->GetActorLocation()).Size() * 1e-5 - astro::GetBody(AtmosphereBody).meanRadius * 1e-3) / astro::kAirScale;
		double Share = 1.0;
		for (const FOccluder& Body : Occluders)
		{
			Share *= Body.ShareHere;
		}
		// (In the middle of it the sky is lit from outside the shadow: deep blue, as long after sunset.)
		const double InAir = 1.0 - FMath::SmoothStep(30.0, 150.0, HeightKm);
		Here = FMath::Lerp(1.0, FMath::Max(Share, static_cast<double>(CVarEclipseSky.GetValueOnGameThread())), InAir);
		Totality = InAir * FMath::Square(1.0 - FMath::SmoothStep(0.0, 0.03, Share));
		AirHeightKm = HeightKm;
		EclipseShare = FMath::Lerp(1.0, Share, InAir);
	}
	EclipseHere = Here;
	if (Sky)
	{
		Sky->HorizonGlow = static_cast<float>(Totality);
		Sky->HorizonUp = GetLocalUp(Camera);
	}
	if (FullSunlight <= 0.0f)
	{
		FullSunlight = SunLight->Intensity;
	}
	const float Intensity = FullSunlight * static_cast<float>(Here);
	if (FMath::Abs(SunLight->Intensity - Intensity) > 1e-3f * Intensity)
	{
		SunLight->SetIntensity(Intensity);
	}
	if (!SunShadowMaterial)
	{
		SunShadowMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_SunShadow.M_SunShadow"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	UMaterialInterface* Wanted = Occluders.IsEmpty() ? nullptr : SunShadowMaterial.Get();
	bBodyShadow = Wanted != nullptr;
	// From high up the cloud layer casts its own shadows (near the ground the volumetric clouds do).
	if (!bSunCloudsLoaded)
	{
		bSunCloudsLoaded = true;
		if (UMaterialInterface* SunClouds = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_SunClouds.M_SunClouds"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			SunCloudsMaterial = UMaterialInstanceDynamic::Create(SunClouds, this);
		}
	}
	const ACelestialBodyActor* CloudBody = bAtmosphereVisible && AtmosphereBody == astro::BodyId::Earth ? GetBodyActor(astro::BodyId::Earth) : nullptr;
	// Cloud shadows at every height, the same from the pad and from orbit (PlanetSimCloudShadow).
	if (SunCloudsMaterial && CloudBody && CloudBody->HasClouds())
	{
		SunCloudsMaterial->SetScalarParameterValue(TEXT("Fade"), 1.0f);
		Wanted = SunCloudsMaterial.Get();
	}
	if (SunLight->LightFunctionMaterial != Wanted)
	{
		SunLight->SetLightFunctionFadeDistance(1.0e14f);  // it would end a kilometre away
		SunLight->SetLightFunctionMaterial(Wanted);
	}

	if (!EclipseAirMaterial)
	{
		EclipseAirMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PlanetSim/Materials/M_EclipseAir.M_EclipseAir"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (EclipseAirMaterial)
		{
			EclipseAir->Settings.AddBlendable(EclipseAirMaterial.Get(), 1.0f);
		}
	}
	EclipseAir->bEnabled = EclipseAirMaterial && AtmosphereBody == astro::BodyId::Earth && !Occluders.IsEmpty() && AirHeightKm > 25.0 && !bMapActive;

	UMaterialParameterCollectionInstance* Parameters = PlanetParameters && GetWorld() ? GetWorld()->GetParameterCollectionInstance(PlanetParameters) : nullptr;
	if (!Parameters)
	{
		return;
	}
	auto ToColor = [](const FVector& V, double W) {
		return FLinearColor(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z), static_cast<float>(W));
	};
	const FOccluder None{};
	const FOccluder& A = Occluders.Num() > 0 ? Occluders[0] : None;
	const FOccluder& B = Occluders.Num() > 1 ? Occluders[1] : None;
	// (A little smaller than it is: low ground by the terminator isn't under the surface.)
	Parameters->SetVectorParameterValue(TEXT("OccluderA"), ToColor(A.CentreKm, 0.9995 * A.RadiusKm));
	Parameters->SetVectorParameterValue(TEXT("OccluderB"), ToColor(B.CentreKm, 0.9995 * B.RadiusKm));
	Parameters->SetVectorParameterValue(TEXT("EarthBody"), EarthBody);
	Parameters->SetScalarParameterValue(TEXT("SunRadius"), static_cast<float>(SunRadius));
	Parameters->SetScalarParameterValue(TEXT("EclipseHere"), static_cast<float>(Here));

	// The Moon over the Earth and the Earth over the Moon, by their phase. Thousands of times
	// weaker than sunlight: only there for a camera that is in the dark itself.
	const double Dark = (1.0 - SpaceSunlight) * (Sky ? Sky->StarVisibility : 0.0);
	const FVector EarthToMoon = PlanetSim::DirectionToUnreal(Frame.Axes(Ut).Transposed() * astro::BodyStateRelativeTo(astro::BodyId::Moon, astro::BodyId::Earth, Ut).position).GetSafeNormal();
	const double PhaseAngle = FMath::Acos(FMath::Clamp(FVector::DotProduct(EarthToMoon, -ToSun), -1.0, 1.0));  // 0: full Moon
	const double MoonPhase = FMath::Pow(10.0, -0.4 * (0.026 * FMath::RadiansToDegrees(PhaseAngle) + 4.0e-9 * FMath::Pow(FMath::RadiansToDegrees(PhaseAngle), 4.0)));
	const double EarthAngle = UE_DOUBLE_PI - PhaseAngle;  // the Earth's, from the Moon: full at new Moon
	const double EarthPhase = (FMath::Sin(EarthAngle) + (UE_DOUBLE_PI - EarthAngle) * FMath::Cos(EarthAngle)) / UE_DOUBLE_PI;
	const double Bright = CVarNightLight.GetValueOnGameThread();
	Parameters->SetVectorParameterValue(TEXT("MoonShine"), ToColor(EarthToMoon, Bright * Dark * MoonPhase));
	Parameters->SetVectorParameterValue(TEXT("EarthShine"), ToColor(-EarthToMoon, 4.0 * Bright * Dark * EarthPhase));

	// The same light on vessels, from the direction it comes from here.
	FVector From = FVector::UpVector;
	FLinearColor Light = FLinearColor::Black;
	const ACelestialBodyActor* Earth = GetBodyActor(astro::BodyId::Earth);
	const ACelestialBodyActor* Moon = GetBodyActor(astro::BodyId::Moon);
	if (Dark > 0.0 && Earth && Moon && Frame.Body() == astro::BodyId::Earth)
	{
		const FVector ToEarth = Earth->GetActorLocation() - Camera;
		const double Limb = FMath::Asin(FMath::Min(astro::GetBody(astro::BodyId::Earth).meanRadius * PlanetSim::UnrealUnitsPerMeter / FMath::Max(ToEarth.Size(), 1.0), 1.0));
		const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(ToEarth.GetSafeNormal(), EarthToMoon), -1.0, 1.0));
		From = EarthToMoon;
		Light = FLinearColor(0.8f, 0.95f, 1.15f) * static_cast<float>(Bright * Dark * MoonPhase * FMath::SmoothStep(Limb - 0.01, Limb + 0.05, Angle));
	}
	else if (Earth && Moon && Frame.Body() == astro::BodyId::Moon)
	{
		const FVector ToEarth = (Earth->GetActorLocation() - Camera).GetSafeNormal();
		const FVector ToMoon = Moon->GetActorLocation() - Camera;
		const double Limb = FMath::Asin(FMath::Min(astro::GetBody(astro::BodyId::Moon).meanRadius * PlanetSim::UnrealUnitsPerMeter / FMath::Max(ToMoon.Size(), 1.0), 1.0));
		const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(ToMoon.GetSafeNormal(), ToEarth), -1.0, 1.0));
		const double Up = FMath::SmoothStep(Limb - 0.01, Limb + 0.03, Angle);
		From = ToEarth;
		Light = FLinearColor(0.72f, 0.87f, 1.15f) * static_cast<float>(4.0 * Bright * Dark * EarthPhase * Up);
		// In the Earth's shadow: what its air bends into it (as in PSNightLight).
		const double Cover = FMath::Asin(FMath::Min(astro::GetBody(astro::BodyId::Earth).meanRadius * PlanetSim::UnrealUnitsPerMeter / FMath::Max((Earth->GetActorLocation() - Camera).Size(), 1.0), 1.0));
		const double Separation = FMath::Acos(FMath::Clamp(FVector::DotProduct(ToEarth, ToSun), -1.0, 1.0));
		const double Shadow = (1.0 - astro::VisibleShare(SunRadius, Cover, Separation)) * Up;
		if (Shadow > 0.0)
		{
			const double Depth = FMath::Clamp((Cover - SunRadius - Separation) / FMath::Max(Cover - SunRadius, 1e-5), 0.0, 1.0);
			Light += FMath::Lerp(FLinearColor(1.0f, 0.42f, 0.2f), FLinearColor(0.5f, 0.11f, 0.035f), static_cast<float>(FMath::Sqrt(Depth))) *
				static_cast<float>(Shadow * ACelestialBodyActor::EclipseEmber);
		}
	}
	const float Strength = Light.GetMax();
	ShineLight->SetVisibility(Strength > 1e-3f);
	if (Strength > 1e-3f)
	{
		ShineLight->SetWorldRotation(FRotationMatrix::MakeFromX(-From).Rotator());
		ShineLight->SetLightColor(Light / Strength, false);
		ShineLight->SetIntensity(Strength);
		for (const TObjectPtr<AVessel>& Vessel : Vessels)
		{
			TInlineComponentArray<UPrimitiveComponent*> Primitives(Vessel);
			for (UPrimitiveComponent* Primitive : Primitives)
			{
				if (!Primitive->LightingChannels.bChannel1)
				{
					Primitive->SetLightingChannels(true, true, false);
				}
			}
		}
	}
}

void AUniverseDirector::UpdateSunView()
{
	const FVector Camera = GetCameraLocation();
	const FVector ToSun = -SunLight->GetComponentTransform().GetUnitAxis(EAxis::X);
	// Planets and moons in front of the disc (0.27 degrees in radius from Earth).
	double InView = 1.0;
	for (const ACelestialBodyActor* Actor : Bodies)
	{
		if (!Actor)
		{
			continue;
		}
		const FVector ToBody = Actor->GetActorLocation() - Camera;
		const double Distance = ToBody.Size();
		const double Radius = astro::GetBody(Actor->GetBody()).meanRadius * PlanetSim::UnrealUnitsPerMeter * Actor->GetActorScale3D().X;
		if (Distance <= Radius)
		{
			continue;
		}
		const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ToBody / Distance, ToSun), -1.0, 1.0)));
		const double Limb = FMath::RadiansToDegrees(FMath::Asin(Radius / Distance));
		InView *= FMath::SmoothStep(Limb - 0.27, Limb + 0.27, Angle);
	}
	double Space = InView;
	const double BodiesLeave = InView;
	// The vessel itself.
	if (UPrimitiveComponent* Hull = GetActiveVessel())
	{
		FHitResult Hit;
		if (Hull->LineTraceComponent(Hit, Camera, Camera + ToSun * 2.0e5, FCollisionQueryParams(SCENE_QUERY_STAT(SunView), false)))
		{
			InView = 0.0;
		}
	}
	// Air: redder and dimmer near the horizon, veiled by cloud from below.
	const bool bAir = Atmosphere->IsVisible();
	FLinearColor Color = FLinearColor::White;
	double Daylight = 0.0;
	AirSunlight = 0.0;
	if (const ACelestialBodyActor* Actor = bAir ? GetBodyActor(AtmosphereBody) : nullptr)
	{
		const double RadiusKm = astro::GetBody(AtmosphereBody).meanRadius / 1000.0;
		const FVector FromCentre = Camera - Actor->GetActorLocation();
		const double HeightKm = FMath::Max(FromCentre.Size() / 1e5 - RadiusKm, 0.0);
		const double Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(FromCentre.GetSafeNormal(), ToSun), -1.0, 1.0)));
		const double AirKm = HeightKm / astro::kAirScale;  // as high as this would be in real air
		const double AirAbove = FMath::Exp(-AirKm / 10.0);
		AirSunlight = AtmosphereBody == astro::BodyId::Earth ? FMath::SmoothStep(4.0, 20.0, Elevation) * AirAbove : 0.0;
		Space *= FMath::SmoothStep(45.0, 100.0, AirKm);
		// A camera set for a sunlit Earth shows no stars until the sky above is nearly black.
		Daylight = FMath::SmoothStep(-9.0, -1.0, Elevation) * FMath::Exp(-FMath::Square(AirKm / 45.0));
		const double Low = FMath::Exp(-FMath::Max(Elevation, 0.0) / 5.0) * AirAbove;  // 1 with the Sun on the horizon
		Color = FMath::Lerp(FLinearColor::White, FLinearColor(1.0f, 0.5f, 0.18f), static_cast<float>(Low));
		InView *= FMath::Lerp(1.0, 0.45, AirAbove);
		// (Our own clouds say on the screen what they hide: M_SunGlare.)
		if (AtmosphereBody == astro::BodyId::Earth && Weather && HeightKm < 12.0 && !UPlanetClouds::IsOn())
		{
			const FTransform& Earth = Actor->GetRootComponent()->GetComponentTransform();
			const astro::LatLonAlt Here = astro::BodyFixedToLatLonAlt(PlanetSim::ToAstro(Earth.InverseTransformVectorNoScale(FromCentre)), RadiusKm * 1000.0);
			const weather::WeatherSample Above = Weather->Sample(FMath::RadiansToDegrees(Here.latitude), FMath::RadiansToDegrees(Here.longitude));
			InView *= 1.0 - 0.85 * (HeightKm < 4.0 ? Above.TotalCover() : Above.high);
		}
	}
	SunInView = FMath::Lerp(SunInView, InView, FMath::Clamp((GetWorld() ? GetWorld()->GetDeltaSeconds() : 1.0f) * 10.0f, 0.0f, 1.0f));
	SpaceSunlight = Space;
	Sky->bAtmosphereDrawsSun = bAir;
	Daylight *= FMath::SmoothStep(0.0, 0.02, EclipseShare);  // stars come out in a total eclipse
	// The corona is a millionth as bright as the Sun: seen when a body hides all of the disc.
	Sky->Corona = static_cast<float>(FMath::Pow(1.0 - BodiesLeave, 8.0) * (1.0 - Daylight));
	Sky->StarVisibility = static_cast<float>(1.0 - Daylight);
	Sky->SunGlare = static_cast<float>(SunInView);
	Sky->SunGlareColor = Color;
}

void AUniverseDirector::SetWorldParameter(FName Name, float Value)
{
	if (PlanetParameters && GetWorld())
	{
		if (UMaterialParameterCollectionInstance* Parameters = GetWorld()->GetParameterCollectionInstance(PlanetParameters))
		{
			Parameters->SetScalarParameterValue(Name, Value);
		}
	}
}

void AUniverseDirector::UpdateClouds(double Ut, bool bAtmosphereVisible)
{
	if (!Weather)
	{
		return;
	}
	Weather->Update(Ut);
	const ACelestialBodyActor* EarthActor = GetBodyActor(astro::BodyId::Earth);
	// For the terrain's and clouds' twilight: the Sun's direction, and how far the camera
	// itself is into twilight (the sky light is captured there).
	if (PlanetParameters && GetWorld())
	{
		if (UMaterialParameterCollectionInstance* Parameters = GetWorld()->GetParameterCollectionInstance(PlanetParameters))
		{
			const FVector ToSun = -SunLight->GetComponentTransform().GetUnitAxis(EAxis::X);
			Parameters->SetVectorParameterValue(TEXT("SunDirection"), FLinearColor(static_cast<float>(ToSun.X), static_cast<float>(ToSun.Y), static_cast<float>(ToSun.Z), 0.0f));
			const FVector Camera = GetCameraLocation();
			double DipDeg = 0.0;
			if (EarthActor && AtmosphereBody == astro::BodyId::Earth)
			{
				const double RadiusCm = astro::GetBody(astro::BodyId::Earth).meanRadius * 100.0;
				const double DistanceCm = (Camera - EarthActor->GetActorLocation()).Size();
				DipDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(RadiusCm / FMath::Max(DistanceCm, RadiusCm), 0.0, 1.0)));
			}
			const double ElevationDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(GetLocalUp(Camera), ToSun), -1.0, 1.0))) + DipDeg;
			Parameters->SetScalarParameterValue(TEXT("CameraTwilight"), static_cast<float>(ElevationDeg >= 0.0 ? 1.0 : FMath::Exp(ElevationDeg / 1.5)));
			// Light shafts streak from every bright pixel towards the Sun's place on screen: with
			// the Sun behind the Earth they drew grey beams from the city lights.
			const bool bSunHidden = EarthActor && AtmosphereBody == astro::BodyId::Earth && ElevationDeg < -0.5;
			// And they need haze: they fade out with it.
			const ACelestialBodyActor* AirActor = bAtmosphereVisible ? GetBodyActor(AtmosphereBody) : nullptr;
			const double AirHeightKm = AirActor ? (Camera - AirActor->GetActorLocation()).Size() / 1e5 - astro::GetBody(AtmosphereBody).meanRadius / 1000.0 : 1e9;
			const double Shafts = bSunHidden ? 0.0 : PlanetSimQuality::SunShafts(AirHeightKm);
			const bool bShafts = Shafts > 0.0;
			if (SunLight->bEnableLightShaftBloom != bShafts)
			{
				SunLight->SetEnableLightShaftBloom(bShafts);
			}
			if (bShafts)
			{
				SunLight->SetBloomScale(static_cast<float>(UniverseDirectorPrivate::ShaftStrength * Shafts));
			}
			// Keeps the colour in bright city centres (1 burns them out); PsWorldParam overrides it.
			if (!bCityLightsSet)
			{
				bCityLightsSet = true;
				Parameters->SetScalarParameterValue(TEXT("CityLights"), 0.6f);
			}
		}
	}
	const bool bEarthAir = bAtmosphereVisible && AtmosphereBody == astro::BodyId::Earth && EarthActor && CloudMaterial;
	VolumetricCloudFade = 0.0f;
	if (bEarthAir)
	{
		// The volumetric layer, handing over to the far cloud shell when the Earth is small.
		const FTransform& Earth = EarthActor->GetRootComponent()->GetComponentTransform();
		const double RadiusKm = astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0;
		const double CameraAltitudeKm = (GetCameraLocation() - Earth.GetLocation()).Size() / 1e5 - RadiusKm;
		VolumetricCloudFade = 1.0f - static_cast<float>(ACelestialBodyActor::CloudShellShare(CameraAltitudeKm));
		if (PlanetParameters)
		{
			if (UMaterialParameterCollectionInstance* Parameters = GetWorld()->GetParameterCollectionInstance(PlanetParameters))
			{
				const FVector Centre = Earth.GetLocation();
				auto Axis = [](const FVector& V) { return FLinearColor(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z), 0.0f); };
				Parameters->SetVectorParameterValue(TEXT("EarthCentre"), Axis(Centre));
				Parameters->SetVectorParameterValue(TEXT("EarthAxisX"), Axis(Earth.GetUnitAxis(EAxis::X)));
				Parameters->SetVectorParameterValue(TEXT("EarthAxisY"), Axis(Earth.GetUnitAxis(EAxis::Y)));
				Parameters->SetVectorParameterValue(TEXT("EarthAxisZ"), Axis(Earth.GetUnitAxis(EAxis::Z)));
				Parameters->SetScalarParameterValue(TEXT("EarthRadiusKm"), static_cast<float>(RadiusKm));
				// Wraps every four days (lightning timing only).
				Parameters->SetScalarParameterValue(TEXT("CloudTime"), static_cast<float>(FMath::Fmod(Ut, 4.0 * 86400.0)));
				// The clouds drift as one with the wind where the camera is (see Clouds.ush).
				const FVector Local = Earth.InverseTransformVectorNoScale(GetCameraLocation() - Centre);
				const astro::LatLonAlt Here = astro::BodyFixedToLatLonAlt(PlanetSim::ToAstro(Local), astro::GetBody(astro::BodyId::Earth).meanRadius);
				const weather::WeatherSample Air = Weather->Sample(FMath::RadiansToDegrees(Here.latitude), FMath::RadiansToDegrees(Here.longitude));
				const double SinLat = FMath::Sin(Here.latitude), CosLat = FMath::Cos(Here.latitude);
				const double SinLon = FMath::Sin(Here.longitude), CosLon = FMath::Cos(Here.longitude);
				const FVector East(-SinLon, CosLon, 0.0), North(-SinLat * CosLon, -SinLat * SinLon, CosLat);  // body-fixed
				const FVector Wind = East * Air.windEast + North * Air.windNorth;  // m/s
				HazeHere = static_cast<float>(FMath::Lerp(UniverseDirectorPrivate::WeatherHaze(Air), UniverseDirectorPrivate::CleanHaze, FMath::SmoothStep(3.0, 13.0, CameraAltitudeKm)));
				// Under a deck of low clouds (0..1), and not up through it.
				const double DeckBase = Air.cloudBase * astro::kAirScale;  // the clouds' heights scale with the air's
				UnderDeck = FMath::SmoothStep(0.45, 0.65, Air.low) * (1.0 - FMath::SmoothStep(DeckBase - 0.1, DeckBase + 0.5, CameraAltitudeKm));
				if (Wind.Size() > 0.5)
				{
					CloudWindDirection = Wind.GetSafeNormal();
				}
				GroundWindWorld = Earth.TransformVectorNoScale(PlanetSim::DirectionToUnreal(astro::Vec3d(CloudWindDirection.X, CloudWindDirection.Y, CloudWindDirection.Z)))
					* (100.0 * FMath::Max(Air.surfaceWind, 1.5) * (1.0 - FMath::SmoothStep(2.0, 12.0, CameraAltitudeKm)));
				if (CloudDriftUt >= 0.0)
				{
					constexpr double WrapKm = 5400.0;  // where every noise of the clouds repeats (see Clouds.ush)
					CloudDriftKm += Wind * ((Ut - CloudDriftUt) * 0.001);
					CloudDriftKm = FVector(FMath::Fmod(CloudDriftKm.X, WrapKm), FMath::Fmod(CloudDriftKm.Y, WrapKm), FMath::Fmod(CloudDriftKm.Z, WrapKm));
				}
				CloudDriftUt = Ut;
				// The cloud shadow map sits on the ground below the camera; it reaches further
				// from higher up (in steps, since each change remakes the light).
				static const double ExtentKm[] = {40.0, 80.0, 160.0, 250.0};
				const double WantedKm = FMath::Clamp(40.0 + 0.8 * CameraAltitudeKm, 40.0, 250.0);
				for (int32 Step = 0; Step < 4; ++Step)
				{
					if (WantedKm <= ExtentKm[Step] * 1.15 || Step == 3)
					{
						const bool bShrinking = ExtentKm[Step] < SunLight->CloudShadowExtent;
						if (ExtentKm[Step] != SunLight->CloudShadowExtent && (!bShrinking || WantedKm < ExtentKm[Step]))
						{
							SunLight->CloudShadowExtent = static_cast<float>(ExtentKm[Step]);
							SunLight->MarkRenderStateDirty();
						}
						break;
					}
				}
				Parameters->SetVectorParameterValue(TEXT("CloudShadowCentre"), Axis(FVector(Local.X, -Local.Y, Local.Z).GetSafeNormal() * RadiusKm));
				Parameters->SetScalarParameterValue(TEXT("CloudShadowExtentKm"), SunLight->CloudShadowExtent);
				Parameters->SetVectorParameterValue(TEXT("CloudDrift"), Axis(CloudDriftKm));
				Parameters->SetVectorParameterValue(TEXT("CloudWindDir"), Axis(CloudWindDirection));
				// Its place comes with the maps, once a minute: glide there, unless it is another one.
				const uint64 ShownCyclone = CloudCycloneId;
				const FVector4 Cyclone = Weather->NearestCyclone(FVector(Local.X, -Local.Y, Local.Z).GetSafeNormal(), CloudCycloneId);
				const bool bSameCyclone = CloudCycloneId == ShownCyclone && (Cyclone - CloudCyclone).Size3() < 5.0 * astro::kUniverseScale;
				CloudCyclone = bSameCyclone ? CloudCyclone + (Cyclone - CloudCyclone) * FMath::Min(GetWorld()->GetDeltaSeconds() * 0.5, 1.0) : Cyclone;
				Parameters->SetVectorParameterValue(TEXT("CloudCyclone"), FLinearColor(static_cast<float>(CloudCyclone.X), static_cast<float>(CloudCyclone.Y),
					static_cast<float>(CloudCyclone.Z), static_cast<float>(CloudCyclone.W)));
			}
		}
		CloudMaterial->SetScalarParameterValue(TEXT("Fade"), VolumetricCloudFade);
		// The noise is blurred to what a pixel of the clouds covers: they are reconstructed at
		// half resolution.
		if (const APlayerController* Player = GetWorld()->GetFirstPlayerController(); Player && Player->PlayerCameraManager)
		{
			int32 Width = 0, Height = 0;
			Player->GetViewportSize(Width, Height);
			const double HalfAngle = FMath::DegreesToRadians(0.5 * Player->PlayerCameraManager->GetFOVAngle());
			CloudMaterial->SetScalarParameterValue(TEXT("PixelAngle"), static_cast<float>(4.0 * FMath::Tan(HalfAngle) / FMath::Max(Width, 640)));
		}
		PlanetSimQuality::UpdateCloudView(CameraAltitudeKm);
		if (Clouds)
		{
			Clouds->SetTracingMaxDistance(PlanetSimQuality::CloudTraceDistanceKm(UnderDeck));  // follows the preset
			// Above the layer, and more so from orbit, rays cross it steeply (a shorter path): fewer
			// samples per ray. At 25 km over a storm field 64 look like 128 and save 7 ms (GTX 1060).
			Clouds->SetViewSampleCountScale(PlanetSimQuality::CloudSampleScale(UnderDeck) *
				static_cast<float>(FMath::Lerp(1.0, 0.5, FMath::SmoothStep(12.0, 22.0, CameraAltitudeKm)) *
					FMath::Lerp(1.0, 0.46, FMath::SmoothStep(20.0, 250.0, CameraAltitudeKm))));
			Clouds->SetShadowViewSampleCountScale(PlanetSimQuality::CloudShadowSampleScale() *
				static_cast<float>(FMath::Lerp(1.0, 0.54, FMath::SmoothStep(20.0, 300.0, CameraAltitudeKm))));
			Clouds->SetShadowTracingDistance(PlanetSimQuality::CloudShadowTraceKm());
			Clouds->SetStopTracingTransmittanceThreshold(PlanetSimQuality::CloudStopTransmittance());
		}
	}
	// The cloud renderer must not see the material before its shaders exist: while they
	// compile it falls back to a surface material, which its shadow pass asserts against.
	bool bShadersReady = bCloudMaterialAttached;
	if (!bCloudMaterialAttached && CloudMaterial && GetWorld() && !UPlanetClouds::IsOn())
	{
		const EShaderPlatform Platform = GetWorld()->Scene ? GetWorld()->Scene->GetShaderPlatform() : GMaxRHIShaderPlatform;
		const FMaterialResource* Resource = CloudMaterial->GetMaterialResource(Platform);
		bShadersReady = Resource && Resource->GetGameThreadShaderMap() && Resource->IsCompilationFinished() && Resource->GetCompileErrors().Num() == 0;
		CloudReadiness = FString::Printf(TEXT("resource %d map %d finished %d complete %d errors %d"), Resource ? 1 : 0,
			Resource && Resource->GetGameThreadShaderMap() ? 1 : 0, Resource && Resource->IsCompilationFinished() ? 1 : 0,
			Resource && Resource->IsGameThreadShaderMapComplete() ? 1 : 0, Resource ? Resource->GetCompileErrors().Num() : -1);
		if (bShadersReady)
		{
			bCloudMaterialAttached = true;
			// Earth's volumetric cloud layer (M_VolumetricClouds, fed by WeatherCore). The
			// engine puts it on the sky atmosphere's planet, so it moves with the atmosphere.
			Clouds = NewObject<UVolumetricCloudComponent>(this, TEXT("Clouds"));
			Clouds->SetupAttachment(Root);
			Clouds->LayerBottomAltitude = static_cast<float>(0.05 + UniverseDirectorPrivate::AtmosphereFloorKm(astro::BodyId::Earth));  // km above the sky's sphere
			Clouds->LayerHeight = static_cast<float>(16.8 * astro::kAirScale);  // up to the tropical tropopause (CloudVolume.ush)
			Clouds->TracingStartMaxDistance = 1.0e6f;   // km: from however far they are drawn
			Clouds->TracingMaxDistance = PlanetSimQuality::CloudTraceDistanceKm();  // km traced inside the layer
			Clouds->ShadowTracingDistance = 12.0f;      // km
			Clouds->bUsePerSampleAtmosphericLightTransmittance = true;  // sunset light inside the clouds
			Clouds->SkyLightCloudBottomOcclusion = 0.6f;
			Clouds->SetMaterial(CloudMaterial);
			Clouds->RegisterComponent();
			// No cloud shadow map: the clouds shade the ground and craft through the Sun's light
			// function (M_SunClouds, below), drawn from the field the clouds are made of. The
			// engine's map cost 3.5 ms on Medium in a forest view.
			UE_LOG(LogPlanetSim, Log, TEXT("Clouds: shaders ready, volumetric clouds on"));
		}
		if (Resource && Resource->GetCompileErrors().Num() > 0 && !bCloudErrorLogged)
		{
			bCloudErrorLogged = true;
			for (const FString& Error : Resource->GetCompileErrors())
			{
				UE_LOG(LogPlanetSim, Error, TEXT("M_VolumetricClouds: %s"), *Error);
			}
		}
	}
	if (Clouds)
	{
		Clouds->SetVisibility(bEarthAir && VolumetricCloudFade > 0.0f && !UPlanetClouds::IsOn());
	}
	if (UPlanetClouds::IsOn() && bEarthAir && !NearClouds)
	{
		NearClouds = NewObject<UPlanetClouds>(this);
	}
	if (NearClouds)
	{
		NearClouds->Update(*this, *Weather, EarthActor ? EarthActor->GetRootComponent()->GetComponentTransform() : FTransform::Identity,
			astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0, Ut, UPlanetClouds::IsOn() && bEarthAir ? VolumetricCloudFade : 0.0f);
		if (SunCloudsMaterial)
		{
			NearClouds->Shade(*SunCloudsMaterial);
		}
		// The sky light is captured from a sky without them: under a deck it is dimmer and grey.
		const FLinearColor Ambient = NearClouds->GetAmbient();
		if (!Ambient.Equals(SkyLight->GetLightColor(), 0.004f))
		{
			SkyLight->SetLightColor(Ambient);
		}
	}
	// A line about the clouds for logs and screenshots: every 10 s of real time while the
	// shaders compile, every 30 s after.
	CloudLogTimer -= GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0f;
	if (CloudLogTimer <= 0.0f && EarthActor)
	{
		const bool bOurs = UPlanetClouds::IsOn();
		CloudLogTimer = bOurs || bCloudMaterialAttached ? 30.0f : 10.0f;
		const FTransform& Earth = EarthActor->GetRootComponent()->GetComponentTransform();
		const FVector Local = Earth.InverseTransformVectorNoScale(GetCameraLocation() - Earth.GetLocation());
		const astro::LatLonAlt Here = astro::BodyFixedToLatLonAlt(PlanetSim::ToAstro(Local), astro::GetBody(astro::BodyId::Earth).meanRadius);
		const weather::WeatherSample Overhead = Weather->Sample(FMath::RadiansToDegrees(Here.latitude), FMath::RadiansToDegrees(Here.longitude));
		if (!bOurs && !bCloudMaterialAttached)
		{
			UE_LOG(LogPlanetSim, Log, TEXT("Clouds: waiting for shaders (%s)"), *CloudReadiness);
		}
		UE_LOG(LogPlanetSim, Log, TEXT("Clouds: shown %d (ready %d, fade %.2f), maps built %d; overhead at %.1f, %.1f: low %.2f depth %.2f mid %.2f high %.2f base %.1f km"),
			(bOurs ? NearClouds && NearClouds->IsShown() : Clouds && Clouds->IsVisible()) ? 1 : 0, (bOurs ? NearClouds && NearClouds->IsReady() : bShadersReady) ? 1 : 0, VolumetricCloudFade, Weather->GetBuildCount(), FMath::RadiansToDegrees(Here.latitude),
			FMath::RadiansToDegrees(Here.longitude), Overhead.low, Overhead.convective, Overhead.mid, Overhead.high, Overhead.cloudBase);
	}
}

FVector AUniverseDirector::GetSunDirection() const
{
	return -SunLight->GetComponentTransform().GetUnitAxis(EAxis::X);
}

bool AUniverseDirector::IsSceneReady() const
{
	for (const ACelestialBodyActor* Body : Bodies)
	{
		if (Body && Body->GetPendingBuildCount() > 0)
		{
			return false;
		}
	}
	return (bCloudMaterialAttached || UPlanetClouds::IsOn() || Frame.Body() != astro::BodyId::Earth) && (!NearClouds || NearClouds->IsReady());
}

void AUniverseDirector::BeginPlay()
{
	Super::BeginPlay();
	// Bodies can be far away; their positions are managed here, not by world bounds.
	GetWorldSettings()->bEnableWorldBoundsChecks = false;
	UpdateScene();
}

// --- Vessels -----------------------------------------------------------------------

AVessel* AUniverseDirector::SpawnVesselFromCraft(const vessel::PartCatalog& Catalog, vessel::Craft Craft, const FTransform& Transform)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVessel* Vessel = GetWorld()->SpawnActor<AVessel>(AVessel::StaticClass(), Transform, Params);
	if (!Vessel)
	{
		return nullptr;
	}
	Vessel->SetDirector(this);
	Vessel->InitializeFromCraft(Catalog, MoveTemp(Craft));
	Vessels.Add(Vessel);
	RegisterPhysicsBody(Vessel->GetHull());
	return Vessel;
}

AVessel* AUniverseDirector::SpawnVesselOnPad(const FString& CraftName)
{
	const UPartCatalogSubsystem* Parts = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>() : nullptr;
	if (!Parts)
	{
		return nullptr;
	}
	vessel::Craft Craft;
	FString Error;
	if (!Parts->LoadCraft(CraftName, Craft, Error))
	{
		UE_LOG(LogPlanetSim, Error, TEXT("Cannot load craft '%s': %s"), *CraftName, *Error);
		StatusMessage = FString::Printf(TEXT("Cannot load craft '%s': %s"), *CraftName, *Error);
		return nullptr;
	}
	LaunchCraftName = CraftName;
	vessel::StowLegs(Craft, Parts->GetCatalog());
	const vessel::VesselModel Model(Parts->GetCatalog(), Craft);
	// Stand the craft on the pad: its lowest point just above the pad's top.
	const double Height = ALaunchPadActor::TopHeight - Model.MinZ() + 0.05;
	// The pad frame's axes are east-north-up, so the craft's local +X (its belly on
	// the navball) faces east: W pitches the nose over to the east and the navball
	// shows a level horizon once the gravity turn is under way.
	AVessel* Vessel = SpawnVesselFromCraft(Parts->GetCatalog(), MoveTemp(Craft),
		FTransform(FQuat::Identity, PlanetSim::ToUnreal(astro::Vec3d(0.0, 0.0, Height))));
	if (Vessel)
	{
		SetActive(Vessel);
		if (Vessel->GetAirplane())
		{
			PlaceActivePlaneOnRunway();
		}
	}
	return Vessel;
}

void AUniverseDirector::PlaceActivePlaneOnRunway()
{
	if (!ActiveVesselActor || !ActiveVesselActor->GetAirplane())
	{
		return;
	}
	// So high that each wheel stands on the paving as it does under the plane's weight.
	double Stands = 1.0;
	for (const vessel::Airplane::Wheel& Wheel : ActiveVesselActor->GetAirplane()->GetPlane().Wheels())
	{
		Stands = Wheel.contact.x - ActiveVesselActor->GetMassProperties().centerOfMass.x;
	}
	PlaceActivePlane(PlanetSim::Runway::Place(-0.5 * PlanetSim::Runway::Length + 150.0), PlanetSim::Runway::Lift + Stands, 0.0);
	FVesselAirplane& Plane = *ActiveVesselActor->GetAirplane();
	ActiveVesselActor->SetThrottle(0.0f);
	ActiveVesselActor->SetLegs(true);
	Plane.SetParkingBrake(true);
	Plane.SetFlaps(1);
	StatusMessage = FString::Printf(TEXT("Runway 09. Throttle up with %s, or %s for all of it. Ease the nose up at 70 m/s."), *PlanetSimKeys::Label(EPlanetSimKey::ThrottleUp),
		*PlanetSimKeys::Label(EPlanetSimKey::ThrottleFull));
}

void AUniverseDirector::PlaceActivePlaneInFlight(double HeightAboveGround, double Speed)
{
	if (!ActiveVesselActor || !ActiveVesselActor->GetAirplane())
	{
		return;
	}
	PlaceActivePlane(PlanetSim::Runway::Place(-0.5 * PlanetSim::Runway::Length), HeightAboveGround, Speed);
	FVesselAirplane& Plane = *ActiveVesselActor->GetAirplane();
	ActiveVesselActor->SetLegs(false);
	Plane.SetParkingBrake(false);
	Plane.SetFlaps(0);
}

void AUniverseDirector::PlaceActivePlaneOnApproach(double Out)
{
	if (!ActiveVesselActor || !ActiveVesselActor->GetAirplane())
	{
		return;
	}
	// Down 3 degrees towards the marks 300 m behind the runway's near end.
	constexpr double Slope = 3.0;
	const double Mark = -0.5 * PlanetSim::Runway::Length + 300.0;
	const astro::Vec3d Here = PlanetSim::Runway::Place(Mark - Out);
	const terrain::TerrainModel* Surface = GetTerrain(astro::BodyId::Earth);
	const double Ground = Surface ? Surface->SurfaceHeight(Here, Surface->Settings().finestFeature) : 0.0;
	PlaceActivePlane(Here, PlanetSim::Runway::Height - Ground + 2.0 + Out * FMath::Tan(FMath::DegreesToRadians(Slope)), 82.0, -Slope, 4.0);
	FVesselAirplane& Plane = *ActiveVesselActor->GetAirplane();
	ActiveVesselActor->SetLegs(true);
	Plane.SetParkingBrake(false);
	Plane.SetFlaps(FVesselAirplane::FlapStops);
}

void AUniverseDirector::RestartPlane(EPlaneStart Start)
{
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Start]() {
		RelaunchCraft();
		if (!ActiveVesselActor || !ActiveVesselActor->GetAirplane() || Start == EPlaneStart::Runway)
		{
			return;
		}
		if (Start == EPlaneStart::Air)
		{
			PlaceActivePlaneInFlight(1000.0, 180.0);
			ActiveVesselActor->SetThrottle(0.6f);
			StatusMessage = TEXT("1000 m up, heading east. The runway is behind you.");
		}
		else
		{
			PlaceActivePlaneOnApproach();
			ActiveVesselActor->SetThrottle(0.4f);
			StatusMessage = TEXT("5 km to the runway. Keep 75 to 80 m/s, sink 4 m/s, and raise the nose just above the ground.");
		}
	}));
}

void AUniverseDirector::PlaceActivePlane(const astro::Vec3d& Direction, double Height, double Speed, double Path, double Nose)
{
	UPrimitiveComponent* Hull = GetActiveVessel();
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();
	const double Ut = GetUniversalTime();
	const astro::BodyInfo& Info = astro::GetBody(astro::BodyId::Earth);
	const astro::LatLonAlt Where = astro::BodyFixedToLatLonAlt(Direction, 1.0);
	const terrain::TerrainModel* Surface = GetTerrain(astro::BodyId::Earth);
	const double Ground = Surface ? Surface->SurfaceHeight(Direction, Surface->Settings().finestFeature) : 0.0;
	Frame = astro::ReferenceFrame::MakeRotating(astro::BodyId::Earth, Direction * (Info.meanRadius + Ground + Height), astro::EastNorthUp(Where.latitude, Where.longitude), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();
	if (!Hull->IsSimulatingPhysics())
	{
		ActiveVesselActor->ResumePhysics();
	}
	// Nose (+z) along the runway (east, but for the little its straight line turns), belly (+x) down, left wing (+y) north.
	const astro::Vec3d Line = astro::EastNorthUp(Where.latitude, Where.longitude).Transposed() * PlanetSim::Runway::AlongIt();
	const astro::Vec3d Ahead = astro::Vec3d(Line.x, Line.y, 0.0).Normalized(), Left(-Ahead.y, Ahead.x, 0.0), Above(0.0, 0.0, 1.0);
	astro::FrameState State;
	const double Climb = FMath::DegreesToRadians(Path), Up = FMath::DegreesToRadians(Nose);
	State.velocity = (Ahead * FMath::Cos(Climb) + Above * FMath::Sin(Climb)) * Speed;
	PlaceBody(Hull, State, PlanetSim::RotationToUnreal(astro::Mat3d::FromColumns(Ahead * FMath::Sin(Up) - Above * FMath::Cos(Up), Left, Ahead * FMath::Cos(Up) + Above * FMath::Sin(Up))));
	Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	ActiveVesselActor->ApplyMassProperties();
	UpdateScene();
}

FVector AUniverseDirector::GetFreeAcceleration(const AVessel& Vessel) const
{
	return PlanetSim::DirectionToUnreal(Frame.Acceleration(UniverseDirectorPrivate::ReadFrameState(Vessel.GetHull()), GetUniversalTime()));
}

void AUniverseDirector::SetActive(AVessel* Vessel)
{
	ActiveVesselActor = Vessel;
	InvalidateTrajectory();
	if (Vessel)
	{
		if (APlayerController* PlayerController = GetWorld()->GetFirstPlayerController())
		{
			if (PlayerController->GetPawn() != Vessel)
			{
				PlayerController->Possess(Vessel);
			}
			if (bMapActive && MapView)
			{
				PlayerController->SetViewTarget(MapView);
			}
		}
	}
}

void AUniverseDirector::DestroyVessel(AVessel* Vessel)
{
	if (!Vessel)
	{
		return;
	}
	UnregisterPhysicsBody(Vessel->GetHull());
	Vessels.Remove(Vessel);
	if (ActiveVesselActor == Vessel)
	{
		ActiveVesselActor = nullptr;
	}
	Vessel->Destroy();
}

void AUniverseDirector::RelaunchCraft()
{
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	ExitRails();
	for (AVessel* Vessel : TArray<TObjectPtr<AVessel>>(Vessels))
	{
		DestroyVessel(Vessel);
	}
	Frame = astro::ReferenceFrame::MakeRotating(astro::BodyId::Earth, LaunchSiteBodyFixed, LaunchSiteAxes, GetUniversalTime());
	if (Fx)
	{
		Fx->ClearAll();
	}
	SpawnVesselOnPad(LaunchCraftName);
	UpdateScene();
}

int32 AUniverseDirector::GetPackedVesselCount() const
{
	int32 Count = 0;
	for (const AVessel* Vessel : Vessels)
	{
		Count += (Vessel && Vessel->Rails.bPacked) ? 1 : 0;
	}
	return Count;
}

void AUniverseDirector::SwitchToAdjacentVessel(int32 Direction)
{
	if (Vessels.Num() < 2)
	{
		return;
	}
	const int32 Current = Vessels.IndexOfByKey(ActiveVesselActor);
	const int32 Next = ((Current < 0 ? 0 : Current) + Direction + Vessels.Num()) % Vessels.Num();
	SwitchToVessel(Vessels[Next]);
}

void AUniverseDirector::SwitchToVessel(AVessel* Destination)
{
	using namespace UniverseDirectorPrivate;
	if (!Destination || Destination == ActiveVesselActor)
	{
		return;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	if (Destination->Rails.bPacked)
	{
		// Move the frame to the target: pack everything else first, then centre on it.
		const double Ut = GetUniversalTime();
		for (AVessel* Vessel : Vessels)
		{
			if (Vessel && Vessel != Destination && !Vessel->Rails.bPacked)
			{
				PackVessel(Vessel);
			}
		}
		const astro::StateVector State = Destination->Rails.Orbit.StateAt(Ut);
		astro::ReferenceFrame NewFrame = astro::ReferenceFrame::MakeFreeFall(Destination->Rails.Body, State, Frame.Axes(Ut), Ut);
		if (State.position.Length() - astro::GetBody(Destination->Rails.Body).meanRadius < RotatingFrameAltitude(Destination->Rails.Body))
		{
			NewFrame = NewFrame.Switched(astro::FrameMode::Rotating, astro::FrameState(), Ut);
		}
		Frame = NewFrame;
		if (Fx)
		{
			Fx->ClearAll();
		}
		UnpackVessel(Destination);
	}
	SetActive(Destination);
	UpdateScene();
}

void AUniverseDirector::RegisterPhysicsBody(UPrimitiveComponent* Body)
{
	if (Body)
	{
		PhysicsBodies.AddUnique(Body);
		Body->SetEnableGravity(false);
	}
}

void AUniverseDirector::UnregisterPhysicsBody(UPrimitiveComponent* Body)
{
	PhysicsBodies.Remove(Body);
}

UPrimitiveComponent* AUniverseDirector::GetActiveVessel() const
{
	return ActiveVesselActor ? ActiveVesselActor->GetHull() : nullptr;
}

void AUniverseDirector::PlaceBody(UPrimitiveComponent* Body, const astro::FrameState& CentreOfMass, const FQuat& Rotation)
{
	// Keep the component origin at the same offset from the centre of mass, rotated.
	const FVector Offset = Body->GetComponentLocation() - Body->GetCenterOfMass();
	const FQuat Delta = Rotation * Body->GetComponentQuat().Inverse();
	Body->SetWorldLocationAndRotation(PlanetSim::ToUnreal(CentreOfMass.position) + Delta.RotateVector(Offset), Rotation, false, nullptr,
		ETeleportType::TeleportPhysics);
	if (Body->IsSimulatingPhysics())
	{
		Body->SetPhysicsLinearVelocity(PlanetSim::ToUnrealVelocity(CentreOfMass.velocity));
	}
}

void AUniverseDirector::PackVessel(AVessel* Vessel)
{
	UPrimitiveComponent* Hull = Vessel->GetHull();
	const double Ut = GetUniversalTime();
	const astro::StateVector State = Frame.ToBci(UniverseDirectorPrivate::ReadFrameState(Hull), Ut);
	Vessel->Rails.bPacked = true;
	Vessel->Rails.Body = Frame.Body();
	Vessel->Rails.Orbit = astro::Orbit::FromStateVector(State, astro::GetBody(Frame.Body()).mu, Ut);
	Vessel->Rails.AttitudeBci = astro::Quatd::FromMatrix(Frame.Axes(Ut) * UniverseDirectorPrivate::UnrealRotationToAstro(Hull->GetComponentQuat()));
	Hull->SetSimulatePhysics(false);
	Vessel->SetActorHiddenInGame(true);
	Vessel->SetActorEnableCollision(false);
	UnregisterPhysicsBody(Hull);
}

void AUniverseDirector::UnpackVessel(AVessel* Vessel)
{
	UPrimitiveComponent* Hull = Vessel->GetHull();
	const double Ut = GetUniversalTime();
	astro::StateVector State = Vessel->Rails.Orbit.StateAt(Ut);
	if (Vessel->Rails.Body != Frame.Body())
	{
		const astro::StateVector Offset = astro::BodyStateRelativeTo(Vessel->Rails.Body, Frame.Body(), Ut);
		State.position += Offset.position;
		State.velocity += Offset.velocity;
	}
	const astro::FrameState Local = Frame.FromBci(State, Ut);
	const astro::Mat3d LocalRotation = Frame.Axes(Ut).Transposed() * Vessel->Rails.AttitudeBci.ToMatrix();

	Vessel->SetActorHiddenInGame(false);
	Vessel->SetActorEnableCollision(true);
	PlaceBody(Hull, Local, PlanetSim::RotationToUnreal(LocalRotation));
	Vessel->ResumePhysics();
	PlaceBody(Hull, Local, PlanetSim::RotationToUnreal(LocalRotation));
	Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	Vessel->Rails.bPacked = false;
	RegisterPhysicsBody(Hull);
}

void AUniverseDirector::PackAllExceptActive()
{
	for (AVessel* Vessel : Vessels)
	{
		if (Vessel && Vessel != ActiveVesselActor && !Vessel->Rails.bPacked)
		{
			PackVessel(Vessel);
		}
	}
}

void AUniverseDirector::UpdateVessels()
{
	using namespace UniverseDirectorPrivate;
	const double Ut = GetUniversalTime();
	const UPrimitiveComponent* ActiveHull = GetActiveVessel();
	const FVector ActiveCentre = ActiveHull ? ActiveHull->GetCenterOfMass() : FVector::ZeroVector;

	for (AVessel* Vessel : TArray<TObjectPtr<AVessel>>(Vessels))
	{
		if (!Vessel || Vessel == ActiveVesselActor)
		{
			continue;
		}
		if (!Vessel->Rails.bPacked)
		{
			const double Distance = (Vessel->GetHull()->GetCenterOfMass() - ActiveCentre).Size() / PlanetSim::UnrealUnitsPerMeter;
			const double Altitude = Frame.ToBci(ReadFrameState(Vessel->GetHull()), Ut).position.Length() - astro::GetBody(Frame.Body()).meanRadius;
			if (Altitude < LostAltitude)
			{
				UE_LOG(LogPlanetSim, Log, TEXT("%s hit %s"), *Vessel->GetVesselName(), *PlanetSim::BodyName(Frame.Body()));
				DestroyVessel(Vessel);
			}
			else if (bOnRails || Distance > PackDistance)
			{
				PackVessel(Vessel);
			}
			continue;
		}

		// On rails: follow the orbit; leave the SOI or hit the surface.
		astro::StateVector State = Vessel->Rails.Orbit.StateAt(Ut);
		const astro::BodyId Body = Vessel->Rails.Body;
		if (State.position.Length() < astro::GetBody(Body).meanRadius)
		{
			UE_LOG(LogPlanetSim, Log, TEXT("%s hit %s (on rails)"), *Vessel->GetVesselName(), *PlanetSim::BodyName(Body));
			DestroyVessel(Vessel);
			continue;
		}
		if (Body != astro::BodyId::Sun && State.position.Length() > astro::BodySoiRadius(Body))
		{
			const astro::BodyId Parent = astro::GetBody(Body).parent;
			const astro::StateVector Offset = astro::BodyStateRelativeTo(Body, Parent, Ut);
			State.position += Offset.position;
			State.velocity += Offset.velocity;
			Vessel->Rails.Body = Parent;
			Vessel->Rails.Orbit = astro::Orbit::FromStateVector(State, astro::GetBody(Parent).mu, Ut);
			continue;
		}
		if (!bOnRails && ActiveHull)
		{
			if (Body != Frame.Body())
			{
				State.position += astro::BodyStateRelativeTo(Body, Frame.Body(), Ut).position;
			}
			const double Distance = (PlanetSim::ToUnreal(Frame.FromBci(State, Ut).position) - ActiveCentre).Size() / PlanetSim::UnrealUnitsPerMeter;
			if (Distance < UnpackDistance)
			{
				UnpackVessel(Vessel);
			}
		}
	}
}

// --- Per-frame work ------------------------------------------------------------

void AUniverseDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bOnRails)
	{
		return;
	}
	const double Ut = GetUniversalTime();
	const bool bHover = UniverseDirectorPrivate::CVarHoverVessel.GetValueOnGameThread() != 0 || (ActiveVesselActor && ActiveVesselActor->EngineTest);
	for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : PhysicsBodies)
	{
		UPrimitiveComponent* Body = Weak.Get();
		if (bHover && Body && Body == GetActiveVessel())
		{
			Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
			Body->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
			continue;
		}
		if (Body && Body->IsSimulatingPhysics())
		{
			const astro::Vec3d Acceleration = Frame.Acceleration(UniverseDirectorPrivate::ReadFrameState(Body), Ut);
			Body->AddForce(PlanetSim::ToUnreal(Acceleration), NAME_None, /*bAccelChange=*/true);
		}
	}
}

void AUniverseDirector::PostPhysicsTick(float DeltaSeconds)
{
	using namespace UniverseDirectorPrivate;
	UUniverseSubsystem* Universe = GetUniverse();
	if (!Universe)
	{
		return;
	}

	if (bOnRails)
	{
		const double RealDelta = FMath::Min<double>(GetWorld()->DeltaRealTimeSeconds, MaxRailsRealDelta);
		AdvanceOnRails(RealDelta * Universe->GetWarpRate());
	}
	else
	{
		Universe->AdvanceTime(FMath::Min<double>(DeltaSeconds, MaxPhysicsStep));
		if (!bCrashed)
		{
			ManageFrame();
		}
	}

	UpdateVessels();
	CheckForCrash();
	UpdateScene();
	TrajectoryAge += GetWorld()->DeltaRealTimeSeconds;
	if (Fx && ActiveVesselActor && !bOnRails && GetActiveVessel()->IsSimulatingPhysics())
	{
		const FAtmosphereState Air = GetAtmosphereState(ActiveVesselActor);
		const FVector Wind = Frame.Body() == astro::BodyId::Earth ? GroundWindWorld : FVector::ZeroVector;
		Fx->SetEnvironment(GetActiveVessel()->GetPhysicsLinearVelocity() - Air.AirVelocityWorld * PlanetSim::UnrealUnitsPerMeter + Wind,
			(ActiveVesselActor->GetCenterOfMassWorld() - Air.BodyCentreWorld).GetSafeNormal());
	}
}

void AUniverseDirector::ManageFrame()
{
	using namespace UniverseDirectorPrivate;
	UPrimitiveComponent* Vessel = GetActiveVessel();
	if (!Vessel || !Vessel->IsSimulatingPhysics())
	{
		return;
	}
	const double Ut = GetUniversalTime();
	const astro::FrameState Local = ReadFrameState(Vessel);
	const astro::StateVector Bci = Frame.ToBci(Local, Ut);
	const astro::BodyId Body = Frame.Body();
	const double Altitude = Bci.position.Length() - astro::GetBody(Body).meanRadius;
	const double SwitchAltitude = RotatingFrameAltitude(Body);

	// 1. Rotating <-> free-fall.
	if (Frame.Mode() == astro::FrameMode::Rotating && Altitude > SwitchAltitude)
	{
		ApplyFrame(Frame.Switched(astro::FrameMode::FreeFall, Local, Ut));
		return;
	}
	if (Frame.Mode() == astro::FrameMode::FreeFall && Altitude < SwitchAltitude - FrameSwitchHysteresis)
	{
		ApplyFrame(Frame.Switched(astro::FrameMode::Rotating, Local, Ut));
		return;
	}

	// 2. Sphere of influence (free fall only; rotating frames are near the surface).
	if (Frame.Mode() == astro::FrameMode::FreeFall)
	{
		if (Body != astro::BodyId::Sun && Bci.position.Length() > astro::BodySoiRadius(Body))
		{
			LastExitedBody = Body;
			LastExitTime = Ut;
			PackAllExceptActive();
			ApplyFrame(Frame.WithBody(astro::GetBody(Body).parent, Local, Ut));
			++SoiTransitions;
			UE_LOG(LogPlanetSim, Log, TEXT("Left %s SOI"), *PlanetSim::BodyName(Body));
			return;
		}
		for (const astro::BodyId Child : ChildrenOf(Body))
		{
			const astro::Vec3d ChildPosition = astro::BodyStateRelativeTo(Child, Body, Ut).position;
			if (astro::Distance(Bci.position, ChildPosition) < astro::BodySoiRadius(Child))
			{
				PackAllExceptActive();
				ApplyFrame(Frame.WithBody(Child, Local, Ut));
				++SoiTransitions;
				UE_LOG(LogPlanetSim, Log, TEXT("Entered %s SOI"), *PlanetSim::BodyName(Child));
				return;
			}
		}
	}

	// 3. Re-centre on the vessel.
	if (Frame.Mode() == astro::FrameMode::FreeFall)
	{
		if (Local.position.Length() > FreeFallRecenterDistance || Local.velocity.Length() > FreeFallRecenterSpeed)
		{
			ApplyFrame(Frame.Recentered(Local, Ut));
		}
	}
	else
	{
		const bool bMoveOrigin = Local.position.Length() > RotatingRecenterDistance;
		bool bMoveVelocity = Local.velocity.Length() > RotatingRecenterSpeed;
		astro::Vec3d NewVelocity = Local.velocity;
		const AVessel* Active = GetActiveVesselActor();
		if (Active && Active->GetAirplane())
		{
			const astro::Vec3d Drift = Frame.Drift();
			const double OverGround = (Local.velocity + Drift).Length();
			if (Drift.Length() > 0.5 && OverGround < PlaneDriftUntil)
			{
				bMoveVelocity = true;  // the world stops: the frame back at rest on the ground
				NewVelocity = -Drift;
			}
			else
			{
				bMoveVelocity = bMoveVelocity && OverGround > PlaneDriftFrom;
			}
		}
		if (bMoveOrigin || bMoveVelocity)
		{
			const astro::FrameState NewOrigin{bMoveOrigin ? Local.position : astro::Vec3d(), bMoveVelocity ? NewVelocity : astro::Vec3d()};
			ApplyFrame(Frame.Recentered(NewOrigin, Ut));
		}
	}
}

void AUniverseDirector::ApplyFrame(const astro::ReferenceFrame& NewFrame)
{
	const double Ut = GetUniversalTime();
	const FQuat DeltaRotation = PlanetSim::RotationToUnreal(astro::TransformRotation(Frame, NewFrame, Ut));
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (PC && PC->PlayerCameraManager)
	{
		const FVector Old = GetCameraLocation();
		CameraBeforeMove = PC->PlayerCameraManager->GetCameraLocation();
		CameraAfterMove = PlanetSim::ToUnreal(astro::TransformState(Frame, NewFrame, astro::FrameState{PlanetSim::ToAstro(Old), astro::Vec3d()}, Ut).position);
		WorldMovedAt = GFrameCounter;
		UE_LOG(LogPlanetSim, Verbose, TEXT("Frame %llu: the world moves by %.1f m"), GFrameCounter, (CameraAfterMove - Old).Size() * 0.01);
	}
	for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : PhysicsBodies)
	{
		UPrimitiveComponent* Body = Weak.Get();
		if (!Body)
		{
			continue;
		}
		const bool bSimulating = Body->IsSimulatingPhysics();
		const astro::FrameState NewState = astro::TransformState(Frame, NewFrame, UniverseDirectorPrivate::ReadFrameState(Body), Ut);
		const FVector OldAngular = bSimulating ? Body->GetPhysicsAngularVelocityInRadians() : FVector::ZeroVector;
		const astro::Vec3d NewAngular = astro::TransformAngularVelocity(Frame, NewFrame, PlanetSim::AngularVelocityToAstro(OldAngular), Ut);
		PlaceBody(Body, NewState, DeltaRotation * Body->GetComponentQuat());
		if (bSimulating)
		{
			Body->SetPhysicsAngularVelocityInRadians(PlanetSim::AngularVelocityToUnreal(NewAngular));
		}
	}
	if (Fx)
	{
		Fx->ApplyFrameChange(Frame, NewFrame, Ut);
	}
	Frame = NewFrame;
}

// --- Time warp -----------------------------------------------------------------

int32 AUniverseDirector::GetWarpIndex() const
{
	const UUniverseSubsystem* Universe = GetUniverse();
	return Universe ? Universe->GetWarpIndex() : 0;
}

double AUniverseDirector::GetWarpRate() const
{
	const UUniverseSubsystem* Universe = GetUniverse();
	return Universe ? Universe->GetWarpRate() : 1.0;
}

bool AUniverseDirector::RequestWarpIndex(int32 Index)
{
	using namespace UniverseDirectorPrivate;
	UUniverseSubsystem* Universe = GetUniverse();
	if (!Universe)
	{
		return false;
	}
	Index = FMath::Clamp(Index, 0, UUniverseSubsystem::GetWarpRates().Num() - 1);
	if (Index == 0)
	{
		WarpTargetUt = -1.0;
	}
	if (Index == Universe->GetWarpIndex())
	{
		return true;
	}
	if (bCrashed && Index > 0)
	{
		StatusMessage = TEXT("Crashed: press R to relaunch.");
		return false;
	}

	if (Index > UUniverseSubsystem::MaxPhysicsWarpIndex)
	{
		const double MinAltitude = RailsMinAltitude(Frame.Body());
		if (ActiveVesselActor && ActiveVesselActor->IsThrusting())
		{
			StatusMessage = TEXT("Cut the throttle to time warp faster than 4x.");
			return false;
		}
		if (GetActiveVesselAltitude() < MinAltitude)
		{
			StatusMessage = FString::Printf(TEXT("Faster than 4x warp only above %.0f km."), MinAltitude / 1000.0);
			return false;
		}
		if (!bOnRails)
		{
			EnterRails();
		}
		UGameplayStatics::SetGlobalTimeDilation(this, 1.0f);
	}
	else
	{
		if (bOnRails)
		{
			ExitRails();
		}
		UGameplayStatics::SetGlobalTimeDilation(this, static_cast<float>(UUniverseSubsystem::GetWarpRates()[Index]));
	}
	Universe->SetWarpIndex(Index);
	StatusMessage.Reset();
	return true;
}

void AUniverseDirector::EnterRails()
{
	if (Fx)
	{
		Fx->ClearAll();  // particles don't follow a warp
	}
	UPrimitiveComponent* Vessel = GetActiveVessel();
	if (!Vessel)
	{
		return;
	}
	PackAllExceptActive();
	const double Ut = GetUniversalTime();
	const astro::FrameState Local = UniverseDirectorPrivate::ReadFrameState(Vessel);
	// The frame origin becomes the vessel's own orbit; the vessel sits at the origin.
	ApplyFrame(Frame.Mode() == astro::FrameMode::Rotating ? Frame.Switched(astro::FrameMode::FreeFall, Local, Ut)
														   : Frame.Recentered(Local, Ut));
	PlaceBody(Vessel, astro::FrameState(), Vessel->GetComponentQuat());
	Vessel->SetSimulatePhysics(false);
	bOnRails = true;
}

void AUniverseDirector::ExitRails()
{
	if (!bOnRails)
	{
		return;
	}
	if (AVessel* Vessel = ActiveVesselActor)
	{
		UPrimitiveComponent* Hull = Vessel->GetHull();
		Vessel->ResumePhysics();
		Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	}
	bOnRails = false;
}

void AUniverseDirector::AdvanceOnRails(double Seconds)
{
	using namespace UniverseDirectorPrivate;
	UUniverseSubsystem* Universe = GetUniverse();
	if (!bOnRails || !Universe || Seconds <= 0.0)
	{
		return;
	}

	enum class EEvent : uint8 { None, LeaveSoi, EnterSoi, TooLow, WarpTarget };

	double Remaining = Seconds;
	for (int32 Guard = 0; Remaining > 0.0 && Guard < 32; ++Guard)
	{
		const double T0 = Universe->GetUniversalTime();
		const double TEnd = T0 + Remaining;
		const astro::Orbit Orbit = Frame.OriginOrbit();
		const astro::BodyId Body = Frame.Body();

		double EventTime = TEnd;
		EEvent Event = EEvent::None;
		astro::BodyId EventBody = Body;

		if (Body != astro::BodyId::Sun)
		{
			if (const std::optional<double> Exit = astro::FindSoiExitTime(Orbit, astro::BodySoiRadius(Body), T0); Exit && *Exit <= EventTime)
			{
				EventTime = *Exit;
				Event = EEvent::LeaveSoi;
			}
		}
		for (const astro::BodyId Child : ChildrenOf(Body))
		{
			// Don't immediately re-enter the SOI we just left (we're sitting on its boundary).
			const double Start = (Child == LastExitedBody && T0 - LastExitTime < 1.0) ? T0 + 1.0 : T0;
			if (Start >= EventTime)
			{
				continue;
			}
			// The child's own ephemeris, as the trajectory predictor uses, so warps land
			// on the encounter the map view showed.
			const std::optional<double> Entry = astro::FindBodySoiEntryTime(Orbit, Child, Start, EventTime);
			if (Entry && *Entry < EventTime)
			{
				EventTime = *Entry;
				Event = EEvent::EnterSoi;
				EventBody = Child;
			}
		}

		// Drop out of warp before reaching the atmosphere or the surface.
		const double LowRadius = astro::GetBody(Body).meanRadius + RailsMinAltitude(Body);
		if (Orbit.PeriapsisRadius() < LowRadius && Orbit.eccentricity > 0.0)
		{
			const double CosNu = (Orbit.SemiLatusRectum() / LowRadius - 1.0) / Orbit.eccentricity;
			const double Inbound = -std::acos(FMath::Clamp(CosNu, -1.0, 1.0));
			std::optional<double> Low = Orbit.NextTimeAtTrueAnomaly(Inbound, T0);
			if (!Low)
			{
				// Never warp past a low periapsis, whatever the crossing time says.
				Low = astro::NextPeriapsisTime(Orbit, T0);
			}
			if (Low && *Low < EventTime)
			{
				EventTime = *Low;
				Event = EEvent::TooLow;
			}
		}

		if (WarpTargetUt > T0 && WarpTargetUt < EventTime)
		{
			EventTime = WarpTargetUt;
			Event = EEvent::WarpTarget;
		}

		Universe->AdvanceTime(EventTime - T0);
		Remaining -= EventTime - T0;
		const double Now = Universe->GetUniversalTime();
		// Safety net: already below the warp floor (an event was missed) - stop here.
		if (Event != EEvent::LeaveSoi && Event != EEvent::EnterSoi && Frame.OriginOrbit().StateAt(Now).position.Length() < LowRadius - 2000.0)
		{
			RequestWarpIndex(0);
			StatusMessage = FString::Printf(TEXT("Time warp stopped: approaching %s."), *PlanetSim::BodyName(Body));
			UE_LOG(LogPlanetSim, Warning, TEXT("Rails warp went below %.0f km over %s; stopped"), (LowRadius - astro::GetBody(Body).meanRadius) / 1000.0,
				*PlanetSim::BodyName(Body));
			return;
		}

		switch (Event)
		{
		case EEvent::None:
			Remaining = 0.0;
			break;
		case EEvent::LeaveSoi:
			LastExitedBody = Body;
			LastExitTime = Now;
			ApplyFrame(Frame.WithBody(astro::GetBody(Body).parent, astro::FrameState(), Now));
			++SoiTransitions;
			UE_LOG(LogPlanetSim, Log, TEXT("Left %s SOI (on rails)"), *PlanetSim::BodyName(Body));
			break;
		case EEvent::EnterSoi:
			ApplyFrame(Frame.WithBody(EventBody, astro::FrameState(), Now));
			++SoiTransitions;
			UE_LOG(LogPlanetSim, Log, TEXT("Entered %s SOI (on rails)"), *PlanetSim::BodyName(EventBody));
			break;
		case EEvent::TooLow:
			RequestWarpIndex(0);
			StatusMessage = FString::Printf(TEXT("Time warp stopped: approaching %s."), *PlanetSim::BodyName(Body));
			return;
		case EEvent::WarpTarget:
			RequestWarpIndex(0);
			return;
		}
	}
}

// --- Cheats --------------------------------------------------------------------

void AUniverseDirector::PlaceActiveVesselInOrbit(double AltitudeMeters)
{
	UPrimitiveComponent* Vessel = GetActiveVessel();
	if (!Vessel)
	{
		return;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();

	const double Ut = GetUniversalTime();
	const astro::BodyId Body = Frame.Body();
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::Vec3d Up = GetActiveVesselState().position.Normalized();
	astro::Vec3d East = astro::Cross(astro::BodySpinAxis(Body), Up);
	if (East.LengthSquared() < 1e-12)
	{
		East = astro::Cross(astro::Vec3d(1.0, 0.0, 0.0), Up);
	}
	East = East.Normalized();
	const double Radius = Info.meanRadius + AltitudeMeters;
	const astro::StateVector Orbit{Up * Radius, East * astro::CircularSpeed(Radius, Info.mu)};

	Frame = astro::ReferenceFrame::MakeFreeFall(Body, Orbit, Frame.Axes(Ut), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();
	if (!Vessel->IsSimulatingPhysics() && ActiveVesselActor)
	{
		ActiveVesselActor->ResumePhysics();
	}
	PlaceBody(Vessel, astro::FrameState(), Vessel->GetComponentQuat());
	Vessel->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	if (ActiveVesselActor)
	{
		ActiveVesselActor->ApplyMassProperties();
	}
	UpdateScene();
}

void AUniverseDirector::PlaceActiveVesselOnLunarTransfer()
{
	UPrimitiveComponent* Vessel = GetActiveVessel();
	if (!Vessel)
	{
		return;
	}
	if (Frame.Body() != astro::BodyId::Earth)
	{
		StatusMessage = TEXT("The lunar transfer cheat only works around Earth.");
		return;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();

	const double Ut = GetUniversalTime();
	const double Mu = astro::GetBody(astro::BodyId::Earth).mu;
	const double PerigeeRadius = astro::GetBody(astro::BodyId::Earth).meanRadius + 110e3;

	// Hohmann-style transfer timed so apogee meets the Moon. Iterate because the
	// Moon's distance at arrival sets the transfer time.
	double TransferTime = 4.5 * astro::kSecondsPerDay;
	astro::Vec3d MoonAtArrival;
	double SemiMajorAxis = 0.0;
	for (int32 Iteration = 0; Iteration < 6; ++Iteration)
	{
		MoonAtArrival = astro::BodyStateRelativeToParent(astro::BodyId::Moon, Ut + TransferTime).position;
		SemiMajorAxis = 0.5 * (PerigeeRadius + MoonAtArrival.Length());
		TransferTime = UE_DOUBLE_PI * std::sqrt(SemiMajorAxis * SemiMajorAxis * SemiMajorAxis / Mu);
	}
	// Arrive well ahead of the Moon so its gravity bends the path into a flyby
	// rather than an impact.
	const astro::Vec3d MoonNormal = astro::BodyOrbit(astro::BodyId::Moon, Ut).Normal();
	const double LeadAngle = 5.0e6 / MoonAtArrival.Length();
	const astro::Vec3d ApogeeDirection = astro::Quatd::FromAxisAngle(MoonNormal, LeadAngle).Rotate(MoonAtArrival.Normalized());
	const astro::Vec3d PerigeeDirection = -ApogeeDirection;
	const astro::Vec3d VelocityDirection = astro::Cross(MoonNormal, PerigeeDirection).Normalized();
	const astro::StateVector Transfer{PerigeeDirection * PerigeeRadius,
		VelocityDirection * astro::VisVivaSpeed(PerigeeRadius, SemiMajorAxis, Mu)};

	Frame = astro::ReferenceFrame::MakeFreeFall(astro::BodyId::Earth, Transfer, Frame.Axes(Ut), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();
	if (!Vessel->IsSimulatingPhysics() && ActiveVesselActor)
	{
		ActiveVesselActor->ResumePhysics();
	}
	PlaceBody(Vessel, astro::FrameState(), Vessel->GetComponentQuat());
	Vessel->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	if (ActiveVesselActor)
	{
		ActiveVesselActor->ApplyMassProperties();
	}
	UpdateScene();
}

void AUniverseDirector::PlaceActiveVesselOnReentry(double Speed, double FlightPathDeg, double Altitude, double NoseDeg)
{
	UPrimitiveComponent* Hull = GetActiveVessel();
	if (!Hull || !ActiveVesselActor)
	{
		return;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();

	const double Ut = GetUniversalTime();
	const astro::BodyId Body = Frame.Body();
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::Vec3d Up = GetActiveVesselState().position.Normalized();
	astro::Vec3d East = astro::Cross(astro::BodySpinAxis(Body), Up);
	East = East.LengthSquared() > 1e-12 ? East.Normalized() : astro::Cross(astro::Vec3d(1.0, 0.0, 0.0), Up).Normalized();
	const double Gamma = FMath::DegreesToRadians(FlightPathDeg);
	const astro::Vec3d Velocity = (East * FMath::Cos(Gamma) + Up * FMath::Sin(Gamma)) * Speed;
	Frame = astro::ReferenceFrame::MakeFreeFall(Body, {Up * (Info.meanRadius + Altitude), Velocity}, Frame.Axes(Ut), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();

	// Blunt end (the heat shield) into the flow: nose along the air-relative retrograde.
	const astro::Vec3d AirVelocity = Velocity - astro::Cross(astro::BodyAngularVelocity(Body), Up * (Info.meanRadius + Altitude));
	const FVector Ahead = BciDirectionToWorld(AirVelocity.Normalized());
	const FVector Side = FVector::VectorPlaneProject(BciDirectionToWorld(Up), Ahead).GetSafeNormal();
	const double Turn = FMath::DegreesToRadians(NoseDeg);
	const FVector Nose = (Ahead * FMath::Cos(Turn) + Side * FMath::Sin(Turn)).GetSafeNormal();
	if (!Hull->IsSimulatingPhysics())
	{
		ActiveVesselActor->ResumePhysics();
	}
	PlaceBody(Hull, astro::FrameState(), FRotationMatrix::MakeFromZ(Nose).ToQuat());
	Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	ActiveVesselActor->ApplyMassProperties();
	ActiveVesselActor->SetSasMode(NoseDeg == 180.0 ? ESasMode::Retrograde : ESasMode::Stability);
	UpdateScene();
}

void AUniverseDirector::OnVesselDestroyed(AVessel* Vessel, const FString& Message)
{
	if (!Vessel)
	{
		return;
	}
	if (Vessel != ActiveVesselActor)
	{
		DestroyVessel(Vessel);
		return;
	}
	RequestWarpIndex(0);
	bCrashed = true;
	UPrimitiveComponent* Hull = Vessel->GetHull();
	Hull->SetSimulatePhysics(false);
	Vessel->SetActorHiddenInGame(true);
	Vessel->SetActorEnableCollision(false);
	UnregisterPhysicsBody(Hull);
	StatusMessage = Message + TEXT(" Press R to relaunch or F9 to load.");
}

FAtmosphereState AUniverseDirector::GetAtmosphereState(const AVessel* Vessel) const
{
	FAtmosphereState Air;
	if (!Vessel)
	{
		return Air;
	}
	const double Ut = GetUniversalTime();
	const astro::BodyId Body = GetVesselBody(Vessel);
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::StateVector State = GetVesselState(Vessel);
	Air.Altitude = State.position.Length() - Info.meanRadius;
	const astro::AtmosphereSample Sample = astro::SampleAtmosphere(Info, Air.Altitude);
	Air.Density = Sample.density;
	Air.Pressure = Sample.pressure;
	Air.Temperature = Sample.temperature;
	Air.SpeedOfSound = Sample.speedOfSound > 0.0 ? Sample.speedOfSound : 340.0;
	Air.SuttonGraves = astro::SuttonGravesConstant(Info);
	const astro::Vec3d AirVelocity = State.velocity - astro::Cross(astro::BodyAngularVelocity(Body), State.position);
	Air.AirVelocityWorld = AirVelocity.LengthSquared() > 0.0 ? BciDirectionToWorld(AirVelocity.Normalized()) * AirVelocity.Length() : FVector::ZeroVector;
	Air.BodyCentreWorld = BciToWorld(Body == Frame.Body() ? astro::Vec3d() : astro::BodyStateRelativeTo(Body, Frame.Body(), Ut).position);
	Air.BodyRadius = Info.meanRadius;
	Air.SurfaceGravity = Info.mu / (Info.meanRadius * Info.meanRadius);
	Air.bOcean = Body == astro::BodyId::Earth;
	Air.Terrain = GetTerrain(Body);
	Air.LocalToBodyFixed = astro::BodyFixedToEcliptic(Body, Ut).Transposed() * Frame.Axes(Ut);
	Air.SurfaceAltitude = Air.Altitude;
	if (Air.Terrain)
	{
		const astro::Vec3d BodyFixed = astro::BodyFixedToEcliptic(Body, Ut).Transposed() * State.position;
		Air.SurfaceAltitude = Air.Altitude - Air.Terrain->SurfaceHeight(BodyFixed.Normalized(), Air.Terrain->Settings().finestFeature);
	}
	return Air;
}

bool AUniverseDirector::GetPadClearance(const AVessel& Vessel, double& OutAbove, double& OutAside) const
{
	if (!Site || !LaunchPad || LaunchPad->IsHidden())
	{
		return false;
	}
	const FTransform Pad = LaunchPad->GetActorTransform();
	const FVector Middle = Pad.GetLocation();
	const FVector Up = Pad.GetUnitAxis(EAxis::Z);
	const FVector Origin = Vessel.GetHull()->GetComponentLocation() - Middle;
	const double High = FVector::DotProduct(Origin, Up);
	OutAside = (Origin - Up * High).Size() / PlanetSim::UnrealUnitsPerMeter;
	OutAbove = High / PlanetSim::UnrealUnitsPerMeter - 0.5 * ALaunchPadActor::TopHeight + Vessel.GetModel().MinZ();
	return true;
}

bool AUniverseDirector::IsHeldByPad(const AVessel& Vessel) const
{
	double Above = 0.0, Aside = 0.0;
	return Site && SiteVessel == &Vessel && Site->IsHolding() && GetPadClearance(Vessel, Above, Aside) && Above < 0.5 && Aside < 3.0;
}

void AUniverseDirector::ReleaseFromPad()
{
	if (Site)
	{
		Site->Release();
	}
}

const terrain::TerrainModel* AUniverseDirector::GetTerrain(astro::BodyId Body) const
{
	const UTerrainSubsystem* Terrains = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTerrainSubsystem>() : nullptr;
	return Terrains ? Terrains->GetTerrain(Body).get() : nullptr;
}

ACelestialBodyActor* AUniverseDirector::GetBodyActor(astro::BodyId Body) const
{
	for (ACelestialBodyActor* Actor : Bodies)
	{
		if (Actor && Actor->GetBody() == Body)
		{
			return Actor;
		}
	}
	return nullptr;
}

FVector AUniverseDirector::GetCameraLocation() const
{
	if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (PC->PlayerCameraManager)
		{
			const FVector Location = PC->PlayerCameraManager->GetCameraLocation();
			// The world has moved and the camera hasn't yet: for a frame the ground was drawn for a place kilometres away.
			if (WorldMovedAt == GFrameCounter && Location == CameraBeforeMove)
			{
				return CameraAfterMove;
			}
			if (!Location.IsNearlyZero())
			{
				return Location;
			}
		}
	}
	const UPrimitiveComponent* Vessel = GetActiveVessel();
	return Vessel ? Vessel->GetComponentLocation() : FVector::ZeroVector;
}

double AUniverseDirector::RailsMinAltitude(astro::BodyId Body) const
{
	const astro::BodyInfo& Info = astro::GetBody(Body);
	if (Info.atmosphereHeight > 0.0)
	{
		return Info.atmosphereHeight;
	}
	const terrain::TerrainModel* Surface = GetTerrain(Body);
	return FMath::Max(5000.0, Surface ? Surface->MaxSurfaceHeight() + 1000.0 : 0.0);
}

double AUniverseDirector::GetActiveVesselSurfaceAltitude() const
{
	const double Altitude = GetActiveVesselAltitude();
	const terrain::TerrainModel* Surface = GetTerrain(Frame.Body());
	if (!Surface)
	{
		return Altitude;
	}
	const astro::Vec3d BodyFixed = astro::BodyFixedToEcliptic(Frame.Body(), GetUniversalTime()).Transposed() * GetActiveVesselState().position;
	return Altitude - Surface->SurfaceHeight(BodyFixed.Normalized(), Surface->Settings().finestFeature);
}

bool AUniverseDirector::PlaceActiveVesselInParkingOrbitFor(astro::BodyId TargetBody, double AltitudeMeters)
{
	UPrimitiveComponent* Hull = GetActiveVessel();
	if (!Hull || !ActiveVesselActor)
	{
		return false;
	}
	const astro::BodyId Body = Frame.Body();
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const double Ut = GetUniversalTime();
	const double Radius = Info.meanRadius + AltitudeMeters;
	const astro::TransferWindow Window = astro::FindTransferWindow(Body, TargetBody, Ut, 800.0 * astro::kSecondsPerDay, Radius);
	if (!Window.ok)
	{
		StatusMessage = TEXT("No transfer window to that body.");
		return false;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();
	// Plane through the departure direction, prograde and as close to the ecliptic as it gets;
	// the vessel starts a quarter turn before the asymptote.
	const astro::Vec3d S = Window.departureExcess.Normalized();
	const astro::Vec3d Normal = (astro::Vec3d(0.0, 0.0, 1.0) - S * S.z).Normalized();
	const astro::Vec3d Radial = astro::Cross(S, Normal);
	const astro::Vec3d Along = astro::Cross(Normal, Radial);
	const astro::StateVector Orbit{Radial * Radius, Along * astro::CircularSpeed(Radius, Info.mu)};
	Frame = astro::ReferenceFrame::MakeFreeFall(Body, Orbit, Frame.Axes(Ut), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();
	if (!Hull->IsSimulatingPhysics())
	{
		ActiveVesselActor->ResumePhysics();
	}
	PlaceBody(Hull, astro::FrameState(), Hull->GetComponentQuat());
	Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	ActiveVesselActor->ApplyMassProperties();
	UpdateScene();
	StatusMessage = FString::Printf(TEXT("Parked for %s: window in %.1f days."), *PlanetSim::BodyName(TargetBody), (Window.departure - Ut) / astro::kSecondsPerDay);
	return true;
}

void AUniverseDirector::PlaceActiveVesselOnApproach(astro::BodyId Body, double ExcessSpeed, double PeriapsisAltitude, double Distance)
{
	UPrimitiveComponent* Hull = GetActiveVessel();
	if (!Hull || !ActiveVesselActor)
	{
		return;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();
	const double Ut = GetUniversalTime();
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const double Mu = Info.mu;
	const double Rp = Info.meanRadius + PeriapsisAltitude;
	const double E = 1.0 + Rp * ExcessSpeed * ExcessSpeed / Mu;
	const double P = Rp * (1.0 + E);
	const double Nu = -std::acos(FMath::Clamp((P / Distance - 1.0) / E, -1.0, 1.0));  // inbound
	// Perifocal axes in the body's equator (prograde about its pole).
	const astro::Mat3d Fixed = astro::BodyFixedToEcliptic(Body, Ut);
	const astro::Vec3d X = Fixed * astro::Vec3d(1.0, 0.0, 0.0);
	const astro::Vec3d Y = Fixed * astro::Vec3d(0.0, 1.0, 0.0);
	const astro::Vec3d Position = (X * FMath::Cos(Nu) + Y * FMath::Sin(Nu)) * Distance;
	const astro::Vec3d Velocity = (X * -FMath::Sin(Nu) + Y * (E + FMath::Cos(Nu))) * std::sqrt(Mu / P);
	Frame = astro::ReferenceFrame::MakeFreeFall(Body, {Position, Velocity}, Frame.Axes(Ut), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();
	if (!Hull->IsSimulatingPhysics())
	{
		ActiveVesselActor->ResumePhysics();
	}
	// Blunt end first: nose along the retrograde.
	PlaceBody(Hull, astro::FrameState(), FRotationMatrix::MakeFromZ(BciDirectionToWorld(-Velocity.Normalized())).ToQuat());
	Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	ActiveVesselActor->ApplyMassProperties();
	UpdateScene();
}

void AUniverseDirector::PlaceActiveVesselAboveSurface(astro::BodyId Body, double LatitudeDeg, double LongitudeDeg, double HeightAboveGround)
{
	UPrimitiveComponent* Hull = GetActiveVessel();
	if (!Hull || !ActiveVesselActor)
	{
		return;
	}
	RequestWarpIndex(0);
	bCrashed = false;
	StatusMessage.Reset();
	PackAllExceptActive();

	const double Ut = GetUniversalTime();
	const double Latitude = FMath::DegreesToRadians(LatitudeDeg);
	const double Longitude = FMath::DegreesToRadians(LongitudeDeg);
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::Vec3d Direction = astro::LatLonAltToBodyFixed(Latitude, Longitude, 0.0, 1.0);
	const terrain::TerrainModel* Surface = GetTerrain(Body);
	const double Ground = Surface ? Surface->SurfaceHeight(Direction, Surface->Settings().finestFeature) : 0.0;
	// The frame origin sits at the vessel's centre of mass, at rest on the rotating body.
	Frame = astro::ReferenceFrame::MakeRotating(Body, Direction * (Info.meanRadius + Ground + HeightAboveGround),
		astro::EastNorthUp(Latitude, Longitude), Ut);
	if (Fx)
	{
		Fx->ClearAll();
	}
	InvalidateTrajectory();
	if (!Hull->IsSimulatingPhysics())
	{
		ActiveVesselActor->ResumePhysics();
	}
	// Frame axes are east-north-up, so world up is the local vertical.
	PlaceBody(Hull, astro::FrameState(), FQuat::Identity);
	Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	ActiveVesselActor->ApplyMassProperties();
	UpdateScene();
}

bool AUniverseDirector::AdvanceToSun(double ElevationDeg, bool bMorning, double MaxCover)
{
	if (!Site)
	{
		return false;
	}
	const astro::LatLonAlt Place = astro::BodyFixedToLatLonAlt(Site->GetBodyFixedPosition(), 1.0);
	return AdvanceToSunAt(FMath::RadiansToDegrees(Place.latitude), FMath::RadiansToDegrees(Place.longitude), ElevationDeg, bMorning, MaxCover);
}

bool AUniverseDirector::AdvanceToSunAt(double LatitudeDeg, double LongitudeDeg, double ElevationDeg, bool bMorning, double MaxCover)
{
	UUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (!Universe)
	{
		return false;
	}
	const double Now = Universe->GetUniversalTime();
	const weather::WeatherModel* Model = GetWeather() ? GetWeather()->GetModel() : nullptr;
	const astro::Vec3d Place = astro::LatLonAltToBodyFixed(FMath::DegreesToRadians(LatitudeDeg), FMath::DegreesToRadians(LongitudeDeg), 0.0, 1.0);
	auto SunElevation = [&Place](double Ut) {
		const astro::Vec3d ToSun = astro::BodyStateRelativeTo(astro::BodyId::Sun, astro::BodyId::Earth, Ut).position.Normalized();
		const astro::Vec3d Up = (astro::BodyFixedToEcliptic(astro::BodyId::Earth, Ut) * Place).Normalized();
		return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(astro::Dot(ToSun, Up), -1.0, 1.0)));
	};
	double Last = SunElevation(Now);
	for (double Ahead = 60.0; Ahead < 60.0 * astro::kSecondsPerDay; Ahead += 60.0)
	{
		const double Next = SunElevation(Now + Ahead);
		if ((Last - ElevationDeg) * (Next - ElevationDeg) <= 0.0 && (Next > Last) == bMorning &&
			(MaxCover <= 0.0 || !Model || Model->Sample(LatitudeDeg, LongitudeDeg, astro::ClockSeconds(Now + Ahead)).TotalCover() < MaxCover))
		{
			Universe->AdvanceTime(Ahead);
			if (GetWeather())
			{
				GetWeather()->Rebuild(Universe->GetUniversalTime());
			}
			return true;
		}
		Last = Next;
	}
	UE_LOG(LogPlanetSim, Warning, TEXT("The Sun doesn't get to %.1f degrees over %.2f %.2f, or not on a clear enough day"), ElevationDeg, LatitudeDeg, LongitudeDeg);
	return false;
}

void AUniverseDirector::CheckForCrash()
{
	UPrimitiveComponent* Vessel = GetActiveVessel();
	if (bCrashed || !Vessel)
	{
		return;
	}
	if (GetActiveVesselSurfaceAltitude() < UniverseDirectorPrivate::LostAltitude)
	{
		RequestWarpIndex(0);
		bCrashed = true;
		Vessel->SetSimulatePhysics(false);
		StatusMessage = FString::Printf(TEXT("Crashed into %s. Press R to relaunch."), *PlanetSim::BodyName(Frame.Body()));
	}
}

// --- Queries ---------------------------------------------------------------------

astro::FrameState AUniverseDirector::GetActiveVesselFrameState() const
{
	UPrimitiveComponent* Vessel = GetActiveVessel();
	return Vessel ? UniverseDirectorPrivate::ReadFrameState(Vessel) : astro::FrameState();
}

astro::StateVector AUniverseDirector::GetActiveVesselState() const
{
	return Frame.ToBci(GetActiveVesselFrameState(), GetUniversalTime());
}

astro::Orbit AUniverseDirector::GetActiveVesselOrbit() const
{
	if (bOnRails)
	{
		return Frame.OriginOrbit();
	}
	return astro::Orbit::FromStateVector(GetActiveVesselState(), astro::GetBody(Frame.Body()).mu, GetUniversalTime());
}

double AUniverseDirector::GetActiveVesselAltitude() const
{
	return GetActiveVesselState().position.Length() - astro::GetBody(Frame.Body()).meanRadius;
}

double AUniverseDirector::GetActiveVesselSurfaceSpeed() const
{
	const astro::StateVector State = GetActiveVesselState();
	return (State.velocity - astro::Cross(astro::BodyAngularVelocity(Frame.Body()), State.position)).Length();
}

astro::BodyId AUniverseDirector::GetVesselBody(const AVessel* Vessel) const
{
	return (Vessel && Vessel->Rails.bPacked) ? Vessel->Rails.Body : Frame.Body();
}

astro::StateVector AUniverseDirector::GetVesselState(const AVessel* Vessel) const
{
	if (!Vessel)
	{
		return {};
	}
	if (Vessel->Rails.bPacked)
	{
		return Vessel->Rails.Orbit.StateAt(GetUniversalTime());
	}
	if (Vessel == ActiveVesselActor && bOnRails)
	{
		return Frame.Origin(GetUniversalTime());
	}
	return Frame.ToBci(UniverseDirectorPrivate::ReadFrameState(Vessel->GetHull()), GetUniversalTime());
}

double AUniverseDirector::GetAmbientPressure(const AVessel* Vessel) const
{
	const astro::BodyInfo& Info = astro::GetBody(GetVesselBody(Vessel));
	return astro::SampleAtmosphere(Info, GetVesselState(Vessel).position.Length() - Info.meanRadius).pressure;
}

FVector AUniverseDirector::BciToWorld(const astro::Vec3d& BciPosition) const
{
	const double Ut = GetUniversalTime();
	return PlanetSim::ToUnreal(Frame.Axes(Ut).Transposed() * (BciPosition - Frame.Origin(Ut).position));
}

FVector AUniverseDirector::BciDirectionToWorld(const astro::Vec3d& Direction) const
{
	return PlanetSim::DirectionToUnreal(Frame.Axes(GetUniversalTime()).Transposed() * Direction).GetSafeNormal();
}

astro::Vec3d AUniverseDirector::WorldDirectionToBci(const FVector& Direction) const
{
	return Frame.Axes(GetUniversalTime()) * PlanetSim::DirectionToAstro(Direction);
}

FVector AUniverseDirector::GetLocalUp(const FVector& WorldLocation) const
{
	return (WorldLocation - BciToWorld(astro::Vec3d())).GetSafeNormal();
}

// --- Scene ---------------------------------------------------------------------

void AUniverseDirector::UpdateScene()
{
	using namespace UniverseDirectorPrivate;
	const double Ut = GetUniversalTime();
	const astro::Mat3d AxesT = Frame.Axes(Ut).Transposed();
	const astro::Vec3d Origin = Frame.Origin(Ut).position;
	auto ToLocal = [&](const astro::Vec3d& Bci) { return AxesT * (Bci - Origin); };

	const FVector Camera = GetCameraLocation();
	TArray<astro::BodyId> Drawn;
	for (ACelestialBodyActor* BodyActor : Bodies)
	{
		if (!BodyActor)
		{
			continue;
		}
		const astro::Vec3d Local = ToLocal(astro::BodyStateRelativeTo(BodyActor->GetBody(), Frame.Body(), Ut).position);
		// Far bodies shrink towards the camera, keeping their apparent size from it
		// (scaled space); measured from the camera so the map view sees them right too.
		const astro::Vec3d CameraLocal = PlanetSim::ToAstro(Camera);
		const double Distance = astro::Distance(Local, CameraLocal);
		const double Scale = Distance > RenderDistance ? ScaledSpaceFraction * RenderDistance / Distance : 1.0;
		const astro::Vec3d Placed = CameraLocal + (Local - CameraLocal) * Scale;
		const astro::Mat3d Rotation = AxesT * astro::BodyFixedToEcliptic(BodyActor->GetBody(), Ut);
		BodyActor->SetActorLocationAndRotation(PlanetSim::ToUnreal(Placed), PlanetSim::RotationToUnreal(Rotation));
		BodyActor->SetActorScale3D(FVector(Scale));
		BodyActor->UpdateTerrain(Camera);
		Drawn.Add(BodyActor->GetBody());
	}
	if (Sky)
	{
		const astro::Vec3d Observer = astro::BodyStateRelativeTo(Frame.Body(), astro::BodyId::Sun, Ut).position + Origin;
		UpdateSunView();
		Sky->UpdateSky(Camera, PlanetSim::RotationToUnreal(AxesT), Ut, Observer, Drawn);
	}
	if (Aurora)
	{
		const ACelestialBodyActor* EarthActor = GetBodyActor(astro::BodyId::Earth);
		if (EarthActor && EarthActor->GetActorScale3D().X > 0.999)
		{
			Aurora->UpdateAurora(EarthActor->GetRootComponent()->GetComponentTransform(), -SunLight->GetComponentTransform().GetUnitAxis(EAxis::X), Ut);
		}
		else
		{
			Aurora->Hide();
		}
	}

	if (LaunchPad)
	{
		const astro::BodyId PadBody = LaunchPad->GetBody();
		const astro::Mat3d BodyRotation = astro::BodyFixedToEcliptic(PadBody, Ut);
		const astro::Vec3d BodyCentre = astro::BodyStateRelativeTo(PadBody, Frame.Body(), Ut).position;
		const astro::Vec3d Local = ToLocal(BodyCentre + BodyRotation * LaunchPad->GetBodyFixedPosition());
		const bool bTooFar = Local.Length() > RenderDistance;
		LaunchPad->SetActorHiddenInGame(bTooFar);
		LaunchPad->SetActorEnableCollision(!bTooFar);
		if (!bTooFar)
		{
			const astro::Mat3d Rotation = AxesT * BodyRotation * LaunchPad->GetBodyFixedAxes();
			LaunchPad->SetActorLocationAndRotation(PlanetSim::ToUnreal(Local), PlanetSim::RotationToUnreal(Rotation), false, nullptr,
				ETeleportType::TeleportPhysics);
		}
	}

	if (Site)
	{
		const astro::BodyId SiteBody = Site->GetBody();
		const astro::Mat3d BodyRotation = astro::BodyFixedToEcliptic(SiteBody, Ut);
		const astro::Vec3d Local = ToLocal(astro::BodyStateRelativeTo(SiteBody, Frame.Body(), Ut).position + BodyRotation * Site->GetBodyFixedPosition());
		const bool bFar = astro::Distance(Local, PlanetSim::ToAstro(Camera)) > SiteVisibleFrom;
		Site->SetActorHiddenInGame(bFar);
		if (!bFar)
		{
			Site->SetActorLocationAndRotation(PlanetSim::ToUnreal(Local), PlanetSim::RotationToUnreal(AxesT * BodyRotation * Site->GetBodyFixedAxes()), false, nullptr,
				ETeleportType::TeleportPhysics);
			double Above = 0.0, Aside = 0.0;
			const bool bKnown = ActiveVesselActor && GetPadClearance(*ActiveVesselActor, Above, Aside);
			if (bKnown && SiteVessel != ActiveVesselActor && Aside < 3.0 && FMath::Abs(Above) < 0.15)
			{
				SiteVessel = ActiveVesselActor;
				Site->FitTo(&ActiveVesselActor->GetModel());
			}
			Site->UpdateArms(bKnown && SiteVessel == ActiveVesselActor ? FMath::Max(Above, Aside - 3.0) : 0.0, FMath::Clamp(Ut - SiteTime, 0.0, 1.0));
		}
		SiteTime = Ut;
		Site->UpdateLights(Site->SunElevation(Ut), GetWorld()->GetTimeSeconds());
	}

	// Sunlight travels from the Sun towards the frame origin.
	const astro::Vec3d SunPosition = astro::BodyStateRelativeTo(astro::BodyId::Sun, Frame.Body(), Ut).position;
	const astro::Vec3d LightDirection = AxesT * (Origin - SunPosition).Normalized();
	SunLight->SetWorldRotation(FRotationMatrix::MakeFromX(PlanetSim::DirectionToUnreal(LightDirection)).Rotator());

	// One sky atmosphere: on the nearest body that has one, unless that is in scaled
	// space (it can't be scaled).
	astro::BodyId Nearest = astro::BodyId::Earth;
	double NearestDistance = 1e300;
	for (const astro::BodyId Body : {astro::BodyId::Earth, astro::BodyId::Mars})
	{
		const double Distance = ToLocal(astro::BodyStateRelativeTo(Body, Frame.Body(), Ut).position).Length();
		if (Distance < NearestDistance)
		{
			NearestDistance = Distance;
			Nearest = Body;
		}
	}
	const float Haze = HazeHere * UniverseDirectorPrivate::CVarHaze.GetValueOnGameThread();
	if (Nearest != AtmosphereBody || FMath::Abs(AtmosphereHaze - Haze) > 0.04f * Haze)  // (each change remakes the sky's tables)
	{
		AtmosphereHaze = Haze;
		ConfigureAtmosphere(Nearest);
	}
	const astro::Vec3d AtmosphereLocal = ToLocal(astro::BodyStateRelativeTo(Nearest, Frame.Body(), Ut).position);
	const bool bAtmosphereVisible = AtmosphereLocal.Length() < RenderDistance;
	Atmosphere->SetVisibility(bAtmosphereVisible);
	// The sky light captures the sky atmosphere; without one there is nothing to capture.
	if (SkyLight->bRealTimeCapture != bAtmosphereVisible)
	{
		SkyLight->SetRealTimeCaptureEnabled(bAtmosphereVisible);
	}
	if (bAtmosphereVisible)
	{
		Atmosphere->SetWorldLocation(PlanetSim::ToUnreal(AtmosphereLocal));
		const double RadiusKm = astro::GetBody(Nearest).meanRadius / 1000.0;
		PlanetSimQuality::UpdateAirView((GetCameraLocation() - PlanetSim::ToUnreal(AtmosphereLocal)).Size() / 1e5 - RadiusKm, RadiusKm);
	}
	UpdateSunShadows(Ut, bAtmosphereVisible);
	UpdateClouds(Ut, bAtmosphereVisible);
}

void AUniverseDirector::ConfigureAtmosphere(astro::BodyId Body)
{
	AtmosphereBody = Body;
	const double FloorKm = UniverseDirectorPrivate::AtmosphereFloorKm(Body);
	// Air as deep as astro::kAirScale says, and that much denser to the eye: the sky overhead as bright as a real one.
	constexpr float Air = static_cast<float>(astro::kAirScale);
	Atmosphere->SetBottomRadius(static_cast<float>(astro::GetBody(Body).meanRadius / 1000.0 - FloorKm));
	if (Body == astro::BodyId::Mars)
	{
		const float Denser = static_cast<float>(FMath::Exp(FloorKm / (11.1 * Air))) / Air;  // than at the mean radius
		// Thin CO2 with suspended dust: weak blue Rayleigh scattering, strong Mie
		// scattering by dust that absorbs blue (a butterscotch sky, bluish sunsets).
		Atmosphere->SetAtmosphereHeight(80.0f * Air + static_cast<float>(FloorKm));
		Atmosphere->SetRayleighScatteringScale(0.0008f * Denser);
		Atmosphere->SetRayleighExponentialDistribution(11.1f * Air);
		Atmosphere->SetMieScatteringScale(0.014f * Denser);
		Atmosphere->SetMieScattering(FLinearColor(1.0f, 0.8f, 0.62f));
		Atmosphere->SetMieAbsorptionScale(0.003f * Denser);
		Atmosphere->SetMieAbsorption(FLinearColor(0.12f, 0.4f, 0.9f));
		Atmosphere->SetMieAnisotropy(0.5f);
		Atmosphere->SetMieExponentialDistribution(11.1f * Air);
		Atmosphere->SetOtherAbsorptionScale(0.0f);
		Atmosphere->SetGroundAlbedo(FColor(110, 70, 45));
	}
	else
	{
		// Earth: the engine's defaults (US standard atmosphere, ozone), and haze by the weather.
		const float Floor = static_cast<float>(FloorKm), Denser = FMath::Exp(Floor / (8.0f * Air)) / Air, Hazier = AtmosphereHaze * FMath::Exp(Floor / 1.2f);
		Atmosphere->SetAtmosphereHeight(100.0f * Air + Floor);
		Atmosphere->SetRayleighScatteringScale(0.0331f * Denser);
		Atmosphere->SetRayleighExponentialDistribution(8.0f * Air);
		Atmosphere->SetMieScatteringScale(0.003996f * Hazier);
		Atmosphere->SetMieScattering(FLinearColor::White);
		Atmosphere->SetMieAbsorptionScale(0.000444f * Hazier);
		Atmosphere->SetMieAbsorption(FLinearColor::White);
		Atmosphere->SetMieAnisotropy(0.8f);
		Atmosphere->SetMieExponentialDistribution(1.2f);
		Atmosphere->SetOtherAbsorptionScale(0.001881f / Air);
		Atmosphere->OtherTentDistribution = {25.0f * Air, 1.0f, 15.0f * Air};  // ozone
		Atmosphere->MarkRenderStateDirty();
		Atmosphere->SetGroundAlbedo(FColor(170, 170, 170));
	}
}

astro::TrajectorySettings AUniverseDirector::PredictionSettings()
{
	astro::TrajectorySettings Settings;
	Settings.horizon = 500.0 * astro::kSecondsPerDay;  // long enough to show an encounter with another planet
	return Settings;
}

// --- Warp to a time ----------------------------------------------------------------

bool AUniverseDirector::WarpTo(double Ut)
{
	if (Ut <= GetUniversalTime() + 1.0)
	{
		return false;
	}
	// Any rails rate will do: AdvanceOnRails stops exactly at the target.
	if (!RequestWarpIndex(UUniverseSubsystem::GetWarpRates().Num() - 1))
	{
		return false;
	}
	WarpTargetUt = Ut;
	return true;
}

// --- Trajectory and maneuver nodes -------------------------------------------------

const std::vector<astro::TrajectoryPatch>& AUniverseDirector::GetActiveTrajectory() const
{
	using namespace UniverseDirectorPrivate;
	const AVessel* Vessel = ActiveVesselActor;
	if (!Vessel || bCrashed)
	{
		Trajectory.clear();
		return Trajectory;
	}
	const double Ut = GetUniversalTime();
	const astro::BodyId Body = GetVesselBody(Vessel);
	const bool bStale = TrajectoryAge > TrajectoryRefresh || TrajectoryVessel.Get() != Vessel || TrajectoryNodeRevision != Vessel->GetNodeRevision() ||
						Trajectory.empty() || Trajectory.front().body != Body || Ut > Trajectory.front().endTime || Ut < TrajectoryUt;
	if (!bStale)
	{
		return Trajectory;
	}

	std::vector<astro::ManeuverNode> Nodes(Vessel->GetManeuverNodes().GetData(), Vessel->GetManeuverNodes().GetData() + Vessel->GetManeuverNodes().Num());
	const astro::Orbit Orbit = GetActiveVesselOrbit();
	// While the node autopilot burns node 0, show what is left of it, applied now.
	if (const FManeuverAutopilot* Burn = Vessel->GetManeuverAutopilot(); Burn && Burn->IsBurning() && !Nodes.empty())
	{
		const astro::StateVector State = Orbit.StateAt(Ut);
		Nodes[0] = {Ut, astro::InertialToNode(State, Burn->GetRemaining())};
	}
	Trajectory = astro::PredictTrajectory(Body, Orbit, Ut, Nodes, PredictionSettings());
	TrajectoryAge = 0.0;
	TrajectoryVessel = Vessel;
	TrajectoryNodeRevision = Vessel->GetNodeRevision();
	TrajectoryUt = Ut;
	return Trajectory;
}

bool AUniverseDirector::StateBeforeNode(const std::vector<astro::TrajectoryPatch>& Patches, int32 NodeIndex, astro::StateVector& OutState)
{
	for (const astro::TrajectoryPatch& Patch : Patches)
	{
		if (Patch.end == astro::PatchEnd::Maneuver && Patch.maneuverIndex == NodeIndex)
		{
			OutState = Patch.orbit.StateAt(Patch.endTime);
			return true;
		}
	}
	return false;
}

bool AUniverseDirector::GetNodeBurnVector(const AVessel* Vessel, int32 NodeIndex, astro::Vec3d& OutBci) const
{
	if (!Vessel || !Vessel->GetManeuverNodes().IsValidIndex(NodeIndex))
	{
		return false;
	}
	if (NodeIndex == 0)
	{
		if (const FManeuverAutopilot* Burn = Vessel->GetManeuverAutopilot(); Burn && Burn->IsBurning())
		{
			OutBci = Burn->GetRemaining();
			return true;
		}
	}
	astro::StateVector State;
	if (Vessel == ActiveVesselActor)
	{
		if (!StateBeforeNode(GetActiveTrajectory(), NodeIndex, State))
		{
			return false;
		}
	}
	else
	{
		const std::vector<astro::ManeuverNode> Nodes(Vessel->GetManeuverNodes().GetData(),
			Vessel->GetManeuverNodes().GetData() + Vessel->GetManeuverNodes().Num());
		const astro::BodyId Body = GetVesselBody(Vessel);
		const double Ut = GetUniversalTime();
		const astro::Orbit Orbit = astro::Orbit::FromStateVector(GetVesselState(Vessel), astro::GetBody(Body).mu, Ut);
		if (!StateBeforeNode(astro::PredictTrajectory(Body, Orbit, Ut, Nodes, PredictionSettings()), NodeIndex, State))
		{
			return false;
		}
	}
	OutBci = astro::NodeToInertial(State, Vessel->GetManeuverNodes()[NodeIndex].deltaV);
	return true;
}

TOptional<astro::Encounter> AUniverseDirector::GetActiveEncounter() const
{
	const std::vector<astro::TrajectoryPatch>& Patches = GetActiveTrajectory();
	for (int32 Index = 1; Index < static_cast<int32>(Patches.size()); ++Index)
	{
		if (Patches[Index - 1].end == astro::PatchEnd::SoiEntry)
		{
			if (const std::optional<astro::Encounter> Found = astro::FindEncounter(Patches, Patches[Index].body))
			{
				return *Found;
			}
		}
	}
	return {};
}

int32 AUniverseDirector::AddNodeAt(double Ut)
{
	if (!ActiveVesselActor || Ut <= GetUniversalTime())
	{
		return INDEX_NONE;
	}
	return ActiveVesselActor->AddManeuverNode({Ut, astro::Vec3d()});
}

namespace UniverseDirectorPrivate
{
	// The patch a new plan starts from: after the last node, or the current one.
	const astro::TrajectoryPatch* PlanningPatch(const std::vector<astro::TrajectoryPatch>& Patches, const AVessel& Vessel)
	{
		if (Patches.empty())
		{
			return nullptr;
		}
		const TArray<astro::ManeuverNode>& Nodes = Vessel.GetManeuverNodes();
		if (Nodes.Num() == 0)
		{
			return &Patches.front();
		}
		const double LastNode = Nodes.Last().ut;
		for (const astro::TrajectoryPatch& Patch : Patches)
		{
			if (Patch.startTime >= LastNode)
			{
				return &Patch;
			}
		}
		return &Patches.back();
	}

	FString FormatDeltaV(const astro::Vec3d& DeltaV)
	{
		return FString::Printf(TEXT("%.1f m/s"), DeltaV.Length());
	}
}

bool AUniverseDirector::PlanCircularizeAtApsis(bool bApoapsis)
{
	// Plan from the vessel's state right now, not the cached prediction.
	InvalidateTrajectory();
	using namespace UniverseDirectorPrivate;
	AVessel* Vessel = ActiveVesselActor;
	const astro::TrajectoryPatch* Patch = Vessel ? PlanningPatch(GetActiveTrajectory(), *Vessel) : nullptr;
	if (!Patch)
	{
		return false;
	}
	const double After = FMath::Max(Patch->startTime, GetUniversalTime()) + 1.0;
	const std::optional<double> Time = bApoapsis ? astro::NextApoapsisTime(Patch->orbit, After) : astro::NextPeriapsisTime(Patch->orbit, After);
	if (!Time || (Patch->end != astro::PatchEnd::Horizon && *Time > Patch->endTime))
	{
		StatusMessage = bApoapsis ? TEXT("No apoapsis ahead on this trajectory.") : TEXT("No periapsis ahead on this trajectory.");
		return false;
	}
	const astro::ManeuverNode Node = astro::PlanCircularize(Patch->orbit, *Time);
	Vessel->AddManeuverNode(Node);
	StatusMessage = FString::Printf(TEXT("Circularize at %s: %s."), bApoapsis ? TEXT("apoapsis") : TEXT("periapsis"), *FormatDeltaV(Node.deltaV));
	return true;
}

bool AUniverseDirector::PlanTransferToBody(astro::BodyId TargetBody, double PeriapsisAltitude)
{
	// Plan from the vessel's state right now, not the cached prediction.
	InvalidateTrajectory();
	using namespace UniverseDirectorPrivate;
	AVessel* Vessel = ActiveVesselActor;
	const astro::TrajectoryPatch* Patch = Vessel ? PlanningPatch(GetActiveTrajectory(), *Vessel) : nullptr;
	if (!Patch)
	{
		return false;
	}
	const double Now = FMath::Max(Patch->startTime, GetUniversalTime());
	// A moon of this body, or another planet (around the same parent).
	const bool bPlanet = astro::GetBody(TargetBody).parent == astro::GetBody(Patch->body).parent && TargetBody != Patch->body;
	const astro::TransferPlan Plan = bPlanet ? astro::PlanInterplanetaryTransfer(Patch->body, Patch->orbit, Now, TargetBody, PeriapsisAltitude)
											 : astro::PlanTransfer(Patch->body, Patch->orbit, Now, TargetBody, PeriapsisAltitude);
	StatusMessage = UTF8_TO_TCHAR(Plan.message.c_str());
	if (!Plan.ok)
	{
		return false;
	}
	Vessel->AddManeuverNode(Plan.node);
	SetTargetBody(TargetBody);
	return true;
}

bool AUniverseDirector::PlanCourseCorrection(double PeriapsisAltitude, double DelaySeconds)
{
	// Plan from the vessel's state right now, not the cached prediction.
	InvalidateTrajectory();
	using namespace UniverseDirectorPrivate;
	AVessel* Vessel = ActiveVesselActor;
	const astro::TrajectoryPatch* Patch = Vessel ? PlanningPatch(GetActiveTrajectory(), *Vessel) : nullptr;
	if (!Patch)
	{
		return false;
	}
	astro::BodyId TargetBody = astro::BodyId::Moon;
	if (Target.bValid && Target.bIsBody)
	{
		TargetBody = Target.Body;
	}
	else if (const TOptional<astro::Encounter> Encounter = GetActiveEncounter())
	{
		TargetBody = Encounter->body;
	}
	const double NodeUt = FMath::Max(Patch->startTime, GetUniversalTime()) + DelaySeconds;
	// Already inside the target's SOI: set the periapsis on this orbit directly.
	const astro::TransferPlan Plan = Patch->body == TargetBody ? astro::PlanPeriapsisChange(Patch->body, Patch->orbit, NodeUt, PeriapsisAltitude)
															   : astro::PlanCorrection(Patch->body, Patch->orbit, NodeUt, TargetBody, PeriapsisAltitude);
	StatusMessage = UTF8_TO_TCHAR(Plan.message.c_str());
	if (Plan.ok && Plan.node.deltaV.Length() < 0.005)
	{
		StatusMessage = TEXT("On course: no correction needed.");
		return true;
	}
	if (Plan.node.deltaV.Length() <= 0.0 || (!Plan.ok && Plan.encounter.patchIndex < 0))
	{
		return false;
	}
	Vessel->AddManeuverNode(Plan.node);
	return Plan.ok;
}

bool AUniverseDirector::PlanCapture()
{
	// Plan from the vessel's state right now, not the cached prediction.
	InvalidateTrajectory();
	using namespace UniverseDirectorPrivate;
	AVessel* Vessel = ActiveVesselActor;
	if (!Vessel)
	{
		return false;
	}
	const std::vector<astro::TrajectoryPatch>& Patches = GetActiveTrajectory();
	const astro::TrajectoryPatch* Patch = PlanningPatch(Patches, *Vessel);
	if (!Patch)
	{
		return false;
	}
	// Prefer the next SOI the trajectory enters after the planning point.
	const astro::TrajectoryPatch* Arrival = Patch;
	for (size_t Index = 1; Index < Patches.size(); ++Index)
	{
		if (Patches[Index].startTime >= Patch->startTime && Patches[Index - 1].end == astro::PatchEnd::SoiEntry)
		{
			Arrival = &Patches[Index];
			break;
		}
	}
	const std::optional<double> Periapsis = astro::NextPeriapsisTime(Arrival->orbit, FMath::Max(Arrival->startTime, GetUniversalTime()) + 1.0);
	if (!Periapsis || (Arrival->end != astro::PatchEnd::Horizon && *Periapsis > Arrival->endTime))
	{
		StatusMessage = TEXT("No periapsis ahead to capture at.");
		return false;
	}
	const astro::ManeuverNode Node = astro::PlanCircularize(Arrival->orbit, *Periapsis);
	Vessel->AddManeuverNode(Node);
	StatusMessage = FString::Printf(TEXT("Capture at %s periapsis (%.0f km): %s."), *PlanetSim::BodyName(Arrival->body),
		(Arrival->orbit.PeriapsisRadius() - astro::GetBody(Arrival->body).meanRadius) / 1000.0, *FormatDeltaV(Node.deltaV));
	return true;
}

bool AUniverseDirector::ExecuteNextNode()
{
	if (!ActiveVesselActor || ActiveVesselActor->GetManeuverNodes().Num() == 0)
	{
		StatusMessage = TEXT("No maneuver node to fly.");
		return false;
	}
	ActiveVesselActor->StartManeuverAutopilot();
	return true;
}

bool AUniverseDirector::WarpToNextNode()
{
	using namespace UniverseDirectorPrivate;
	AVessel* Vessel = ActiveVesselActor;
	if (!Vessel || Vessel->GetManeuverNodes().Num() == 0)
	{
		StatusMessage = TEXT("No maneuver node to warp to.");
		return false;
	}
	astro::Vec3d Burn;
	const double BurnTime = GetNodeBurnVector(Vessel, 0, Burn) ? Vessel->EstimateBurnTime(Burn.Length()) : 0.0;
	const double Arrive = Vessel->GetManeuverNodes()[0].ut - 0.5 * (FMath::IsFinite(BurnTime) ? BurnTime : 0.0) - WarpLeadSeconds;
	if (Arrive <= GetUniversalTime() + 1.0)
	{
		StatusMessage = TEXT("The burn starts in less than a minute.");
		return false;
	}
	return WarpTo(Arrive);
}

// --- Navigation and target -----------------------------------------------------

void AUniverseDirector::CycleNavSpeedMode()
{
	const FNavVectors Nav = GetNavVectors(ActiveVesselActor);
	switch (Nav.Mode)
	{
	case ENavSpeedMode::Surface: NavSpeedMode = ENavSpeedMode::Orbit; break;
	case ENavSpeedMode::Orbit: NavSpeedMode = Target.bValid ? ENavSpeedMode::Target : ENavSpeedMode::Surface; break;
	default: NavSpeedMode = ENavSpeedMode::Surface; break;
	}
}

FNavVectors AUniverseDirector::GetNavVectors(const AVessel* Vessel) const
{
	using namespace UniverseDirectorPrivate;
	FNavVectors Nav;
	if (!Vessel)
	{
		return Nav;
	}
	const astro::BodyId Body = GetVesselBody(Vessel);
	const astro::StateVector State = GetVesselState(Vessel);
	const double Radius = State.position.Length();
	const astro::Vec3d Up = State.position.Normalized();
	astro::Vec3d East = astro::Cross(astro::BodySpinAxis(Body), Up);
	East = East.LengthSquared() > 1e-12 ? East.Normalized() : astro::Cross(astro::Vec3d(1.0, 0.0, 0.0), Up).Normalized();
	const astro::Vec3d North = astro::Cross(Up, East);
	const astro::Vec3d SurfaceVelocity = State.velocity - astro::Cross(astro::BodyAngularVelocity(Body), State.position);

	astro::StateVector TargetState;
	const bool bTarget = !(Target.bValid && !Target.bIsBody && Target.Vessel.Get() == Vessel) && GetTargetState(Body, TargetState);
	ENavSpeedMode Mode = NavSpeedMode;
	if (Mode == ENavSpeedMode::Auto)
	{
		Mode = Radius - astro::GetBody(Body).meanRadius < RotatingFrameAltitude(Body) ? ENavSpeedMode::Surface : ENavSpeedMode::Orbit;
	}
	if (Mode == ENavSpeedMode::Target && !bTarget)
	{
		Mode = ENavSpeedMode::Orbit;
	}
	const astro::Vec3d Velocity = Mode == ENavSpeedMode::Surface ? SurfaceVelocity
								: Mode == ENavSpeedMode::Target ? State.velocity - TargetState.velocity
																: State.velocity;
	Nav.Mode = Mode;
	Nav.Speed = Velocity.Length();

	astro::Vec3d Normal = astro::Cross(State.position, State.velocity);
	Normal = Normal.LengthSquared() > 0.0 ? Normal.Normalized() : North;
	const astro::Vec3d OrbitalPrograde = State.velocity.LengthSquared() > 0.0 ? State.velocity.Normalized() : Up;

	Nav.Up = BciDirectionToWorld(Up);
	Nav.North = BciDirectionToWorld(North);
	Nav.East = BciDirectionToWorld(East);
	Nav.Prograde = BciDirectionToWorld(Velocity.Length() > 1e-3 ? Velocity.Normalized() : Up);
	Nav.Normal = BciDirectionToWorld(Normal);
	Nav.RadialOut = BciDirectionToWorld(astro::Cross(OrbitalPrograde, Normal));

	astro::Vec3d Burn;
	if (Vessel->GetManeuverNodes().Num() > 0 && GetNodeBurnVector(Vessel, 0, Burn) && Burn.Length() > 0.01)
	{
		Nav.bHasManeuver = true;
		Nav.Maneuver = BciDirectionToWorld(Burn.Normalized());
	}
	if (bTarget)
	{
		const astro::Vec3d ToTarget = TargetState.position - State.position;
		if (ToTarget.LengthSquared() > 0.0)
		{
			Nav.bHasTarget = true;
			Nav.Target = BciDirectionToWorld(ToTarget.Normalized());
		}
	}
	return Nav;
}

bool AUniverseDirector::GetSasDirection(const AVessel* Vessel, ESasMode Mode, FVector& OutWorld) const
{
	const FNavVectors Nav = GetNavVectors(Vessel);
	switch (Mode)
	{
	case ESasMode::Prograde: OutWorld = Nav.Prograde; return true;
	case ESasMode::Retrograde: OutWorld = -Nav.Prograde; return true;
	case ESasMode::Normal: OutWorld = Nav.Normal; return true;
	case ESasMode::AntiNormal: OutWorld = -Nav.Normal; return true;
	case ESasMode::RadialOut: OutWorld = Nav.RadialOut; return true;
	case ESasMode::RadialIn: OutWorld = -Nav.RadialOut; return true;
	case ESasMode::Maneuver: OutWorld = Nav.Maneuver; return Nav.bHasManeuver;
	case ESasMode::Target: OutWorld = Nav.Target; return Nav.bHasTarget;
	case ESasMode::AntiTarget: OutWorld = -Nav.Target; return Nav.bHasTarget;
	default: return false;
	}
}

void AUniverseDirector::SetTargetBody(astro::BodyId Body)
{
	Target = FNavTarget();
	Target.bValid = true;
	Target.bIsBody = true;
	Target.Body = Body;
}

void AUniverseDirector::SetTargetVessel(AVessel* Vessel)
{
	Target = FNavTarget();
	if (Vessel && Vessel != ActiveVesselActor)
	{
		Target.bValid = true;
		Target.bIsBody = false;
		Target.Vessel = Vessel;
	}
}

FString AUniverseDirector::GetTargetName() const
{
	if (!Target.bValid)
	{
		return FString();
	}
	if (Target.bIsBody)
	{
		return PlanetSim::BodyName(Target.Body);
	}
	const AVessel* Vessel = Target.Vessel.Get();
	return Vessel ? Vessel->GetVesselName() : FString();
}

bool AUniverseDirector::GetTargetState(astro::BodyId RelativeTo, astro::StateVector& OutState) const
{
	if (!Target.bValid)
	{
		return false;
	}
	const double Ut = GetUniversalTime();
	if (Target.bIsBody)
	{
		OutState = astro::BodyStateRelativeTo(Target.Body, RelativeTo, Ut);
		return true;
	}
	const AVessel* Vessel = Target.Vessel.Get();
	if (!Vessel)
	{
		return false;
	}
	OutState = GetVesselState(Vessel);
	const astro::BodyId Body = GetVesselBody(Vessel);
	if (Body != RelativeTo)
	{
		const astro::StateVector Offset = astro::BodyStateRelativeTo(Body, RelativeTo, Ut);
		OutState.position += Offset.position;
		OutState.velocity += Offset.velocity;
	}
	return true;
}

// --- Map view --------------------------------------------------------------------

void AUniverseDirector::SetMapActive(bool bActive)
{
	bMapActive = bActive && MapView != nullptr;
	APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	if (!PlayerController)
	{
		return;
	}
	if (bMapActive)
	{
		MapView->OnMapOpened();
		PlayerController->SetViewTarget(MapView);
	}
	else if (ActiveVesselActor)
	{
		PlayerController->SetViewTarget(ActiveVesselActor);
	}
}
