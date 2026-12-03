#include "UI/FlightHUD.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"
#include "SceneView.h"
#include "UnrealClient.h"

#include "Astro/Atmosphere.h"
#include "Astro/Constants.h"
#include "Astro/Kepler.h"
#include "Astro/Trajectory.h"
#include "Flight/AscentAutopilot.h"
#include "Flight/ManeuverAutopilot.h"
#include "Flight/MapView.h"
#include "UI/HudDraw.h"
#include "UI/MainMenuHUD.h"
#include "UI/Navball.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"

namespace FlightHUDPrivate
{
	using namespace PlanetSimHud;

	const FLinearColor TextColor(0.88f, 0.94f, 1.0f);
	const FLinearColor DimText(0.62f, 0.68f, 0.75f);
	const FLinearColor Accent(1.0f, 0.62f, 0.25f);
	const FLinearColor PanelColor(0.02f, 0.03f, 0.05f, 0.68f);
	const FLinearColor OrbitColor(0.25f, 0.8f, 1.0f);
	const FLinearColor PlannedColor(1.0f, 0.65f, 0.2f);
	const FLinearColor OtherSoiColor(0.75f, 0.5f, 1.0f);
	const FLinearColor ImpactColor(1.0f, 0.3f, 0.25f);

	FString Situation(const AUniverseDirector& Director, const AVessel& Vessel)
	{
		const astro::BodyId Body = Director.GetVesselBody(&Vessel);
		const astro::BodyInfo& Info = astro::GetBody(Body);
		const astro::StateVector State = Director.GetVesselState(&Vessel);
		const astro::Orbit Orbit = astro::Orbit::FromStateVector(State, Info.mu, Director.GetUniversalTime());
		const FString Name = PlanetSim::BodyName(Body);
		if (Vessel.GetConditions().bSplashed)
		{
			return FString::Printf(TEXT("Splashed down on %s"), *Name);
		}
		if (Vessel.GetConditions().bLanded)
		{
			return FString::Printf(TEXT("Landed on %s"), *Name);
		}
		const double SurfaceSpeed = (State.velocity - astro::Cross(astro::BodyAngularVelocity(Body), State.position)).Length();
		if (State.position.Length() - Info.meanRadius < 200.0 && SurfaceSpeed < 1.0)
		{
			return FString::Printf(TEXT("Landed on %s"), *Name);
		}
		if (!Orbit.IsElliptic())
		{
			return FString::Printf(TEXT("Escaping %s"), *Name);
		}
		if (Orbit.PeriapsisRadius() < Info.meanRadius + Info.atmosphereHeight)
		{
			return FString::Printf(TEXT("Suborbital, %s"), *Name);
		}
		return FString::Printf(TEXT("Orbiting %s"), *Name);
	}

	FString OrbitSummary(const astro::Orbit& Orbit, astro::BodyId Body)
	{
		const double Radius = astro::GetBody(Body).meanRadius;
		if (!Orbit.IsElliptic())
		{
			return FString::Printf(TEXT("Pe %s, escape"), *FormatDistance(Orbit.PeriapsisRadius() - Radius));
		}
		return FString::Printf(TEXT("Ap %s  Pe %s"), *FormatDistance(Orbit.ApoapsisRadius() - Radius), *FormatDistance(Orbit.PeriapsisRadius() - Radius));
	}
}

// --- Widgets ---------------------------------------------------------------------------

bool APlanetSimFlightHUD::IsMouseIn(const FVector2D& Position, const FVector2D& Size) const
{
	return Mouse.X >= Position.X && Mouse.Y >= Position.Y && Mouse.X <= Position.X + Size.X && Mouse.Y <= Position.Y + Size.Y;
}

void APlanetSimFlightHUD::Panel(const FVector2D& Position, const FVector2D& Size)
{
	PlanetSimHud::FillRect(Canvas, Position, Size, FlightHUDPrivate::PanelColor);
	bMouseOverUi |= IsMouseIn(Position, Size);
}

void APlanetSimFlightHUD::Label(const FString& Text, const FVector2D& Position, const FLinearColor& Color, float Scale, float Alignment)
{
	PlanetSimHud::Text(Canvas, Text, Position, Color, Scale * S, Alignment);
}

bool APlanetSimFlightHUD::Button(const FVector2D& Position, const FVector2D& Size, const FString& Text, bool bActive, bool bEnabled)
{
	using namespace PlanetSimHud;
	const bool bHover = bEnabled && IsMouseIn(Position, Size);
	bMouseOverUi |= IsMouseIn(Position, Size);
	const FLinearColor Fill = bActive ? FLinearColor(0.12f, 0.42f, 0.85f, 0.92f)
							: bHover  ? FLinearColor(0.28f, 0.30f, 0.36f, 0.92f)
									  : FLinearColor(0.10f, 0.11f, 0.14f, 0.88f);
	FillRect(Canvas, Position, Size, Fill);
	OutlineRect(Canvas, Position, Size, FLinearColor(0.4f, 0.45f, 0.55f, 0.6f), 1.0f);
	const float Scale = 0.95f * S;
	const FVector2D TextExtent = TextSize(Canvas, Text, Scale);
	PlanetSimHud::Text(Canvas, Text, FVector2D(Position.X + Size.X * 0.5, Position.Y + (Size.Y - TextExtent.Y) * 0.5),
		bEnabled ? FLinearColor::White : FLinearColor(0.5f, 0.5f, 0.5f), Scale, 0.5f);
	if (bHover && bClick && !bClickUsed)
	{
		bClickUsed = true;
		return true;
	}
	return false;
}

// --- Frame -----------------------------------------------------------------------------

void APlanetSimFlightHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Director.IsValid())
	{
		for (TActorIterator<AUniverseDirector> It(GetWorld()); It; ++It)
		{
			Director = *It;
			break;
		}
	}
	AUniverseDirector* D = Director.Get();
	AVessel* Vessel = D ? D->GetActiveVesselActor() : nullptr;
	if (!D || !Vessel || !Canvas || !PlayerOwner)
	{
		return;
	}

	S = FMath::Max(0.75f, Canvas->ClipY / 1080.0f);
	RealDelta = GetWorld()->DeltaRealTimeSeconds;
	float MouseX = 0.0f, MouseY = 0.0f;
	if (PlayerOwner->GetMousePosition(MouseX, MouseY))
	{
		Mouse = FVector2D(MouseX, MouseY);
	}
	bClick = PlayerOwner->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	bMouseDown = PlayerOwner->IsInputKeyDown(EKeys::LeftMouseButton);
	bClickUsed = false;
	bMouseOverUi = false;
	// Esc (F10 in the editor, where Esc stops play) opens the main menu.
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::Escape) || PlayerOwner->WasInputKeyJustPressed(EKeys::F10))
	{
		AMainMenuHUD::OpenMenu(PlayerOwner);
		return;
	}
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::F1))
	{
		bShowUi = !bShowUi;
	}
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::F3))
	{
		bShowDebug = !bShowDebug;
	}
	if (!bShowUi)
	{
		return;
	}
	SelectedNode = Vessel->GetManeuverNodes().Num() > 0 ? FMath::Clamp(SelectedNode, 0, Vessel->GetManeuverNodes().Num() - 1) : 0;

	const bool bMap = D->IsMapActive();
	if (bMap)
	{
		DrawMapOverlay(*D, *Vessel);
	}
	DrawTopBar(*D);
	const float InfoBottom = DrawInfoPanel(*D, *Vessel, FVector2D(12.0f * S, 12.0f * S));
	if (bMap)
	{
		DrawTrackingPanel(*D, FVector2D(12.0f * S, InfoBottom + 10.0f * S));
	}
	else
	{
		DrawStaging(*Vessel, FVector2D(12.0f * S, InfoBottom + 10.0f * S));
	}
	DrawNavballCluster(*D, *Vessel);
	DrawNodePanel(*D, *Vessel);
	if (bShowDebug)
	{
		DrawDebugText(*D, *Vessel);
	}
	DrawHints(*D);
	if (bMap)
	{
		HandleMapClick(*D, *Vessel);
	}
}

void APlanetSimFlightHUD::DrawTopBar(AUniverseDirector& D)
{
	using namespace FlightHUDPrivate;
	const UUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (!Universe)
	{
		return;
	}
	const float Width = 420.0f * S;
	const FVector2D Position(Canvas->ClipX * 0.5f - Width * 0.5f, 8.0f * S);
	Panel(Position, FVector2D(Width, 66.0f * S));
	const FString WarpText = D.IsOnRails() ? FString::Printf(TEXT("Warp %gx (on rails)"), Universe->GetWarpRate())
							: Universe->GetWarpIndex() > 0 ? FString::Printf(TEXT("Warp %gx (physics)"), Universe->GetWarpRate())
														   : FString(TEXT("Warp 1x"));
	Label(Universe->GetDateTimeString() + TEXT(" UT"), Position + FVector2D(10.0f * S, 6.0f * S), TextColor, 1.0f);
	Label(WarpText, Position + FVector2D(Width - 10.0f * S, 6.0f * S), D.GetWarpIndex() > 0 ? Accent : DimText, 1.0f, 1.0f);

	// Warp level pips.
	const int32 Levels = UUniverseSubsystem::GetWarpRates().Num();
	for (int32 Index = 0; Index < Levels; ++Index)
	{
		const FVector2D Pip = Position + FVector2D(10.0f * S + Index * 13.0f * S, 28.0f * S);
		const bool bLit = Index <= D.GetWarpIndex();
		const FLinearColor Color = Index <= UUniverseSubsystem::MaxPhysicsWarpIndex ? FLinearColor(0.4f, 0.85f, 0.4f) : Accent;
		PlanetSimHud::FillRect(Canvas, Pip, FVector2D(10.0f * S, 6.0f * S), bLit ? Color : FLinearColor(0.2f, 0.2f, 0.22f, 0.8f));
	}
	const double Altitude = D.GetActiveVesselAltitude();
	const double Radar = D.GetActiveVesselSurfaceAltitude();
	const FString AltitudeText = Radar < 20000.0 ? FString::Printf(TEXT("Altitude  %s   Ground  %s"), *FormatAltitude(Altitude), *FormatAltitude(Radar))
												 : FString::Printf(TEXT("Altitude  %s"), *FormatAltitude(Altitude));
	Label(AltitudeText, Position + FVector2D(Width - 10.0f * S, 34.0f * S), FLinearColor::White, 1.6f, 1.0f);

	const FString& Status = D.GetStatusMessage();
	if (!Status.IsEmpty())
	{
		const FVector2D Size = PlanetSimHud::TextSize(Canvas, Status, 1.1f * S) + FVector2D(20.0f * S, 8.0f * S);
		const FVector2D At(Canvas->ClipX * 0.5f - Size.X * 0.5f, Position.Y + 72.0f * S);
		PlanetSimHud::FillRect(Canvas, At, Size, PanelColor);
		Label(Status, At + FVector2D(Size.X * 0.5f, 4.0f * S), Accent, 1.1f, 0.5f);
	}
}

float APlanetSimFlightHUD::DrawInfoPanel(AUniverseDirector& D, AVessel& Vessel, const FVector2D& Position)
{
	using namespace FlightHUDPrivate;
	const double Ut = D.GetUniversalTime();
	const astro::BodyId Body = D.GetReferenceBody();
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::Orbit Orbit = D.GetActiveVesselOrbit();

	TArray<TPair<FString, FLinearColor>> Lines;
	Lines.Add({Situation(D, Vessel), DimText});
	if (Orbit.IsElliptic())
	{
		const std::optional<double> ApTime = astro::NextApoapsisTime(Orbit, Ut);
		Lines.Add({FString::Printf(TEXT("Apoapsis   %s   in %s"), *FormatDistance(Orbit.ApoapsisRadius() - Info.meanRadius),
					   ApTime ? *FormatDuration(*ApTime - Ut) : TEXT("-")), TextColor});
	}
	else
	{
		Lines.Add({TEXT("Apoapsis   none (escape trajectory)"), TextColor});
	}
	const std::optional<double> PeTime = astro::NextPeriapsisTime(Orbit, Ut);
	Lines.Add({FString::Printf(TEXT("Periapsis  %s   in %s"), *FormatDistance(Orbit.PeriapsisRadius() - Info.meanRadius),
				   PeTime ? *FormatDuration(*PeTime - Ut) : TEXT("-")), Orbit.PeriapsisRadius() < Info.meanRadius ? ImpactColor : TextColor});
	const double Inclination = FMath::RadiansToDegrees(astro::AngleBetween(Orbit.Normal(), astro::BodySpinAxis(Body)));
	Lines.Add({FString::Printf(TEXT("Inclination %.2f deg   e %.4f   Period %s"), Inclination, Orbit.eccentricity,
				   Orbit.IsElliptic() ? *FormatDuration(Orbit.Period()) : TEXT("-")), TextColor});
	if (const TOptional<astro::Encounter> Encounter = D.GetActiveEncounter())
	{
		Lines.Add({FString::Printf(TEXT("%s encounter: Pe %s in %s"), *PlanetSim::BodyName(Encounter->body),
					   *FormatDistance(Encounter->periapsisAltitude), *FormatDuration(Encounter->periapsisTime - Ut)),
			Encounter->periapsisAltitude < 0.0 ? ImpactColor : OtherSoiColor});
	}
	// Atmospheric flight: Mach, dynamic pressure, g-force, heating, parachutes.
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	if (Conditions.DynamicPressure > 1.0 || Conditions.GForce > 0.05)
	{
		Lines.Add({FString::Printf(TEXT("Mach %.2f    q %.1f kPa (max %.1f)    %.1f g"), Conditions.Mach, Conditions.DynamicPressure / 1000.0,
					   Conditions.MaxDynamicPressure / 1000.0, Conditions.GForce), TextColor});
	}
	if (Conditions.HottestFraction > 0.35 && Vessel.GetModel().PartCount() > 0 && Conditions.HottestPart >= 0 &&
		Conditions.HottestPart < Vessel.GetModel().PartCount())
	{
		const vessel::CraftPart& Part = Vessel.GetModel().GetCraft().parts[Conditions.HottestPart];
		const FLinearColor HeatColor = Conditions.HottestFraction > 0.85 ? ImpactColor : Conditions.HottestFraction > 0.6 ? Accent : TextColor;
		Lines.Add({FString::Printf(TEXT("Hottest: %s, skin %.0f K (%.0f%% of its limit)"),
					   UTF8_TO_TCHAR(Vessel.GetModel().Definition(Conditions.HottestPart).name.c_str()), Part.skinTemperature,
					   Conditions.HottestFraction * 100.0), HeatColor});
	}
	for (int32 Index = 0; Index < Vessel.GetModel().PartCount(); ++Index)
	{
		const vessel::CraftPart& Part = Vessel.GetModel().GetCraft().parts[Index];
		if (!Vessel.GetModel().Definition(Index).parachute)
		{
			continue;
		}
		const FString ChuteState = Part.chuteCut ? FString(TEXT("torn off"))
								 : Part.chuteDeploy >= 1.0 ? FString(TEXT("open"))
								 : Part.chuteDeploy > 0.0 ? FString::Printf(TEXT("opening %.0f%%"), Part.chuteDeploy * 100.0)
								 : Part.activated ? FString(TEXT("armed: opens below 3 km and 300 m/s"))
												  : FString(TEXT("packed (stage it to arm)"));
		Lines.Add({FString::Printf(TEXT("Parachute: %s"), *ChuteState), Part.chuteCut ? ImpactColor : TextColor});
		break;
	}

	if (Vessel.HasLegs())
	{
		Lines.Add({FString::Printf(TEXT("Legs: %s (G)"), Vessel.AreLegsDown() ? TEXT("out") : TEXT("in")), TextColor});
	}

	astro::StateVector TargetState;
	if (D.GetTarget().bValid && D.GetTargetState(Body, TargetState))
	{
		const astro::StateVector State = D.GetActiveVesselState();
		Lines.Add({FString::Printf(TEXT("Target %s: %s away, %s relative"), *D.GetTargetName(),
					   *FormatDistance((TargetState.position - State.position).Length()),
					   *FormatSpeed((State.velocity - TargetState.velocity).Length())), FLinearColor(1.0f, 0.5f, 0.85f)});
	}
	if (const IVesselAutopilot* Autopilot = Vessel.GetAutopilot())
	{
		Lines.Add({FString::Printf(TEXT("Autopilot: %s"), *Autopilot->GetStatus()), Accent});
	}

	const float LineHeight = 17.0f * S;
	const float Width = 400.0f * S;
	const float Height = 30.0f * S + Lines.Num() * LineHeight;
	Panel(Position, FVector2D(Width, Height));
	Label(Vessel.GetVesselName(), Position + FVector2D(10.0f * S, 4.0f * S), FLinearColor::White, 1.4f);
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		Label(Lines[Index].Key, Position + FVector2D(10.0f * S, 28.0f * S + Index * LineHeight), Lines[Index].Value);
	}
	return Position.Y + Height;
}

void APlanetSimFlightHUD::DrawStaging(AVessel& Vessel, const FVector2D& Position)
{
	using namespace FlightHUDPrivate;
	const TArray<vessel::StageInfo>& Stages = Vessel.GetStageInfo();
	const vessel::VesselModel& Model = Vessel.GetModel();
	TArray<FString> Resources;
	for (int32 Index = 0; Index < vessel::kResourceCount; ++Index)
	{
		const vessel::Resource Resource = static_cast<vessel::Resource>(Index);
		const double Amount = Model.ResourceTotal(Resource);
		if (Amount > 0.0 && !vessel::GetResource(Resource).massless)
		{
			Resources.Add(FString::Printf(TEXT("%s %.1f t"), UTF8_TO_TCHAR(vessel::GetResource(Resource).id), Amount / 1000.0));
		}
	}
	const float LineHeight = 17.0f * S;
	const float Width = 400.0f * S;
	const float Height = 30.0f * S + (Stages.Num() + 1) * LineHeight + 8.0f * S;
	Panel(Position, FVector2D(Width, Height));
	Label(FString::Printf(TEXT("Stages   total %.0f m/s (vacuum)   mass %.1f t"), Vessel.GetTotalDeltaV(), Vessel.GetMassProperties().mass / 1000.0),
		Position + FVector2D(10.0f * S, 6.0f * S), FLinearColor::White);
	const double Gravity = 9.80665;
	for (int32 Index = 0; Index < Stages.Num(); ++Index)
	{
		const vessel::StageInfo& Stage = Stages[Index];
		const bool bCurrent = Index == 0 && !Vessel.AreEnginesStarved();
		const FVector2D Row = Position + FVector2D(10.0f * S, 28.0f * S + Index * LineHeight);
		if (bCurrent)
		{
			PlanetSimHud::FillRect(Canvas, Row - FVector2D(4.0f * S, 1.0f * S), FVector2D(Width - 12.0f * S, LineHeight), FLinearColor(0.1f, 0.35f, 0.7f, 0.5f));
		}
		Label(FString::Printf(TEXT("Stage %d   %5.0f m/s   burn %4.0f s   TWR %.2f"), Stage.stage, Stage.deltaV, Stage.burnTime,
				  Stage.startMass > 0.0 ? Stage.thrust / (Stage.startMass * Gravity) : 0.0),
			Row, bCurrent ? FLinearColor::White : TextColor);
	}
	Label(FString::Join(Resources, TEXT("   ")), Position + FVector2D(10.0f * S, 32.0f * S + Stages.Num() * LineHeight), DimText);
}

void APlanetSimFlightHUD::DrawTrackingPanel(AUniverseDirector& D, const FVector2D& Position)
{
	using namespace FlightHUDPrivate;
	const TArray<TObjectPtr<AVessel>>& Vessels = D.GetVessels();
	const float RowHeight = 24.0f * S;
	const float Width = 400.0f * S;
	const astro::BodyId Bodies[] = {astro::BodyId::Earth, astro::BodyId::Moon};
	const float Height = 34.0f * S + (UE_ARRAY_COUNT(Bodies) + Vessels.Num()) * RowHeight + 22.0f * S;
	Panel(Position, FVector2D(Width, Height));
	AMapView* Map = D.GetMapView();
	Label(FString::Printf(TEXT("Tracking   (map focus: %s, Tab to change)"), Map ? *Map->GetFocusName() : TEXT("-")),
		Position + FVector2D(10.0f * S, 6.0f * S), FLinearColor::White);
	float Y = Position.Y + 28.0f * S;
	const FVector2D Small(52.0f * S, 20.0f * S);
	for (const astro::BodyId Body : Bodies)
	{
		const bool bTargeted = D.GetTarget().bValid && D.GetTarget().bIsBody && D.GetTarget().Body == Body;
		Label(PlanetSim::BodyName(Body), FVector2D(Position.X + 10.0f * S, Y + 3.0f * S), TextColor);
		if (Button(FVector2D(Position.X + Width - 120.0f * S, Y), Small, TEXT("Focus"), Map && !Map->IsFocusOnVessel() && Map->GetFocusBody() == Body) && Map)
		{
			Map->FocusBody(Body);
		}
		if (Body != D.GetReferenceBody() || bTargeted)
		{
			if (Button(FVector2D(Position.X + Width - 62.0f * S, Y), Small, TEXT("Target"), bTargeted))
			{
				bTargeted ? D.ClearTarget() : D.SetTargetBody(Body);
			}
		}
		Y += RowHeight;
	}
	Label(TEXT("Vessels"), FVector2D(Position.X + 10.0f * S, Y + 2.0f * S), DimText);
	Y += 20.0f * S;
	for (AVessel* Other : Vessels)
	{
		if (!Other)
		{
			continue;
		}
		const bool bActive = Other == D.GetActiveVesselActor();
		const bool bTargeted = D.GetTarget().bValid && !D.GetTarget().bIsBody && D.GetTarget().Vessel.Get() == Other;
		Label(FString::Printf(TEXT("%s%s - %s"), bActive ? TEXT("> ") : TEXT(""), *Other->GetVesselName(), *Situation(D, *Other)),
			FVector2D(Position.X + 10.0f * S, Y + 3.0f * S), bActive ? FLinearColor::White : TextColor, 0.95f);
		if (!bActive)
		{
			if (Button(FVector2D(Position.X + Width - 120.0f * S, Y), Small, TEXT("Fly")))
			{
				D.SwitchToVessel(Other);
				return;
			}
			if (Button(FVector2D(Position.X + Width - 62.0f * S, Y), Small, TEXT("Target"), bTargeted))
			{
				bTargeted ? D.ClearTarget() : D.SetTargetVessel(Other);
			}
		}
		Y += RowHeight;
	}
}

void APlanetSimFlightHUD::DrawNavballCluster(AUniverseDirector& D, AVessel& Vessel)
{
	using namespace FlightHUDPrivate;
	const float Radius = 110.0f * S;
	const FVector2D Centre(Canvas->ClipX * 0.5f, Canvas->ClipY - Radius - 30.0f * S);
	const FNavVectors Nav = D.GetNavVectors(&Vessel);

	// Backing panel for the whole cluster.
	const FVector2D ClusterPosition(Centre.X - Radius - 90.0f * S, Centre.Y - Radius - 58.0f * S);
	Panel(ClusterPosition, FVector2D(2.0f * Radius + 90.0f * S + 200.0f * S, 2.0f * Radius + 84.0f * S));

	PlanetSimNavball::FInput Input;
	Input.Centre = Centre;
	Input.Radius = Radius;
	Input.Scale = S;
	Input.Attitude = Vessel.GetHull()->GetComponentQuat();
	Input.Nav = Nav;
	PlanetSimNavball::Draw(Canvas, Input);

	// Speed mode (click to change).
	const TCHAR* ModeName = Nav.Mode == ENavSpeedMode::Surface ? TEXT("Surface") : Nav.Mode == ENavSpeedMode::Target ? TEXT("Target") : TEXT("Orbit");
	const FVector2D SpeedSize(2.0f * Radius, 26.0f * S);
	const FVector2D SpeedPosition(Centre.X - Radius, Centre.Y - Radius - 50.0f * S);
	if (Button(SpeedPosition, SpeedSize, FString::Printf(TEXT("%s  %s"), ModeName, *FormatSpeed(Nav.Speed)),
			D.GetNavSpeedModeSetting() != ENavSpeedMode::Auto))
	{
		D.CycleNavSpeedMode();
	}
	double Heading = 0.0, Pitch = 0.0;
	PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
	Label(FString::Printf(TEXT("HDG %03.0f  PIT %+.0f"), Heading, Pitch), FVector2D(Centre.X, Centre.Y - Radius - 20.0f * S), DimText, 0.95f, 0.5f);

	// Throttle gauge.
	const FVector2D GaugePosition(Centre.X - Radius - 70.0f * S, Centre.Y - Radius + 10.0f * S);
	const FVector2D GaugeSize(22.0f * S, 2.0f * Radius - 30.0f * S);
	PlanetSimHud::FillRect(Canvas, GaugePosition, GaugeSize, FLinearColor(0.08f, 0.08f, 0.1f, 0.9f));
	const float Fill = GaugeSize.Y * Vessel.GetThrottle();
	PlanetSimHud::FillRect(Canvas, FVector2D(GaugePosition.X, GaugePosition.Y + GaugeSize.Y - Fill), FVector2D(GaugeSize.X, Fill), Accent);
	PlanetSimHud::OutlineRect(Canvas, GaugePosition, GaugeSize, FLinearColor(0.5f, 0.5f, 0.55f), 1.0f);
	Label(FString::Printf(TEXT("%.0f%%"), Vessel.GetThrottle() * 100.0f), FVector2D(GaugePosition.X + GaugeSize.X * 0.5f, GaugePosition.Y + GaugeSize.Y + 4.0f * S),
		TextColor, 0.9f, 0.5f);
	Label(TEXT("THR"), FVector2D(GaugePosition.X + GaugeSize.X * 0.5f, GaugePosition.Y - 18.0f * S), DimText, 0.9f, 0.5f);

	// SAS modes.
	const FVector2D ButtonSize(88.0f * S, 22.0f * S);
	const float Gap = 4.0f * S;
	const FVector2D GridPosition(Centre.X + Radius + 14.0f * S, Centre.Y - Radius - 6.0f * S);
	if (Button(GridPosition, ButtonSize, Vessel.IsSasEnabled() ? TEXT("SAS on (T)") : TEXT("SAS off (T)"), Vessel.IsSasEnabled()))
	{
		Vessel.SetSasEnabled(!Vessel.IsSasEnabled());
	}
	struct FModeButton
	{
		ESasMode Mode;
		bool bAvailable;
	};
	const FModeButton Modes[] = {
		{ESasMode::Stability, true},  {ESasMode::Prograde, true},          {ESasMode::Retrograde, true},
		{ESasMode::Normal, true},     {ESasMode::AntiNormal, true},        {ESasMode::RadialOut, true},
		{ESasMode::RadialIn, true},   {ESasMode::Maneuver, Nav.bHasManeuver}, {ESasMode::Target, Nav.bHasTarget},
		{ESasMode::AntiTarget, Nav.bHasTarget},
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Modes); ++Index)
	{
		const int32 Cell = Index + 1;  // the SAS toggle takes the first cell
		const FVector2D At = GridPosition + FVector2D((Cell % 2) * (ButtonSize.X + Gap), (Cell / 2) * (ButtonSize.Y + Gap));
		const bool bOn = Vessel.IsSasEnabled() && Vessel.GetSasMode() == Modes[Index].Mode;
		if (Button(At, ButtonSize, SasModeName(Modes[Index].Mode), bOn, Modes[Index].bAvailable))
		{
			Vessel.StopAutopilot();
			Vessel.SetSasMode(Modes[Index].Mode);
		}
	}
}

void APlanetSimFlightHUD::DrawNodePanel(AUniverseDirector& D, AVessel& Vessel)
{
	using namespace FlightHUDPrivate;
	const double Ut = D.GetUniversalTime();
	const float Width = 360.0f * S;
	const FVector2D Position(Canvas->ClipX - Width - 12.0f * S, 12.0f * S);
	const float LineHeight = 18.0f * S;
	const FVector2D Small(38.0f * S, 20.0f * S);
	const TArray<astro::ManeuverNode>& Nodes = Vessel.GetManeuverNodes();
	const bool bHasNode = Nodes.Num() > 0;
	const float Height = bHasNode ? 330.0f * S : 104.0f * S;
	Panel(Position, FVector2D(Width, Height));
	float Y = Position.Y + 6.0f * S;
	const float X = Position.X + 10.0f * S;

	if (bHasNode)
	{
		const int32 Index = SelectedNode;
		astro::ManeuverNode Node = Nodes[Index];
		Label(FString::Printf(TEXT("Maneuver node %d of %d"), Index + 1, Nodes.Num()), FVector2D(X, Y), FLinearColor::White);
		if (Button(FVector2D(Position.X + Width - 2.0f * Small.X - 16.0f * S, Y - 2.0f * S), Small, TEXT("<"), false, Index > 0))
		{
			--SelectedNode;
		}
		if (Button(FVector2D(Position.X + Width - Small.X - 10.0f * S, Y - 2.0f * S), Small, TEXT(">"), false, Index + 1 < Nodes.Num()))
		{
			++SelectedNode;
		}
		Y += LineHeight + 4.0f * S;

		astro::Vec3d Burn;
		const bool bBurn = D.GetNodeBurnVector(&Vessel, Index, Burn);
		const double DeltaV = bBurn ? Burn.Length() : Node.deltaV.Length();
		const double BurnTime = Vessel.EstimateBurnTime(DeltaV);
		Label(FString::Printf(TEXT("In %s    dv %.1f m/s    burn %s"), *FormatDuration(Node.ut - Ut), DeltaV,
				  FMath::IsFinite(BurnTime) ? *FString::Printf(TEXT("%.0f s"), BurnTime) : TEXT("not enough dv")),
			FVector2D(X, Y), FMath::IsFinite(BurnTime) ? TextColor : ImpactColor);
		Y += LineHeight + 4.0f * S;

		// Component editors.
		bool bChanged = false;
		const TCHAR* Names[] = {TEXT("Prograde"), TEXT("Normal"), TEXT("Radial"), TEXT("Time")};
		const double Steps[] = {-10.0, -1.0, -0.1, 0.1, 1.0, 10.0};
		const TCHAR* StepLabels[] = {TEXT("-10"), TEXT("-1"), TEXT("-.1"), TEXT("+.1"), TEXT("+1"), TEXT("+10")};
		const double Period = Vessel.GetManeuverNodes().Num() > 0 ? D.GetActiveVesselOrbit().Period() : 0.0;
		const double TimeSteps[] = {FMath::IsFinite(Period) ? -Period : -3600.0, -600.0, -60.0, 60.0, 600.0, FMath::IsFinite(Period) ? Period : 3600.0};
		const TCHAR* TimeLabels[] = {FMath::IsFinite(Period) ? TEXT("-orb") : TEXT("-1h"), TEXT("-10m"), TEXT("-1m"), TEXT("+1m"), TEXT("+10m"),
			FMath::IsFinite(Period) ? TEXT("+orb") : TEXT("+1h")};
		for (int32 Axis = 0; Axis < 4; ++Axis)
		{
			const double Value = Axis == 0 ? Node.deltaV.x : Axis == 1 ? Node.deltaV.y : Axis == 2 ? Node.deltaV.z : 0.0;
			Label(Names[Axis], FVector2D(X, Y + 2.0f * S), DimText);
			if (Axis < 3)
			{
				Label(FString::Printf(TEXT("%.1f"), Value), FVector2D(X + 112.0f * S, Y + 2.0f * S), TextColor, 1.0f, 1.0f);
			}
			for (int32 Step = 0; Step < 6; ++Step)
			{
				const FVector2D At(X + 118.0f * S + Step * (Small.X + 2.0f * S), Y);
				if (Button(At, Small, Axis < 3 ? StepLabels[Step] : TimeLabels[Step]))
				{
					if (Axis == 0) Node.deltaV.x += Steps[Step];
					else if (Axis == 1) Node.deltaV.y += Steps[Step];
					else if (Axis == 2) Node.deltaV.z += Steps[Step];
					else Node.ut = FMath::Max(Ut + 5.0, Node.ut + TimeSteps[Step]);
					bChanged = true;
				}
			}
			Y += Small.Y + 4.0f * S;
		}
		if (bChanged)
		{
			SelectedNode = Vessel.SetManeuverNode(Index, Node);
		}

		// Result of the node.
		const std::vector<astro::TrajectoryPatch>& Patches = D.GetActiveTrajectory();
		for (const astro::TrajectoryPatch& Patch : Patches)
		{
			if (Patch.startTime >= Node.ut && Patch.startTime <= Node.ut + 1e-3)
			{
				Label(FString::Printf(TEXT("After: %s (%s)"), *OrbitSummary(Patch.orbit, Patch.body), *PlanetSim::BodyName(Patch.body)), FVector2D(X, Y),
					PlannedColor);
				break;
			}
		}
		Y += LineHeight;
		if (const TOptional<astro::Encounter> Encounter = D.GetActiveEncounter())
		{
			Label(FString::Printf(TEXT("%s encounter: Pe %s"), *PlanetSim::BodyName(Encounter->body), *FormatDistance(Encounter->periapsisAltitude)),
				FVector2D(X, Y), Encounter->periapsisAltitude < 0.0 ? ImpactColor : OtherSoiColor);
		}
		Y += LineHeight + 4.0f * S;

		const FVector2D Wide(108.0f * S, 24.0f * S);
		const FManeuverAutopilot* Flying = Vessel.GetManeuverAutopilot();
		const bool bFlying = Flying && !Flying->IsComplete();
		if (Button(FVector2D(X, Y), Wide, bFlying ? TEXT("Abort burn") : TEXT("Execute"), bFlying))
		{
			bFlying ? Vessel.StopAutopilot() : (void)D.ExecuteNextNode();
		}
		if (Button(FVector2D(X + Wide.X + 6.0f * S, Y), Wide, TEXT("Warp to node"), D.GetWarpTarget() > 0.0))
		{
			D.WarpToNextNode();
		}
		if (Button(FVector2D(X + 2.0f * (Wide.X + 6.0f * S), Y), Wide, TEXT("Delete")))
		{
			if (bFlying && Index == 0)
			{
				Vessel.StopAutopilot();
			}
			Vessel.RemoveManeuverNode(Index);
			SelectedNode = FMath::Max(0, Index - 1);
		}
		Y += Wide.Y + 10.0f * S;
	}

	// Planners.
	Label(FString::Printf(TEXT("Plan a maneuver   (target periapsis %.0f km)"), PlanPeriapsisKm), FVector2D(X, Y), DimText);
	if (Button(FVector2D(Position.X + Width - 2.0f * Small.X - 16.0f * S, Y - 2.0f * S), Small, TEXT("-")))
	{
		PlanPeriapsisKm = FMath::Max(10.0, PlanPeriapsisKm - (PlanPeriapsisKm > 200.0 ? 50.0 : 10.0));
	}
	if (Button(FVector2D(Position.X + Width - Small.X - 10.0f * S, Y - 2.0f * S), Small, TEXT("+")))
	{
		PlanPeriapsisKm = FMath::Min(20000.0, PlanPeriapsisKm + (PlanPeriapsisKm >= 200.0 ? 50.0 : 10.0));
	}
	Y += LineHeight + 6.0f * S;
	const FVector2D PlanSize(56.0f * S, 24.0f * S);
	struct FPlan
	{
		const TCHAR* Label;
		int32 Kind;
	};
	const FPlan Plans[] = {{TEXT("Circ Ap"), 0}, {TEXT("Circ Pe"), 1}, {TEXT("Moon"), 2}, {TEXT("Mars"), 5}, {TEXT("Correct"), 3}, {TEXT("Capture"), 4}};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Plans); ++Index)
	{
		if (Button(FVector2D(X + Index * (PlanSize.X + 2.0f * S), Y), PlanSize, Plans[Index].Label))
		{
			const int32 Before = Vessel.GetManeuverNodes().Num();
			switch (Plans[Index].Kind)
			{
			case 0: D.PlanCircularizeAtApsis(true); break;
			case 1: D.PlanCircularizeAtApsis(false); break;
			case 2: D.PlanTransferToBody(astro::BodyId::Moon, PlanPeriapsisKm * 1000.0); break;
			case 3: D.PlanCourseCorrection(PlanPeriapsisKm * 1000.0); break;
			case 5: D.PlanTransferToBody(astro::BodyId::Mars, PlanPeriapsisKm * 1000.0); break;
			default: D.PlanCapture(); break;
			}
			if (Vessel.GetManeuverNodes().Num() > Before)
			{
				SelectedNode = Vessel.GetManeuverNodes().Num() - 1;
			}
		}
	}
}

void APlanetSimFlightHUD::DrawDebugText(AUniverseDirector& D, AVessel& Vessel)
{
	using namespace FlightHUDPrivate;
	const astro::FrameState Local = D.GetActiveVesselFrameState();
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("Frame: %s, %s    SOI changes %d"), *PlanetSim::BodyName(D.GetReferenceBody()),
		D.GetFrame().Mode() == astro::FrameMode::Rotating ? TEXT("rotating") : TEXT("free-fall"), D.GetSoiTransitionCount()));
	Lines.Add(FString::Printf(TEXT("Vessel offset from frame origin %.0f m, %.2f m/s"), Local.position.Length(), Local.velocity.Length()));
	Lines.Add(FString::Printf(TEXT("Vessels %d (%d on rails)    surface speed %.1f m/s"), D.GetVessels().Num(), D.GetPackedVesselCount(),
		D.GetActiveVesselSurfaceSpeed()));
	Lines.Add(FString::Printf(TEXT("Thrust %.0f kN    mass %.1f t    trajectory patches %d"), Vessel.GetCurrentThrust() / 1000.0,
		Vessel.GetMassProperties().mass / 1000.0, static_cast<int32>(D.GetActiveTrajectory().size())));
	const FVector2D Position(12.0f * S, Canvas->ClipY * 0.55f);
	Panel(Position, FVector2D(460.0f * S, (Lines.Num() * 17.0f + 10.0f) * S));
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		Label(Lines[Index], Position + FVector2D(10.0f * S, (5.0f + Index * 17.0f) * S), DimText);
	}
}

void APlanetSimFlightHUD::DrawHints(AUniverseDirector& D)
{
	using namespace FlightHUDPrivate;
	const FString Hints = D.IsMapActive()
		? TEXT("MAP  right-drag rotate | wheel zoom | Tab focus | click an orbit to add a node | drag node handles | Del delete node | M back to flight")
		: TEXT("M map | WASD QE rotate | Shift/Ctrl throttle, Z full, X cut | Space stage | T SAS | , . / warp | [ ] vessel | F5 save F9 load | F8 ascent | F6 orbit F7 Moon | H hangar | F1 UI | F3 debug");
	Label(Hints, FVector2D(12.0f * S, Canvas->ClipY - 20.0f * S), DimText, 0.9f);
}

// --- Map overlay ---------------------------------------------------------------------

bool APlanetSimFlightHUD::UpdateProjection()
{
	bProjectionValid = false;
	ULocalPlayer* LocalPlayer = PlayerOwner ? PlayerOwner->GetLocalPlayer() : nullptr;
	if (!LocalPlayer || !LocalPlayer->ViewportClient || !LocalPlayer->ViewportClient->Viewport)
	{
		return false;
	}
	FSceneViewProjectionData Data;
	if (!LocalPlayer->GetProjectionData(LocalPlayer->ViewportClient->Viewport, Data))
	{
		return false;
	}
	ViewProjection = Data.ComputeViewProjectionMatrix();
	ViewRect = Data.GetConstrainedViewRect();
	CameraLocation = Data.ViewOrigin;
	CameraRight = PlayerOwner->PlayerCameraManager ? PlayerOwner->PlayerCameraManager->GetCameraRotation().Quaternion().GetRightVector()
												   : FVector::RightVector;
	bProjectionValid = true;
	return true;
}

bool APlanetSimFlightHUD::Project(const FVector& World, FVector2D& OutScreen) const
{
	return bProjectionValid && FSceneView::ProjectWorldToScreen(World, ViewRect, ViewProjection, OutScreen);
}

bool APlanetSimFlightHUD::IsOccluded(const FVector& World) const
{
	const FVector Ray = World - CameraLocation;
	const double A = Ray.SizeSquared();
	for (const FOccluder& Occluder : Occluders)
	{
		const FVector F = CameraLocation - Occluder.Centre;
		const double C = F.SizeSquared() - Occluder.Radius * Occluder.Radius;
		if (C <= 0.0)
		{
			continue;  // camera inside the sphere
		}
		const double B = 2.0 * FVector::DotProduct(F, Ray);
		const double Discriminant = B * B - 4.0 * A * C;
		if (Discriminant <= 0.0)
		{
			continue;
		}
		const double T = (-B - FMath::Sqrt(Discriminant)) / (2.0 * A);
		if (T > 0.0 && T < 0.999)
		{
			return true;
		}
	}
	return false;
}

FVector APlanetSimFlightHUD::PatchPointToWorld(AUniverseDirector& D, astro::BodyId Body, const astro::Vec3d& Position, double ReferenceTime) const
{
	const astro::BodyId FrameBody = D.GetReferenceBody();
	const astro::Vec3d Offset = Body == FrameBody ? astro::Vec3d() : astro::BodyStateRelativeTo(Body, FrameBody, ReferenceTime).position;
	return D.BciToWorld(Position + Offset);
}

void APlanetSimFlightHUD::DrawConic(AUniverseDirector& D, const astro::Orbit& Orbit, astro::BodyId Body, double Start, double End,
	double ReferenceTime, const FLinearColor& Color, float Thickness, bool bCollectSamples)
{
	double Nu0 = Orbit.TrueAnomalyAt(Start);
	double Span = 0.0;
	if (Orbit.IsElliptic())
	{
		if (End - Start >= Orbit.Period() * 0.999)
		{
			Span = 2.0 * UE_DOUBLE_PI;
		}
		else
		{
			Span = astro::WrapAngle2Pi(Orbit.TrueAnomalyAt(End) - Nu0);
		}
	}
	else
	{
		const double Limit = 0.999 * Orbit.MaxTrueAnomaly();
		Nu0 = FMath::Clamp(Nu0, -Limit, Limit);
		Span = FMath::Clamp(Orbit.TrueAnomalyAt(FMath::Min(End, Start + 1.0e8)), -Limit, Limit) - Nu0;
	}
	if (Span <= 0.0)
	{
		return;
	}
	const int32 Segments = FMath::Clamp(FMath::CeilToInt32(240.0 * Span / (2.0 * UE_DOUBLE_PI)), 12, 240);
	FVector2D Previous;
	bool bPrevious = false;
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		const double Nu = Nu0 + Span * Index / Segments;
		const FVector World = PatchPointToWorld(D, Body, Orbit.StateAtTrueAnomaly(Nu).position, ReferenceTime);
		FVector2D Screen;
		const bool bVisible = Project(World, Screen) && !IsOccluded(World);
		if (bVisible && bPrevious)
		{
			PlanetSimHud::Line(Canvas, Previous, Screen, Color, Thickness);
		}
		if (bVisible && bCollectSamples)
		{
			const std::optional<double> Time = Orbit.NextTimeAtTrueAnomaly(Nu, Start);
			if (Time && *Time <= End)
			{
				OrbitSamples.Add({Screen, *Time});
			}
		}
		Previous = Screen;
		bPrevious = bVisible;
	}
}

void APlanetSimFlightHUD::DrawMapOverlay(AUniverseDirector& D, AVessel& Vessel)
{
	using namespace FlightHUDPrivate;
	OrbitSamples.Reset();
	NodeScreens.Reset();
	Handles.Reset();
	if (!UpdateProjection())
	{
		return;
	}
	const double Ut = D.GetUniversalTime();
	const astro::BodyId FrameBody = D.GetReferenceBody();
	const astro::BodyId MapBodies[] = {astro::BodyId::Earth, astro::BodyId::Moon};

	Occluders.Reset();
	for (const astro::BodyId Body : MapBodies)
	{
		const FVector Centre = D.BciToWorld(astro::BodyStateRelativeTo(Body, FrameBody, Ut).position);
		Occluders.Add({Centre, astro::GetBody(Body).meanRadius * PlanetSim::UnrealUnitsPerMeter});
		FVector2D Screen;
		if (Project(Centre, Screen))
		{
			Label(PlanetSim::BodyName(Body), Screen + FVector2D(0.0, -8.0 * S), FLinearColor(0.9f, 0.9f, 0.9f, 0.85f), 1.1f, 0.5f);
		}
	}
	// The Moon's orbit, faint.
	if (FrameBody == astro::BodyId::Earth)
	{
		const astro::Orbit MoonOrbit = astro::BodyOrbit(astro::BodyId::Moon, Ut);
		DrawConic(D, MoonOrbit, astro::BodyId::Earth, Ut, Ut + MoonOrbit.Period(), Ut, FLinearColor(0.6f, 0.6f, 0.6f, 0.35f), 1.0f, false);
	}

	// Other vessels.
	for (AVessel* Other : D.GetVessels())
	{
		if (!Other || Other == &Vessel)
		{
			continue;
		}
		const astro::BodyId Body = D.GetVesselBody(Other);
		const astro::StateVector State = D.GetVesselState(Other);
		const astro::Orbit Orbit = astro::Orbit::FromStateVector(State, astro::GetBody(Body).mu, Ut);
		const double Span = Orbit.IsElliptic() ? Orbit.Period() : 86400.0;
		DrawConic(D, Orbit, Body, Ut, Ut + Span, Ut, FLinearColor(0.7f, 0.7f, 0.7f, 0.4f), 1.0f, false);
		FVector2D Screen;
		const FVector World = PatchPointToWorld(D, Body, State.position, Ut);
		if (Project(World, Screen) && !IsOccluded(World))
		{
			PlanetSimHud::Circle(Canvas, Screen, 4.0f * S, FLinearColor(0.8f, 0.8f, 0.8f), 1.5f * S, 8);
			Label(Other->GetVesselName(), Screen + FVector2D(7.0 * S, -7.0 * S), FLinearColor(0.8f, 0.8f, 0.8f, 0.8f), 0.85f);
		}
	}

	// The active vessel's trajectory.
	const std::vector<astro::TrajectoryPatch>& Patches = D.GetActiveTrajectory();
	bool bAfterNode = false;
	for (int32 Index = 0; Index < static_cast<int32>(Patches.size()); ++Index)
	{
		const astro::TrajectoryPatch& Patch = Patches[Index];
		const double Reference = Patch.body == FrameBody ? Ut : FMath::Max(Patch.startTime, Ut);
		const FLinearColor Color = bAfterNode ? PlannedColor : Patch.body != FrameBody ? OtherSoiColor : OrbitColor;
		DrawConic(D, Patch.orbit, Patch.body, Patch.startTime, Patch.endTime, Reference, Color, 2.0f * S, true);
		const double Radius = astro::GetBody(Patch.body).meanRadius;

		auto Marker = [&](double Time, const FString& Text, const FLinearColor& MarkerColor) {
			const FVector World = PatchPointToWorld(D, Patch.body, Patch.orbit.PositionAt(Time), Reference);
			FVector2D Screen;
			if (Project(World, Screen) && !IsOccluded(World))
			{
				PlanetSimHud::FillRect(Canvas, Screen - FVector2D(3.0 * S, 3.0 * S), FVector2D(6.0 * S, 6.0 * S), MarkerColor);
				Label(Text, Screen + FVector2D(6.0 * S, -16.0 * S), MarkerColor, 0.9f);
			}
		};
		const double SpanEnd = Patch.end == astro::PatchEnd::Horizon && Patch.orbit.IsElliptic() ? Patch.startTime + Patch.orbit.Period() : Patch.endTime;
		if (const std::optional<double> Ap = astro::NextApoapsisTime(Patch.orbit, Patch.startTime); Ap && *Ap <= SpanEnd)
		{
			Marker(*Ap, FString::Printf(TEXT("Ap %s"), *FormatDistance(Patch.orbit.ApoapsisRadius() - Radius)), Color);
		}
		if (const std::optional<double> Pe = astro::NextPeriapsisTime(Patch.orbit, Patch.startTime); Pe && *Pe <= SpanEnd)
		{
			Marker(*Pe, FString::Printf(TEXT("Pe %s"), *FormatDistance(Patch.orbit.PeriapsisRadius() - Radius)),
				Patch.orbit.PeriapsisRadius() < Radius ? ImpactColor : Color);
		}
		switch (Patch.end)
		{
		case astro::PatchEnd::SoiEntry:
			Marker(Patch.endTime, FString::Printf(TEXT("%s encounter"), *PlanetSim::BodyName(Patch.nextBody)), OtherSoiColor);
			break;
		case astro::PatchEnd::SoiExit:
			Marker(Patch.endTime, FString::Printf(TEXT("Leaves %s"), *PlanetSim::BodyName(Patch.body)), OtherSoiColor);
			break;
		case astro::PatchEnd::Impact:
			Marker(Patch.endTime, TEXT("Impact"), ImpactColor);
			break;
		default:
			break;
		}
		// The body where it will be at the encounter.
		if (Patch.body != FrameBody && Patch.startTime > Ut)
		{
			const FVector Centre = PatchPointToWorld(D, Patch.body, astro::Vec3d(), Reference);
			FVector2D Screen, Edge;
			if (Project(Centre, Screen) && Project(Centre + CameraRight * Radius * PlanetSim::UnrealUnitsPerMeter, Edge))
			{
				PlanetSimHud::Circle(Canvas, Screen, FMath::Max(3.0f, static_cast<float>((Edge - Screen).Size())), OtherSoiColor * FLinearColor(1, 1, 1, 0.6f),
					1.0f, 32);
				Label(FString::Printf(TEXT("%s at encounter"), *PlanetSim::BodyName(Patch.body)), Screen + FVector2D(0.0, 6.0 * S),
					OtherSoiColor * FLinearColor(1, 1, 1, 0.8f), 0.85f, 0.5f);
			}
		}
		bAfterNode |= Patch.end == astro::PatchEnd::Maneuver;
	}

	// Maneuver nodes and the selected node's handles.
	const TArray<astro::ManeuverNode>& Nodes = Vessel.GetManeuverNodes();
	for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
	{
		NodeScreens.Add(FVector2D(-1.0e6, -1.0e6));
		for (const astro::TrajectoryPatch& Patch : Patches)
		{
			if (Patch.end != astro::PatchEnd::Maneuver || Patch.maneuverIndex != NodeIndex)
			{
				continue;
			}
			const astro::StateVector State = Patch.orbit.StateAt(Patch.endTime);
			const double Reference = Patch.body == FrameBody ? Ut : FMath::Max(Patch.startTime, Ut);
			const FVector World = PatchPointToWorld(D, Patch.body, State.position, Reference);
			FVector2D Screen;
			if (!Project(World, Screen))
			{
				break;
			}
			NodeScreens[NodeIndex] = Screen;
			const bool bSelected = NodeIndex == SelectedNode;
			const float R = (bSelected ? 9.0f : 7.0f) * S;
			const FLinearColor Blue(0.3f, 0.6f, 1.0f);
			PlanetSimHud::Line(Canvas, Screen + FVector2D(0, -R), Screen + FVector2D(R, 0), Blue, 2.0f * S);
			PlanetSimHud::Line(Canvas, Screen + FVector2D(R, 0), Screen + FVector2D(0, R), Blue, 2.0f * S);
			PlanetSimHud::Line(Canvas, Screen + FVector2D(0, R), Screen + FVector2D(-R, 0), Blue, 2.0f * S);
			PlanetSimHud::Line(Canvas, Screen + FVector2D(-R, 0), Screen + FVector2D(0, -R), Blue, 2.0f * S);
			Label(FString::Printf(TEXT("Node %d  %.1f m/s"), NodeIndex + 1, Nodes[NodeIndex].deltaV.Length()), Screen + FVector2D(12.0 * S, 4.0 * S), Blue, 0.9f);
			if (!bSelected)
			{
				break;
			}
			const astro::ManeuverAxes Axes = astro::ManeuverFrame(State);
			const astro::Vec3d Directions[3] = {Axes.prograde, Axes.normal, Axes.radial};
			const FLinearColor Colors[3] = {FLinearColor(1.0f, 0.85f, 0.15f), FLinearColor(0.85f, 0.35f, 1.0f), FLinearColor(0.3f, 0.9f, 1.0f)};
			const double Length = FVector::Dist(CameraLocation, World) * 0.05;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const FVector Direction = D.BciDirectionToWorld(Directions[Axis]);
				FVector2D Tip;
				FVector2D ScreenDirection = Project(World + Direction * Length, Tip) ? (Tip - Screen) : FVector2D::ZeroVector;
				if (ScreenDirection.Size() < 2.0)
				{
					const double Angle = UE_DOUBLE_PI * (0.25 + 0.6 * Axis);
					ScreenDirection = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
				}
				ScreenDirection.Normalize();
				for (const double Sign : {1.0, -1.0})
				{
					const FVector2D HandleScreen = Screen + ScreenDirection * Sign * 46.0 * S;
					const bool bDragging = DragHandle == Handles.Num();
					PlanetSimHud::Line(Canvas, Screen + ScreenDirection * Sign * 12.0 * S, HandleScreen, Colors[Axis] * FLinearColor(1, 1, 1, 0.5f), 1.0f * S);
					PlanetSimHud::Circle(Canvas, HandleScreen, (bDragging ? 8.0f : 6.0f) * S, Colors[Axis], (Sign > 0.0 ? 2.5f : 1.2f) * S, 12);
					Handles.Add({HandleScreen, ScreenDirection * Sign, Axis, Sign});
				}
			}
			break;
		}
	}

	// Handle dragging: the farther the mouse is pulled out, the faster the delta-v changes.
	if (DragHandle != INDEX_NONE && (!bMouseDown || !Nodes.IsValidIndex(SelectedNode) || !Handles.IsValidIndex(DragHandle)))
	{
		DragHandle = INDEX_NONE;
	}
	if (bClick && !bClickUsed && Nodes.IsValidIndex(SelectedNode))
	{
		for (int32 Index = 0; Index < Handles.Num(); ++Index)
		{
			if (FVector2D::Distance(Mouse, Handles[Index].Screen) < 10.0f * S)
			{
				DragHandle = Index;
				DragOrigin = Handles[Index].Screen;
				bClickUsed = true;
				break;
			}
		}
	}
	if (DragHandle != INDEX_NONE)
	{
		const FHandle& Handle = Handles[DragHandle];
		const double Pull = FVector2D::DotProduct(Mouse - DragOrigin, Handle.Direction) / (30.0 * S);
		const double Rate = FMath::Sign(Pull) * Pull * Pull * 4.0;  // m/s per second
		astro::ManeuverNode Node = Nodes[SelectedNode];
		const double Change = Handle.Sign * Rate * RealDelta;
		if (Handle.Axis == 0) Node.deltaV.x += Change;
		else if (Handle.Axis == 1) Node.deltaV.y += Change;
		else Node.deltaV.z += Change;
		SelectedNode = Vessel.SetManeuverNode(SelectedNode, Node);
		bMouseOverUi = true;
	}

	// The vessel itself.
	const FVector VesselWorld = D.BciToWorld(D.GetActiveVesselState().position);
	FVector2D VesselScreen;
	if (Project(VesselWorld, VesselScreen))
	{
		const float R = 7.0f * S;
		const FLinearColor Green(0.4f, 1.0f, 0.45f);
		PlanetSimHud::Line(Canvas, VesselScreen + FVector2D(0, -R), VesselScreen + FVector2D(R, R * 0.7f), Green, 2.0f * S);
		PlanetSimHud::Line(Canvas, VesselScreen + FVector2D(R, R * 0.7f), VesselScreen + FVector2D(-R, R * 0.7f), Green, 2.0f * S);
		PlanetSimHud::Line(Canvas, VesselScreen + FVector2D(-R, R * 0.7f), VesselScreen + FVector2D(0, -R), Green, 2.0f * S);
	}
	if (PlayerOwner->WasInputKeyJustPressed(EKeys::Delete) && Nodes.IsValidIndex(SelectedNode))
	{
		Vessel.RemoveManeuverNode(SelectedNode);
		SelectedNode = FMath::Max(0, SelectedNode - 1);
	}
}

void APlanetSimFlightHUD::HandleMapClick(AUniverseDirector& D, AVessel& Vessel)
{
	if (!bClick || bClickUsed || bMouseOverUi)
	{
		return;
	}
	// Select a node.
	for (int32 Index = 0; Index < NodeScreens.Num(); ++Index)
	{
		if (FVector2D::Distance(Mouse, NodeScreens[Index]) < 12.0f * S)
		{
			SelectedNode = Index;
			bClickUsed = true;
			return;
		}
	}
	// Add a node at the nearest point of the orbit.
	const double Ut = D.GetUniversalTime();
	const FOrbitSample* Best = nullptr;
	double BestDistance = 14.0 * S;
	for (const FOrbitSample& Sample : OrbitSamples)
	{
		const double Distance = FVector2D::Distance(Mouse, Sample.Screen);
		if (Sample.Time > Ut + 10.0 && Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = &Sample;
		}
	}
	if (Best)
	{
		const int32 Index = D.AddNodeAt(Best->Time);
		if (Index != INDEX_NONE)
		{
			SelectedNode = Index;
		}
		bClickUsed = true;
	}
}
