#include "Planets/AuroraActor.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

#include "Astro/SolarSystem.h"
#include "Astro/Time.h"
#include "Flight/QualitySettings.h"
#include "PlanetSim.h"
#include "Weather/Aurora.h"

namespace AuroraPrivate
{
	TAutoConsoleVariable<float> CVarBrightness(TEXT("ps.AuroraBrightness"), 1.0f, TEXT("Brightness of the aurora (0: off)."), ECVF_Default);

	constexpr double SphereRadiusCm = 3.0e8;     // beyond every cloud, which is all that matters
	constexpr double ClockWrap = 14400.0;        // s: where the shader's patterns close
	constexpr double MaxClockRate = 30.0;        // times real time
	constexpr double SpaceAltitudeKm = 60.0;     // above this the aurora is in front of the clouds
	constexpr double HighestKm = 320.0;          // the aurora's top (Aurora.ush)
	constexpr double Overscan = 1.06;            // the texture reaches a little past the screen's edge
	constexpr double FarthestKm = 46000.0;       // too small to see from further away
	constexpr double SmallKm = 800.0;            // above this it is traced at twice the resolution: the curtains are small, and few
	constexpr double Kept = 0.88;                // how much of the last picture stays in the next
	constexpr double KeptWithin = 0.25;          // a camera that moved further in a frame, as a share of its height, starts anew

	FVector PoleDirection()
	{
		const double Latitude = FMath::DegreesToRadians(weather::kGeomagneticPoleLatitudeDeg);
		const double Longitude = FMath::DegreesToRadians(weather::kGeomagneticPoleLongitudeDeg);
		return FVector(FMath::Cos(Latitude) * FMath::Cos(Longitude), FMath::Cos(Latitude) * FMath::Sin(Longitude), FMath::Sin(Latitude));
	}

	// Kilometres here and in the shader are those of real air: the aurora hangs where it thins out.
	constexpr double AuroraKmPerCm = 1e-5 / astro::kAirScale;
	double EarthRadiusKm() { return 100.0 * astro::GetBody(astro::BodyId::Earth).meanRadius * AuroraKmPerCm; }

	FLinearColor ToColor(const FVector& V)
	{
		return FLinearColor(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z), 0.0f);
	}
}

AAuroraActor::AAuroraActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;  // after the player's camera
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetVisibility(false);
	RootComponent = Mesh;
}

void AAuroraActor::Setup()
{
	using namespace AuroraPrivate;
	auto Instance = [this](const TCHAR* Path) -> UMaterialInstanceDynamic* {
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		return Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
	};
	Trace = Instance(TEXT("/Game/PlanetSim/Materials/M_AuroraTrace.M_AuroraTrace"));
	FromBelow = Instance(TEXT("/Game/PlanetSim/Materials/M_Aurora.M_Aurora"));
	FromSpace = Instance(TEXT("/Game/PlanetSim/Materials/M_AuroraSpace.M_AuroraSpace"));

	// A sphere seen from inside.
	constexpr int32 Rings = 16, Segments = 32;
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	for (int32 Ring = 0; Ring <= Rings; ++Ring)
	{
		const double Polar = UE_DOUBLE_PI * Ring / Rings;
		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Segment / Segments;
			Vertices.Add(SphereRadiusCm * FVector(FMath::Sin(Polar) * FMath::Cos(Angle), FMath::Sin(Polar) * FMath::Sin(Angle), FMath::Cos(Polar)));
		}
	}
	for (int32 Ring = 0; Ring < Rings; ++Ring)
	{
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const int32 P = Ring * (Segments + 1) + Segment;
			Triangles.Append({P, P + 1, P + Segments + 2, P, P + Segments + 2, P + Segments + 1});
		}
	}
	Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, TArray<FVector>(), TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
}

bool AAuroraActor::IsShown() const
{
	return Mesh->IsVisible();
}

void AAuroraActor::Hide()
{
	bWanted = false;
	LastView.bValid = false;
	Mesh->SetVisibility(false);
}

void AAuroraActor::UpdateAurora(const FTransform& Earth, const FVector& ToSun, double Ut)
{
	EarthNow = Earth;
	ToSunNow = ToSun;
	UtNow = Ut;
	bWanted = true;
}

void AAuroraActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bWanted)
	{
		bWanted = false;
		Draw();
	}
}

bool AAuroraActor::CouldBeSeen(const FVector& CameraKm, const FVector& SunDirection, double InActivity)
{
	using namespace AuroraPrivate;
	const double Distance = CameraKm.Size();
	const double AltitudeKm = Distance - EarthRadiusKm();
	if (AltitudeKm > SpaceAltitudeKm)
	{
		return AltitudeKm < FarthestKm;
	}
	// Under the sky: dark enough, and within sight of the oval (its top is above the horizon from
	// 18 degrees away; the folds reach a few degrees past its middle).
	const FVector Up = CameraKm / FMath::Max(Distance, 1.0);
	const double Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Up, SunDirection), -1.0, 1.0)));
	if (Elevation > -4.0)
	{
		return false;
	}
	const double Horizon = FMath::RadiansToDegrees(FMath::Acos(EarthRadiusKm() / (EarthRadiusKm() + HighestKm)));
	const double Colatitude = FMath::RadiansToDegrees(FMath::Acos(FMath::Min(FMath::Abs(FVector::DotProduct(Up, PoleDirection())), 1.0)));
	return Colatitude < weather::AuroraColatitudeDeg(InActivity, 1.0) + Horizon + 5.0;
}

void AAuroraActor::Draw()
{
	using namespace AuroraPrivate;
	const APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!Player || !Player->PlayerCameraManager)
	{
		Hide();
		return;
	}
	const FMinimalViewInfo& Pose = Player->PlayerCameraManager->GetCameraCacheView();
	const FVector Camera = Pose.Location;
	const FTransform& Earth = EarthNow;
	const double Ut = UtNow;
	Activity = ActivityOverride >= 0.0f ? FMath::Min(ActivityOverride, 1.0f) : static_cast<float>(weather::AuroraActivity(astro::ClockSeconds(Ut)));
	// Its own clock: game time, but never racing.
	const double RealSeconds = GetWorld()->GetDeltaSeconds();
	Time = Time < 0.0 ? FMath::Fmod(FMath::Abs(Ut), ClockWrap) : FMath::Fmod(Time + FMath::Clamp(Ut - LastUt, 0.0, RealSeconds * MaxClockRate), ClockWrap);
	LastUt = Ut;

	auto BodyFixed = [&Earth](const FVector& World) {
		const FVector Local = Earth.InverseTransformVectorNoScale(World);
		return FVector(Local.X, -Local.Y, Local.Z);
	};
	const FVector CameraKm = BodyFixed(Camera - Earth.GetLocation()) * AuroraKmPerCm;
	const FVector Sun = BodyFixed(ToSunNow);
	const float Brightness = CVarBrightness.GetValueOnGameThread();
	if (!Trace || !FromBelow || !FromSpace || Brightness <= 0.0f || !CouldBeSeen(CameraKm, Sun, Activity))
	{
		Hide();
		return;
	}

	// The texture: a share of the screen's size.
	int32 Width = 0, Height = 0;
	Player->GetViewportSize(Width, Height);
	Width = FMath::Max(Width, 320);
	Height = FMath::Max(Height, 180);
	const double AltitudeKm = CameraKm.Size() - EarthRadiusKm();
	const float Scale = FMath::Min(PlanetSimQuality::AuroraResolution() * (AltitudeKm > SmallKm ? 2.0f : 1.0f), 1.0f);
	const int32 TargetWidth = FMath::CeilToInt32(Width * Scale), TargetHeight = FMath::CeilToInt32(Height * Scale);
	for (TObjectPtr<UTextureRenderTarget2D>& Each : Targets)
	{
		if (!Each)
		{
			Each = NewObject<UTextureRenderTarget2D>(this);
			Each->RenderTargetFormat = RTF_RGBA16f;
			Each->ClearColor = FLinearColor::Black;
			Each->AddressX = TA_Clamp;
			Each->AddressY = TA_Clamp;
			Each->bAutoGenerateMips = false;
			Each->InitAutoFormat(TargetWidth, TargetHeight);
			Each->UpdateResourceImmediate(true);
			LastView.bValid = false;
		}
		else if (Each->SizeX != TargetWidth || Each->SizeY != TargetHeight)
		{
			Each->ResizeTarget(TargetWidth, TargetHeight);
			LastView.bValid = false;
		}
	}
	++FrameCounter;
	UTextureRenderTarget2D* Target = Targets[FrameCounter % 2];
	UTextureRenderTarget2D* LastTarget = Targets[(FrameCounter + 1) % 2];

	// The camera it is traced for. (The field of view is the horizontal one at 16:9; wider or
	// narrower windows may keep either one: cover both.)
	const FRotationMatrix Axes(Pose.Rotation);
	const double Aspect = static_cast<double>(Width) / Height;
	const double Tangent = FMath::Tan(FMath::DegreesToRadians(0.5 * Pose.FOV));
	const double TanX = Overscan * Tangent * FMath::Max(1.0, Aspect * 9.0 / 16.0);
	const double TanY = Overscan * Tangent * FMath::Max(1.0 / Aspect, 9.0 / 16.0);
	const FVector Forward = Axes.GetUnitAxis(EAxis::X), Right = Axes.GetUnitAxis(EAxis::Y), Up = Axes.GetUnitAxis(EAxis::Z);

	const bool bSpace = AltitudeKm > SpaceAltitudeKm;
	Trace->SetVectorParameterValue(TEXT("CameraKm"), ToColor(CameraKm));
	Trace->SetVectorParameterValue(TEXT("Forward"), ToColor(BodyFixed(Forward)));
	Trace->SetVectorParameterValue(TEXT("Right"), ToColor(BodyFixed(Right) * TanX));
	Trace->SetVectorParameterValue(TEXT("Up"), ToColor(BodyFixed(Up) * TanY));
	Trace->SetVectorParameterValue(TEXT("Sun"), ToColor(Sun));
	Trace->SetVectorParameterValue(TEXT("Pole"), ToColor(PoleDirection()));
	Trace->SetScalarParameterValue(TEXT("AuroraTime"), static_cast<float>(Time));
	Trace->SetScalarParameterValue(TEXT("Activity"), Activity);
	Trace->SetScalarParameterValue(TEXT("Steps"), static_cast<float>(PlanetSimQuality::AuroraSteps()));
	Trace->SetScalarParameterValue(TEXT("Frame"), static_cast<float>(FrameCounter % 64));
	Trace->SetScalarParameterValue(TEXT("EarthRadiusKm"), static_cast<float>(EarthRadiusKm()));
	// From far out the airglow is a hair's breadth next to the day side: gone.
	Trace->SetScalarParameterValue(TEXT("Airglow"), static_cast<float>(FMath::SmoothStep(60.0, 150.0, AltitudeKm) * (1.0 - FMath::SmoothStep(300.0, 1200.0, AltitudeKm))));
	FView ThisView;
	ThisView.Forward = BodyFixed(Forward);
	ThisView.Right = BodyFixed(Right) / TanX;
	ThisView.Up = BodyFixed(Up) / TanY;
	ThisView.CameraKm = CameraKm;
	ThisView.bValid = true;
	const bool bKeep = LastView.bValid && FVector::Dist(LastView.CameraKm, CameraKm) < KeptWithin * FMath::Max(AltitudeKm, 40.0);
	Trace->SetScalarParameterValue(TEXT("Kept"), bKeep ? static_cast<float>(Kept) : 0.0f);
	Trace->SetVectorParameterValue(TEXT("LastForward"), ToColor(LastView.Forward));
	Trace->SetVectorParameterValue(TEXT("LastRight"), ToColor(LastView.Right));
	Trace->SetVectorParameterValue(TEXT("LastUp"), ToColor(LastView.Up));
	Trace->SetVectorParameterValue(TEXT("LastCameraKm"), ToColor(LastView.CameraKm));
	Trace->SetTextureParameterValue(TEXT("Last"), LastTarget);
	LastView = ThisView;
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(this, Target, Trace);

	UMaterialInstanceDynamic* View = bSpace ? FromSpace : FromBelow;
	View->SetTextureParameterValue(TEXT("AuroraMap"), Target);
	View->SetVectorParameterValue(TEXT("Forward"), ToColor(Forward));
	View->SetVectorParameterValue(TEXT("Right"), ToColor(Right / TanX));
	View->SetVectorParameterValue(TEXT("Up"), ToColor(Up / TanY));
	View->SetScalarParameterValue(TEXT("Bright"), Brightness);
	// What is nearer than this hides it: anything at all from below, from space only the vessel
	// (the trace itself ends at the Earth).
	View->SetScalarParameterValue(TEXT("BehindCm"), bSpace ? 3.0e6f : 1.0e12f);
	if (Mesh->GetMaterial(0) != View)
	{
		Mesh->SetMaterial(0, View);
	}
	SetActorLocation(Camera);
	Mesh->SetVisibility(true);
}
