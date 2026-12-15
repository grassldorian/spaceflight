#include "UI/FlightHUD.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "SceneView.h"
#include "Styling/SlateTypes.h"
#include "UnrealClient.h"

#include "Astro/Atmosphere.h"
#include "Astro/Constants.h"
#include "Astro/Kepler.h"
#include "Astro/Trajectory.h"
#include "Flight/AscentAutopilot.h"
#include "Flight/FlightStick.h"
#include "Flight/GameSettings.h"
#include "Flight/KeyBindings.h"
#include "Flight/ManeuverAutopilot.h"
#include "Flight/MapView.h"
#include "Flight/OrbitCameraComponent.h"
#include "PlanetSim.h"
#include "Planets/Runway.h"
#include "UI/CockpitHud.h"
#include "UI/CockpitScreens.h"
#include "UI/GameUiSubsystem.h"
#include "UI/HudDraw.h"
#include "UI/MenuWidgets.h"
#include "UI/Navball.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"

namespace FlightHUDPrivate
{
	using namespace PlanetSimHud;
	using namespace PlanetSimUi;
	using EMarker = PlanetSimNavball::EMarker;

	const FLinearColor OrbitColor(0.16f, 0.60f, 0.86f);
	const FLinearColor PlannedColor(1.0f, 0.50f, 0.12f);
	const FLinearColor OtherSoiColor(0.58f, 0.38f, 1.0f);
	const FLinearColor ImpactColor(1.0f, 0.22f, 0.13f);
	const FLinearColor TargetColor(1.0f, 0.36f, 0.66f);
	const FLinearColor VesselColor(0.30f, 0.88f, 0.40f);

	// What is drawn over what. (Within one of these layers the order isn't kept.)
	constexpr int32 OnMap = 0, OnMapMarks = 1, OnMapTexts = 2, OnBack = 4, OnFill = 5, OnMark = 6, OnText = 7, OnBall = 8,
					OnTag = OnBall + PlanetSimNavball::Layers, OnTagText = OnTag + 1;

	constexpr double Margin = 16.0;        // between panels and the screen's edge
	constexpr double Between = 10.0;       // between panels
	constexpr double SideWide = 372.0;     // panels at the sides
	constexpr double Padding = 14.0;       // inside panels
	constexpr double Inside = SideWide - 2.0 * Padding;
	constexpr double BallRadius = 104.0;
	constexpr double BallHalf = 162.0;     // the ball with its gauges
	constexpr double WingWide = 290.0;     // speeds left of the ball, SAS right of it
	constexpr double InstrumentsHigh = 134.0;

	struct FFonts
	{
		FSlateFontInfo Title = Font(EFace::TitleStrong, 15.0f, 30);
		FSlateFontInfo Heading = HeadingFont();
		FSlateFontInfo Caption = CaptionFont();
		FSlateFontInfo Body = Font(EFace::TextMedium, 10.5f);
		FSlateFontInfo Small = Font(EFace::Text, 9.5f);
		FSlateFontInfo Button = ButtonFont();
		FSlateFontInfo Key = KeyFont();
		FSlateFontInfo Figure = Font(EFace::Figures, 10.5f);
		FSlateFontInfo Medium = Font(EFace::Figures, 12.0f);
		FSlateFontInfo Large = Font(EFace::Figures, 14.0f);
		FSlateFontInfo Huge = Font(EFace::FiguresStrong, 21.0f);
		FSlateFontInfo Map = Font(EFace::TextMedium, 10.0f);

		FFonts()
		{
			Map.OutlineSettings = FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));  // it stands on the sky and on planets
		}
	};

	const FFonts& Fonts()
	{
		static const FFonts Made;
		return Made;
	}

	// How far below the middle of a row its letters stand.
	double Drop(const FSlateFontInfo& Face)
	{
		return 0.467 * Face.Size;
	}

	// Durations are one figure, also with days in them ("2d 03:12:12"): no unit to split off.
	FString Clock(double Seconds)
	{
		return FormatDuration(Seconds).Replace(TEXT(" "), TEXT("\u00a0"));
	}

	FString Situation(const AUniverseDirector& Universe, const AVessel& Vessel)
	{
		const astro::BodyId Body = Universe.GetVesselBody(&Vessel);
		const astro::BodyInfo& Info = astro::GetBody(Body);
		const astro::StateVector State = Universe.GetVesselState(&Vessel);
		const astro::Orbit Orbit = astro::Orbit::FromStateVector(State, Info.mu, Universe.GetUniversalTime());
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
		if (Vessel.GetAirplane())
		{
			return Vessel.GetAirplane()->IsOnWheels() ? FString(TEXT("Rolling")) : FString::Printf(TEXT("Flying over %s"), *Name);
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
		return FString::Printf(TEXT("Ap %s   Pe %s"), *FormatDistance(Orbit.ApoapsisRadius() - Radius), *FormatDistance(Orbit.PeriapsisRadius() - Radius));
	}

	EMarker SasSign(ESasMode Mode)
	{
		switch (Mode)
		{
		case ESasMode::Prograde: return EMarker::Prograde;
		case ESasMode::Retrograde: return EMarker::Retrograde;
		case ESasMode::Normal: return EMarker::Normal;
		case ESasMode::AntiNormal: return EMarker::AntiNormal;
		case ESasMode::RadialOut: return EMarker::RadialOut;
		case ESasMode::RadialIn: return EMarker::RadialIn;
		case ESasMode::Maneuver: return EMarker::Maneuver;
		case ESasMode::Target: return EMarker::Target;
		case ESasMode::AntiTarget: return EMarker::AntiTarget;
		default: return EMarker::Nose;
		}
	}
}

// --- Widgets ---------------------------------------------------------------------------

bool APlanetSimFlightHUD::BeginPaint()
{
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport || !FSlateApplication::IsInitialized())
	{
		return false;
	}
	if (!Screen)
	{
		SAssignNew(Screen, SHudLayer);
		Viewport->AddViewportWidgetContent(Screen.ToSharedRef(), 5);  // under the scenes' panels and the menus
	}
	// The menus' interface size, as long as the text can be read and everything fits.
	UnitPixels = FMath::Max(0.75f, GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(Canvas->SizeX, Canvas->SizeY)));
	UnitPixels = FMath::Max(0.3, FMath::Min3(UnitPixels, Canvas->ClipX / 1280.0, Canvas->ClipY / 720.0));
	ViewSize = FVector2D(Canvas->ClipX, Canvas->ClipY) / UnitPixels;
	Screen->Paint.Begin(static_cast<float>(UnitPixels), ViewSize);
	return true;
}

void APlanetSimFlightHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Screen)
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Screen.ToSharedRef());
		}
		Screen.Reset();
	}
	Super::EndPlay(Reason);
}

bool APlanetSimFlightHUD::IsMouseIn(const FVector2D& At, const FVector2D& Size) const
{
	return Mouse.X >= At.X && Mouse.Y >= At.Y && Mouse.X <= At.X + Size.X && Mouse.Y <= At.Y + Size.Y;
}

void APlanetSimFlightHUD::Panel(const FVector2D& At, const FVector2D& Size)
{
	Screen->Paint.Brush(FlightHUDPrivate::OnBack, At, Size, PlanetSimUi::PanelBrush());
	bMouseOverUi |= IsMouseIn(At, Size);
}

void APlanetSimFlightHUD::Divider(const FVector2D& At, double Width)
{
	Screen->Paint.Box(FlightHUDPrivate::OnFill, At, FVector2D(Width, 1.0), PlanetSimUi::Hairline);
}

bool APlanetSimFlightHUD::Button(const FVector2D& At, const FVector2D& Size, const FString& Label, bool bActive, bool bEnabled, TOptional<PlanetSimNavball::EMarker> Sign)
{
	using namespace FlightHUDPrivate;
	const bool bOver = IsMouseIn(At, Size);
	const bool bHover = bEnabled && bOver;
	bMouseOverUi |= bOver;
	const FButtonStyle& Style = ButtonStyle();
	Screen->Paint.Brush(OnFill, At, Size, !bEnabled ? &Style.Disabled : bHover && bMouseDown ? &Style.Pressed : bActive ? ActiveBrush() : bHover ? &Style.Hovered : &Style.Normal);
	const FLinearColor Color = !bEnabled ? Fade(Dim, 0.45f) : bActive || bHover ? FLinearColor::White : Ink;
	const double Line = At.Y + 0.5 * Size.Y + Drop(Fonts().Button);
	if (Sign)
	{
		const bool bNose = *Sign == EMarker::Nose;
		PlanetSimNavball::DrawMarker(Screen->Paint, OnMark, *Sign, At + FVector2D(14.0, 0.5 * Size.Y + (bNose ? -1.0 : 0.0)), bNose ? 7.0f : 4.4f,
			bEnabled ? PlanetSimNavball::MarkerColor(*Sign) : Color, 1.3f);
		Screen->Paint.Text(OnText, Label, FVector2D(At.X + 26.0, Line), Fonts().Button, Color);
	}
	else
	{
		Screen->Paint.Text(OnText, Label, FVector2D(At.X + 0.5 * Size.X, Line), Fonts().Button, Color, 0.5);
	}
	if (bHover && bClick && !bClickUsed)
	{
		bClickUsed = true;
		return true;
	}
	return false;
}

void APlanetSimFlightHUD::Caption(const FString& Label, const FVector2D& At, double Share)
{
	using namespace FlightHUDPrivate;
	Screen->Paint.Text(OnText, Label.ToUpper(), At, Fonts().Caption, Dim, Share);
}

void APlanetSimFlightHUD::Figure(const FString& Value, const FVector2D& At, const FSlateFontInfo& Face, const FLinearColor& Color, double Share)
{
	using namespace FlightHUDPrivate;
	FString Number, UnitName;
	SplitUnit(Value, Number, UnitName);
	if (Number.StartsWith(TEXT("-")))
	{
		Number = (Number.Len() == 1 ? TEXT("\u2013") : TEXT("\u2212")) + Number.RightChop(1);
	}
	const double Width = Screen->Paint.Text(OnText, Number, At, Face, Color, Share);
	Screen->Paint.Text(OnText, UnitName, At + FVector2D((1.0 - Share) * Width + 4.0, 0.0), Fonts().Small, Fade(Color, 0.62f));
}

void APlanetSimFlightHUD::Tile(const FString& Label, const FString& Value, const FVector2D& At, const FLinearColor& Color)
{
	Caption(Label, At);
	Figure(Value, At + FVector2D(0.0, 18.0), FlightHUDPrivate::Fonts().Figure, Color);
}

double APlanetSimFlightHUD::KeyCap(const FString& Key, const FVector2D& At)
{
	using namespace FlightHUDPrivate;
	const double Width = FMath::Max(17.0, Screen->Paint.Width(Key, Fonts().Key) + 10.0);
	Screen->Paint.Brush(OnMark, At - FVector2D(0.0, 8.0), FVector2D(Width, 16.0), KeyBrush());
	Screen->Paint.Text(OnText, Key, FVector2D(At.X + 0.5 * Width, At.Y + Drop(Fonts().Key)), Fonts().Key, Ink, 0.5);
	return Width;
}

// --- Frame -----------------------------------------------------------------------------

void APlanetSimFlightHUD::DrawHUD()
{
	using namespace FlightHUDPrivate;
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
	if (!D || !Vessel || !Canvas || !PlayerOwner || !BeginPaint())
	{
		return;
	}

	RealDelta = GetWorld()->DeltaRealTimeSeconds;
	float MouseX = 0.0f, MouseY = 0.0f;
	if (PlayerOwner->GetMousePosition(MouseX, MouseY))
	{
		Mouse = FVector2D(MouseX, MouseY) / UnitPixels;
	}
	bClick = PlayerOwner->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	bMouseDown = PlayerOwner->IsInputKeyDown(EKeys::LeftMouseButton);
	bClickUsed = false;
	bMouseOverUi = false;
	if (NavLogUntil > 0.0)
	{
		LogNavball(*D, *Vessel);
	}
	// Esc (F10 in the editor, where Esc stops play) opens the menu.
	if (UGameUiSubsystem* Ui = UGameUiSubsystem::WantsMenu(PlayerOwner) ? UGameUiSubsystem::Get(this) : nullptr)
	{
		Ui->OpenPause();
		return;
	}
	if (PlanetSimKeys::Pressed(PlayerOwner, EPlanetSimKey::HideUi))
	{
		bShowUi = !bShowUi;
	}
	if (PlanetSimKeys::Pressed(PlayerOwner, EPlanetSimKey::Details))
	{
		bShowDebug = !bShowDebug;
	}
	// In a plane's cockpit its own display, in the glass ahead, takes the place of the instruments. It is part of
	// the plane, so it stays when the rest is hidden.
	const UOrbitCameraComponent* Eye = Vessel->GetCamera();
	const bool bCockpit = !D->IsMapActive() && Vessel->GetAirplane() && Eye && Eye->GetView() == EFlightView::Cockpit;
	if (bCockpit && UpdateProjection())
	{
		PlanetSimCockpitHud::Draw(Screen->Paint, OnMapMarks, *D, *Vessel, CameraLocation, GetWorld()->GetTimeSeconds(),
			[this](const FVector& World, FVector2D& Out) { return Project(World, Out); });
	}
	if (bCockpit)
	{
		if (!CockpitScreens)
		{
			CockpitScreens = NewObject<UCockpitScreens>(this);
		}
		CockpitScreens->Update(*D, *Vessel, GetWorld()->GetTimeSeconds());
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
	const double Bottom = DrawHints(*D) - Between;
	if (bCockpit)
	{
		DrawTopBar(*D);
		if (bShowDebug)
		{
			DrawDebugText(*D, *Vessel);
		}
		return;
	}
	DrawInstruments(*D, *Vessel, Bottom);
	// The panels at the left reach down to the keys, or only to the instruments where the screen is too narrow for both.
	const bool bNarrow = ViewSize.X < 2.0 * (Margin + SideWide + Between + BallHalf + WingWide + Padding);
	const double SideBottom = bNarrow ? Bottom - InstrumentsHigh - Between : Bottom;
	DrawTopBar(*D);
	const double VesselBottom = DrawVesselPanel(*D, *Vessel);
	if (bMap)
	{
		DrawTrackingPanel(*D, VesselBottom + Between, SideBottom);
	}
	else
	{
		DrawStaging(*Vessel, VesselBottom + Between, SideBottom);
	}
	DrawNodePanel(*D, *Vessel, DrawPlanners(*D, *Vessel) + Between);
	if (bShowDebug)
	{
		DrawDebugText(*D, *Vessel);
	}
	if (bMap)
	{
		HandleMapClick(*D, *Vessel);
	}
}

void APlanetSimFlightHUD::PsNavLog(float Seconds)
{
	NavLogUntil = GetWorld()->GetTimeSeconds() + FMath::Max(Seconds, 0.1f);
	NavLog.Reset();
	// Directions in the ball's axes: right, up, out of the screen.
	NavLog.Add(TEXT("time,dt,speed,mode,heading,pitch,up_x,up_y,up_z,north_x,north_y,north_z,prograde_x,prograde_y,prograde_z,normal_x,normal_y,normal_z,radial_x,radial_y,radial_z,velocity_shown"));
}

void APlanetSimFlightHUD::LogNavball(const AUniverseDirector& D, const AVessel& Vessel)
{
	PlanetSimNavball::FInput Input;
	Input.Attitude = Vessel.GetHull()->GetComponentQuat();
	Input.Nav = D.GetNavVectors(&Vessel);
	double Heading = 0.0, Pitch = 0.0;
	PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
	FString Line = FString::Printf(TEXT("%.6f,%.6f,%.9f,%d,%.6f,%.6f"), GetWorld()->GetTimeSeconds(), GetWorld()->GetDeltaSeconds(), Input.Nav.Speed,
		static_cast<int32>(Input.Nav.Mode), Heading, Pitch);
	for (const FVector& Direction : {Input.Nav.Up, Input.Nav.North, Input.Nav.Prograde, Input.Nav.Normal, Input.Nav.RadialOut})
	{
		const FVector Local = Input.Attitude.UnrotateVector(Direction);
		Line += FString::Printf(TEXT(",%.9f,%.9f,%.9f"), Local.Y, -Local.X, Local.Z);
	}
	NavLog.Add(Line + FString::Printf(TEXT(",%.3f"), PlanetSimNavball::VelocityOpacity(Input.Nav)));
	if (GetWorld()->GetTimeSeconds() >= NavLogUntil)
	{
		const FString File = FPaths::ProjectLogDir() / TEXT("navball.csv");
		FFileHelper::SaveStringArrayToFile(NavLog, *File);
		UE_LOG(LogPlanetSim, Display, TEXT("Nav ball: %d frames written to %s"), NavLog.Num() - 1, *File);
		NavLogUntil = 0.0;
		NavLog.Empty();
	}
}

// --- Top middle: the clock ---------------------------------------------------------------

void APlanetSimFlightHUD::DrawTopBar(AUniverseDirector& D)
{
	using namespace FlightHUDPrivate;
	const UUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (!Universe)
	{
		return;
	}
	const FVector2D Size(392.0, 50.0);
	const FVector2D At(FMath::RoundToDouble(0.5 * (ViewSize.X - Size.X)), Margin);
	Panel(At, Size);
	const double Line = At.Y + 22.0;
	Figure(Universe->GetDateTimeString().Replace(TEXT(" "), TEXT("\u00a0\u00a0")) + TEXT(" UT"), FVector2D(At.X + Padding, Line), Fonts().Figure, Ink);

	const bool bWarping = D.GetWarpIndex() > 0;
	const FString Rate = FText::AsNumber(FMath::RoundToInt64(Universe->GetWarpRate())).ToString() + TEXT("\u00d7");
	const double RateWidth = Screen->Paint.Text(OnText, Rate, FVector2D(At.X + Size.X - Padding, Line), Fonts().Figure, bWarping ? Accent : Ink, 1.0);
	Caption(D.IsOnRails() ? TEXT("On rails") : Universe->GetWarpIndex() > 0 ? TEXT("Physics") : TEXT("Warp"), FVector2D(At.X + Size.X - Padding - RateWidth - 8.0, Line), 1.0);

	// A mark for each warp rate, first those the physics keeps up with.
	const int32 Rates = UUniverseSubsystem::GetWarpRates().Num();
	const double Step = (Size.X - 2.0 * Padding + 3.0) / Rates;
	for (int32 Index = 0; Index < Rates; ++Index)
	{
		const FLinearColor Color = Index <= UUniverseSubsystem::MaxPhysicsWarpIndex ? Good : Accent;
		Screen->Paint.Box(OnFill, FVector2D(At.X + Padding + Index * Step, At.Y + 34.0), FVector2D(Step - 3.0, 4.0), Index <= D.GetWarpIndex() ? Color : Faint);
	}

	if (const FString& Status = D.GetStatusMessage(); !Status.IsEmpty())
	{
		const FString Message = Screen->Paint.Fit(Status, Fonts().Body, ViewSize.X - 100.0);
		const double Width = Screen->Paint.Width(Message, Fonts().Body) + 32.0;
		const FVector2D MessageAt(FMath::RoundToDouble(0.5 * (ViewSize.X - Width)), At.Y + Size.Y + 8.0);
		Screen->Paint.Brush(OnBack, MessageAt, FVector2D(Width, 28.0), PlateBrush());
		Screen->Paint.Box(OnFill, MessageAt + FVector2D(0.0, 6.0), FVector2D(3.0, 16.0), Accent);
		Screen->Paint.Text(OnText, Message, MessageAt + FVector2D(0.5 * Width, 14.0 + Drop(Fonts().Body)), Fonts().Body, Ink, 0.5);
	}
}

// --- Top left: the vessel ------------------------------------------------------------------

double APlanetSimFlightHUD::DrawVesselPanel(AUniverseDirector& D, AVessel& Vessel)
{
	using namespace FlightHUDPrivate;
	const double Ut = D.GetUniversalTime();
	const astro::BodyId Body = D.GetReferenceBody();
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const astro::Orbit Orbit = D.GetActiveVesselOrbit();
	FHudPaint& Paint = Screen->Paint;
	const double X = Margin + Padding;
	double Y = Margin;

	Paint.Text(OnText, Paint.Fit(Vessel.GetVesselName().ToUpper(), Fonts().Title, Inside), FVector2D(X, Y + 27.0), Fonts().Title, Ink);
	Paint.Text(OnText, Situation(D, Vessel), FVector2D(X, Y + 45.0), Fonts().Body, Dim);
	Y += 57.0;

	// The orbit's two ends, then its shape.
	Divider(FVector2D(X, Y), Inside);
	auto Apsis = [&](const TCHAR* Label, const FString& Height, const FString& When, double Left, const FLinearColor& Color) {
		Caption(Label, FVector2D(Left, Y + 19.0));
		Figure(Height, FVector2D(Left, Y + 41.0), Fonts().Large, Color);
		const bool bTime = When.Contains(TEXT(":"));
		const double Before = bTime ? Paint.Text(OnText, TEXT("in"), FVector2D(Left, Y + 58.0), Fonts().Body, Dim) + 6.0 : 0.0;
		Paint.Text(OnText, When, FVector2D(Left + Before, Y + 58.0), bTime ? Fonts().Figure : Fonts().Body, Dim);
	};
	// A plane in the air is flown by its speed and height, not by its orbit.
	const FAtmosphereState Air = D.GetAtmosphereState(&Vessel);
	const FVesselAirplane* Plane = Vessel.GetAirplane() && Air.Density > 2.0e-3 ? Vessel.GetAirplane() : nullptr;
	// (A craft at rest on the ground is at its orbit's highest point all the time: just there, or a whole orbit before it.)
	const double Whole = Orbit.IsElliptic() ? Orbit.Period() : UE_DOUBLE_BIG_NUMBER;
	auto In = [Ut, Whole](const std::optional<double>& Time) {
		return !Time ? FString(TEXT("\u2013")) : *Time - Ut < 1.0 || *Time - Ut > Whole - 1.0 ? FString(TEXT("now")) : Clock(*Time - Ut);
	};
	if (Plane)
	{
		const vessel::AirplaneReadings& Now = Plane->GetReadings();
		const FVector Up = (Vessel.GetCenterOfMassWorld() - Air.BodyCentreWorld).GetSafeNormal();
		double Stands = 0.0;
		for (const vessel::Airplane::Wheel& Wheel : Plane->GetPlane().Wheels())
		{
			Stands = Wheel.contact.x - Vessel.GetMassProperties().centerOfMass.x;
		}
		const bool bStall = Now.stalled > 0.35 && Now.wheelsDown == 0;
		Apsis(TEXT("Airspeed"), FString::Printf(TEXT("%.0f m/s"), Now.speed), bStall ? FString(TEXT("stall: ease the stick")) : FString::Printf(TEXT("%.0f km/h"), 3.6 * Now.speed), X,
			bStall ? ImpactColor : Ink);
		Apsis(TEXT("Above ground"), FormatDistance(FMath::Max(Air.SurfaceAltitude - Stands, 0.0)),
			Now.wheelsDown > 0 ? FString(TEXT("on its wheels")) : FString::Printf(TEXT("%s %.0f m/s"), (Air.AirVelocityWorld | Up) < 0.0 ? TEXT("sinking") : TEXT("climbing"), FMath::Abs(Air.AirVelocityWorld | Up)),
			X + 0.5 * Inside + 4.0, Ink);
	}
	else if (Orbit.IsElliptic())
	{
		Apsis(TEXT("Apoapsis"), FormatDistance(Orbit.ApoapsisRadius() - Info.meanRadius), In(astro::NextApoapsisTime(Orbit, Ut)), X, Ink);
	}
	else
	{
		Apsis(TEXT("Apoapsis"), TEXT("none"), TEXT("escaping"), X, Ink);
	}
	if (!Plane)
	{
		Apsis(TEXT("Periapsis"), FormatDistance(Orbit.PeriapsisRadius() - Info.meanRadius), In(astro::NextPeriapsisTime(Orbit, Ut)), X + 0.5 * Inside + 4.0,
			Orbit.PeriapsisRadius() < Info.meanRadius ? ImpactColor : Ink);
	}
	Y += 69.0;
	Divider(FVector2D(X, Y), Inside);

	// Rows of small figures.
	constexpr double TileHigh = 42.0;
	if (Plane)
	{
		const vessel::AirplaneReadings& Now = Plane->GetReadings();
		Tile(TEXT("Mach"), FString::Printf(TEXT("%.2f"), Now.mach), FVector2D(X, Y + 18.0), Ink);
		Tile(TEXT("Attack"), FString::Printf(TEXT("%.1f\u00b0"), Now.speed > 15.0 ? FMath::RadiansToDegrees(Now.angleOfAttack) : 0.0), FVector2D(X + 76.0, Y + 18.0), Now.stalled > 0.35 ? ImpactColor : Ink);
		Tile(TEXT("Load"), FString::Printf(TEXT("%.1f g"), Now.load), FVector2D(X + 174.0, Y + 18.0), Ink);
		Tile(TEXT("Thrust"), FString::Printf(TEXT("%.0f kN"), Now.thrust / 1000.0), FVector2D(X + 280.0, Y + 18.0), Ink);
	}
	else
	{
		const double Inclination = FMath::RadiansToDegrees(astro::AngleBetween(Orbit.Normal(), astro::BodySpinAxis(Body)));
		Tile(TEXT("Inclination"), FString::Printf(TEXT("%.2f\u00b0"), Inclination), FVector2D(X, Y + 18.0), Ink);
		Tile(TEXT("Eccentricity"), FString::Printf(TEXT("%.4f"), Orbit.eccentricity), FVector2D(X + 108.0, Y + 18.0), Ink);
		Tile(TEXT("Period"), Orbit.IsElliptic() ? Clock(Orbit.Period()) : FString(TEXT("-")), FVector2D(X + 222.0, Y + 18.0), Ink);
	}
	Y += TileHigh;

	// Through the air and under thrust.
	const AVessel::FFlightConditions& Conditions = Vessel.GetConditions();
	if (!Plane && (Conditions.DynamicPressure > 1.0 || Conditions.GForce > 0.05))
	{
		Tile(TEXT("Mach"), FString::Printf(TEXT("%.2f"), Conditions.Mach), FVector2D(X, Y + 18.0), Ink);
		Tile(TEXT("Pressure q"), FString::Printf(TEXT("%.1f kPa"), Conditions.DynamicPressure / 1000.0), FVector2D(X + 76.0, Y + 18.0), Ink);
		Tile(TEXT("Highest q"), FString::Printf(TEXT("%.1f kPa"), Conditions.MaxDynamicPressure / 1000.0), FVector2D(X + 174.0, Y + 18.0), Ink);
		Tile(TEXT("Load"), FString::Printf(TEXT("%.1f g"), Conditions.GForce), FVector2D(X + 280.0, Y + 18.0), Ink);
		Y += TileHigh;
	}
	if (Conditions.HottestFraction > 0.35 && Conditions.HottestPart >= 0 && Conditions.HottestPart < Vessel.GetModel().PartCount())
	{
		const FString Name = UTF8_TO_TCHAR(Vessel.GetModel().Definition(Conditions.HottestPart).name.c_str());
		const FLinearColor Heat = Conditions.HottestFraction > 0.85 ? ImpactColor : Conditions.HottestFraction > 0.6 ? Accent : Ink;
		Caption(TEXT("Hottest part"), FVector2D(X, Y + 18.0));
		Paint.Text(OnText, Paint.Fit(Name, Fonts().Body, 164.0), FVector2D(X, Y + 36.0), Fonts().Body, Heat);
		Tile(TEXT("Skin"), FString::Printf(TEXT("%.0f K"), Vessel.GetModel().GetCraft().parts[Conditions.HottestPart].skinTemperature), FVector2D(X + 174.0, Y + 18.0), Heat);
		Tile(TEXT("Of its limit"), FString::Printf(TEXT("%.0f %%"), Conditions.HottestFraction * 100.0), FVector2D(X + 280.0, Y + 18.0), Heat);
		Y += TileHigh;
	}
	if (const TOptional<astro::Encounter> Encounter = D.GetActiveEncounter())
	{
		const FLinearColor Color = Encounter->periapsisAltitude < 0.0 ? ImpactColor : OtherSoiColor;
		Caption(TEXT("Encounter"), FVector2D(X, Y + 18.0));
		Paint.Text(OnText, Paint.Fit(PlanetSim::BodyName(Encounter->body), Fonts().Body, 100.0), FVector2D(X, Y + 36.0), Fonts().Body, Color);
		Tile(TEXT("Periapsis"), FormatDistance(Encounter->periapsisAltitude), FVector2D(X + 108.0, Y + 18.0), Color);
		Tile(TEXT("In"), Clock(Encounter->periapsisTime - Ut), FVector2D(X + 222.0, Y + 18.0), Color);
		Y += TileHigh;
	}
	astro::StateVector TargetState;
	if (D.GetTarget().bValid && D.GetTargetState(Body, TargetState))
	{
		const astro::StateVector State = D.GetActiveVesselState();
		Caption(TEXT("Target"), FVector2D(X, Y + 18.0));
		Paint.Text(OnText, Paint.Fit(D.GetTargetName(), Fonts().Body, 100.0), FVector2D(X, Y + 36.0), Fonts().Body, TargetColor);
		Tile(TEXT("Distance"), FormatDistance((TargetState.position - State.position).Length()), FVector2D(X + 108.0, Y + 18.0), TargetColor);
		Tile(TEXT("Relative speed"), FormatSpeed((State.velocity - TargetState.velocity).Length()), FVector2D(X + 222.0, Y + 18.0), TargetColor);
		Y += TileHigh;
	}

	// The craft's own state, in words.
	bool bRows = false;
	auto Row = [&](const TCHAR* Label, const FString& Value, const FLinearColor& Color, const FString& Key) {
		if (!bRows)
		{
			bRows = true;
			Divider(FVector2D(X, Y + 2.0), Inside);
			Y += 8.0;
		}
		const double Middle = Y + 10.0;
		Caption(Label, FVector2D(X, Middle + Drop(Fonts().Caption)));
		const double Width = Paint.Text(OnText, Paint.Fit(Value, Fonts().Body, Inside - 76.0), FVector2D(X + 76.0, Middle + Drop(Fonts().Body)), Fonts().Body, Color);
		if (!Key.IsEmpty())
		{
			KeyCap(Key, FVector2D(X + 76.0 + Width + 8.0, Middle));
		}
		Y += 20.0;
	};
	if (const IVesselAutopilot* Autopilot = Vessel.GetAutopilot())
	{
		Row(TEXT("Autopilot"), Autopilot->GetStatus(), Accent, FString());
	}
	for (int32 Index = 0; Index < Vessel.GetModel().PartCount(); ++Index)
	{
		if (!Vessel.GetModel().Definition(Index).parachute)
		{
			continue;
		}
		const vessel::CraftPart& Part = Vessel.GetModel().GetCraft().parts[Index];
		const FString ChuteState = Part.chuteCut ? FString(TEXT("torn off"))
								 : Part.chuteDeploy >= 1.0 ? FString(TEXT("open"))
								 : Part.chuteDeploy > 0.0 ? FString::Printf(TEXT("opening, %.0f%%"), Part.chuteDeploy * 100.0)
								 : Part.activated ? FString(TEXT("armed: opens below 3 km and 300 m/s"))
												  : FString(TEXT("packed: stage it to arm it"));
		Row(TEXT("Parachute"), ChuteState, Part.chuteCut ? ImpactColor : Ink, FString());
		break;
	}
	if (Plane)
	{
		const vessel::AirplaneState& State = Plane->GetState();
		const bool bThrust = Plane->GetReadings().thrust > 1.0;
		Row(TEXT("Jet"), !bThrust ? FString(TEXT("out")) : State.reheat > 0.05 ? FString(TEXT("full, with the afterburner")) : FString::Printf(TEXT("%.0f %%"), 100.0 * State.spool),
			!bThrust ? ImpactColor : State.reheat > 0.05 ? Accent : Ink, FString());
		static const TCHAR* const FlapNames[] = {TEXT("up"), TEXT("half down"), TEXT("down")};
		Row(TEXT("Flaps"), FlapNames[Plane->GetFlaps()], Ink, PlanetSimKeys::Label(EPlanetSimKey::FlapsDown) + TEXT("  ") + PlanetSimKeys::Label(EPlanetSimKey::FlapsUp));
		double Deploy = 0.0;
		for (const vessel::CraftPart& Part : Vessel.GetModel().GetCraft().parts)
		{
			Deploy = FMath::Max(Deploy, Part.legDeploy);
		}
		Row(TEXT("Wheels"), Plane->bGearBroken ? TEXT("broken off") : Deploy > 0.99 ? TEXT("down") : Deploy < 0.01 ? TEXT("up") : TEXT("moving"),
			Plane->bGearBroken ? ImpactColor : Deploy > 0.01 && Deploy < 0.99 ? Accent : Ink, PlanetSimKeys::Label(EPlanetSimKey::Legs));
		const bool bParked = Plane->IsParkingBrakeOn();
		Row(TEXT("Brakes"), bParked ? TEXT("parking brake on") : Plane->GetControls().wheelBrake > 0.1 ? TEXT("wheels braked") : Plane->IsAirBrakeOut() ? TEXT("air brake out") : TEXT("off"),
			bParked || Plane->IsAirBrakeOut() ? Accent : Ink, PlanetSimKeys::Label(bParked || Plane->IsOnWheels() ? EPlanetSimKey::ParkingBrake : EPlanetSimKey::AirBrake));
		Row(TEXT("Stability"), Plane->HasAssist() ? TEXT("help on") : TEXT("help off"), Plane->HasAssist() ? Ink : Accent, PlanetSimKeys::Label(EPlanetSimKey::Sas));
		const PlanetSimStick::FReading Stick = PlanetSimSettings::Get().bStick ? PlanetSimStick::Read() : PlanetSimStick::FReading();
		Row(TEXT("Stick"), Stick.bConnected ? Stick.Name : FString(TEXT("none, flying by keys")), Stick.bConnected ? Ink : Dim, FString());
		// The way home.
		if (Body == astro::BodyId::Earth)
		{
			const FVector Up = (Vessel.GetCenterOfMassWorld() - Air.BodyCentreWorld).GetSafeNormal();
			const astro::Vec3d Here = (Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized(), Home = PlanetSim::Runway::Middle();
			const double Far = astro::AngleBetween(Here, Home) * Info.meanRadius;
			if (Far > 2500.0)
			{
				const astro::Vec3d East = astro::Cross(astro::Vec3d(0.0, 0.0, 1.0), Here).Normalized(), North = astro::Cross(Here, East);
				const double Bearing = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(astro::Dot(Home, East), astro::Dot(Home, North))) + 360.0, 360.0);
				Row(TEXT("Runway"), FString::Printf(TEXT("%s, heading %03.0f\u00b0"), *FormatDistance(Far), Bearing), Ink, FString());
			}
		}
	}
	else if (Vessel.HasLegs())
	{
		Row(TEXT("Legs"), Vessel.AreLegsDown() ? TEXT("out") : TEXT("in"), Ink, PlanetSimKeys::Label(EPlanetSimKey::Legs));
	}
	Y += bRows ? 8.0 : 4.0;
	Panel(FVector2D(Margin, Margin), FVector2D(SideWide, Y - Margin));
	return Y;
}

// --- Bottom left: staging and propellants ------------------------------------------------

void APlanetSimFlightHUD::DrawStaging(AVessel& Vessel, double Top, double Bottom)
{
	using namespace FlightHUDPrivate;
	FHudPaint& Paint = Screen->Paint;
	const TArray<vessel::StageInfo>& Stages = Vessel.GetStageInfo();
	const vessel::VesselModel& Model = Vessel.GetModel();
	struct FHeld
	{
		FString Name;
		double Amount = 0.0, Capacity = 0.0;
	};
	TArray<FHeld> Resources;
	auto DrawHeld = [&](const TArray<FHeld>& Each, double X, double Y) {
		for (const FHeld& Held : Each)
		{
			constexpr double High = 20.0, BarAt = 76.0, BarLong = 184.0;
			const double Share = FMath::Clamp(Held.Amount / Held.Capacity, 0.0, 1.0), Middle = Y + 0.5 * High;
			Paint.Text(OnText, Held.Name, FVector2D(X, Middle + Drop(Fonts().Body)), Fonts().Body, Dim);
			Paint.Box(OnFill, FVector2D(X + BarAt, Middle - 2.0), FVector2D(BarLong, 4.0), Faint);
			Paint.Box(OnMark, FVector2D(X + BarAt, Middle - 2.0), FVector2D(BarLong * Share, 4.0), Share < 0.1 ? ImpactColor : Fade(Ink, 0.8f));
			Figure(FString::Printf(TEXT("%.1f t"), Held.Amount / 1000.0), FVector2D(X + Inside - 11.0, Middle + Drop(Fonts().Figure)), Fonts().Figure, Ink, 1.0);
			Y += High;
		}
	};
	for (int32 Index = 0; Index < vessel::kResourceCount; ++Index)
	{
		const vessel::Resource Resource = static_cast<vessel::Resource>(Index);
		const double Amount = Model.ResourceTotal(Resource);
		if (Amount <= 0.0 || vessel::GetResource(Resource).massless)
		{
			continue;
		}
		FHeld& Held = Resources.AddDefaulted_GetRef();
		Held.Name = UTF8_TO_TCHAR(vessel::GetResource(Resource).id);
		Held.Amount = Amount;
		for (int32 Part = 0; Part < Model.PartCount(); ++Part)
		{
			Held.Capacity += Model.Definition(Part).tank ? Model.Definition(Part).tank->capacity[Index] : 0.0;
		}
		Held.Capacity = FMath::Max(Held.Capacity, Amount);
	}

	constexpr double RowHigh = 20.0;
	if (const FVesselAirplane* Plane = Vessel.GetAirplane())
	{
		// A plane has no stages: how much it weighs, and how long its fuel lasts like this.
		const double Head = 42.0, High = Head + Resources.Num() * RowHigh + 7.0, X = Margin + Padding;
		double Y = Bottom - High, Fuel = 0.0;
		for (const FHeld& Held : Resources)
		{
			Fuel += Held.Amount;
		}
		Panel(FVector2D(Margin, Y), FVector2D(SideWide, High));
		Paint.Text(OnText, TEXT("FUEL"), FVector2D(X, Y + 23.0), Fonts().Heading, Ink);
		const double Use = Plane->GetReadings().massFlow;
		Caption(TEXT("Lasts"), FVector2D(X + 76.0, Y + 23.0));
		Paint.Text(OnText, Use > 1.0e-4 ? Clock(Fuel / Use) : FString(TEXT("-")), FVector2D(X + 108.0, Y + 23.0), Fonts().Figure, Ink);
		Caption(TEXT("Mass"), FVector2D(X + 250.0, Y + 23.0), 1.0);
		Figure(FString::Printf(TEXT("%.1f t"), Vessel.GetMassProperties().mass / 1000.0), FVector2D(X + Inside - 11.0, Y + 23.0), Fonts().Figure, Ink, 1.0);
		Divider(FVector2D(X, Y + 34.0), Inside);
		Y += Head - 3.0;
		DrawHeld(Resources, X, Y);
		return;
	}
	const double Rest = 63.0 + (Resources.Num() > 0 ? 11.0 + Resources.Num() * RowHigh : 0.0) + 7.0;
	// The stages to come, as many as there is room for; the figures at the top count them all.
	const int32 Shown = FMath::Min(Stages.Num(), FMath::Max(1, FMath::FloorToInt32((Bottom - Top - Rest) / RowHigh)));
	const double High = Rest + Shown * RowHigh;
	const double X = Margin + Padding, Right = X + Inside;
	double Y = Bottom - High;
	Panel(FVector2D(Margin, Y), FVector2D(SideWide, High));

	// Figures of a column end at the same place, whatever their length.
	const double DeltaVEnd = X + 144.0, BurnEnd = X + 240.0, MassEnd = Right - 11.0;
	Paint.Text(OnText, TEXT("STAGES"), FVector2D(X, Y + 23.0), Fonts().Heading, Ink);
	Figure(FString::Printf(TEXT("%.0f m/s"), Vessel.GetTotalDeltaV()), FVector2D(DeltaVEnd, Y + 23.0), Fonts().Figure, Ink, 1.0);
	Figure(FString::Printf(TEXT("%.1f t"), Vessel.GetMassProperties().mass / 1000.0), FVector2D(MassEnd, Y + 23.0), Fonts().Figure, Ink, 1.0);
	Caption(TEXT("Mass"), FVector2D(BurnEnd + 10.0, Y + 23.0), 1.0);
	Divider(FVector2D(X, Y + 34.0), Inside);
	Caption(TEXT("\u0394v, vacuum"), FVector2D(DeltaVEnd + 27.0, Y + 51.0), 1.0);
	Caption(TEXT("Burn"), FVector2D(BurnEnd + 10.0, Y + 51.0), 1.0);
	Caption(TEXT("Thrust/weight"), FVector2D(Right, Y + 51.0), 1.0);
	Y += 58.0;
	const double Gravity = 9.80665;
	for (int32 Index = 0; Index < Shown; ++Index)
	{
		const vessel::StageInfo& Stage = Stages[Index];
		const bool bCurrent = Index == 0 && !Vessel.AreEnginesStarved();
		if (bCurrent)
		{
			Paint.Box(OnFill, FVector2D(Margin + 1.0, Y), FVector2D(SideWide - 2.0, RowHigh), Fade(Accent, 0.16f));
			Paint.Box(OnMark, FVector2D(Margin, Y), FVector2D(3.0, RowHigh), Accent);
		}
		const FLinearColor Color = bCurrent ? FLinearColor::White : Fade(Ink, 0.75f);
		const double Line = Y + 0.5 * RowHigh + Drop(Fonts().Figure);
		Paint.Text(OnText, FString::Printf(TEXT("Stage %d"), Stage.stage), FVector2D(X, Line), Fonts().Body, Color);
		Figure(FString::Printf(TEXT("%.0f m/s"), Stage.deltaV), FVector2D(DeltaVEnd, Line), Fonts().Figure, Color, 1.0);
		Figure(FString::Printf(TEXT("%.0f s"), Stage.burnTime), FVector2D(BurnEnd, Line), Fonts().Figure, Color, 1.0);
		Figure(FString::Printf(TEXT("%.2f"), Stage.startMass > 0.0 ? Stage.thrust / (Stage.startMass * Gravity) : 0.0), FVector2D(Right, Line), Fonts().Figure, Color, 1.0);
		Y += RowHigh;
	}
	Y += 5.0;
	if (Resources.Num() > 0)
	{
		Divider(FVector2D(X, Y), Inside);
		Y += 5.0;
	}
	DrawHeld(Resources, X, Y);
}

// --- Bottom left in the map: bodies and vessels --------------------------------------------

void APlanetSimFlightHUD::DrawTrackingPanel(AUniverseDirector& D, double Top, double Bottom)
{
	using namespace FlightHUDPrivate;
	FHudPaint& Paint = Screen->Paint;
	TArray<AVessel*> Vessels;
	for (AVessel* Each : D.GetVessels())
	{
		if (Each)
		{
			Vessels.Add(Each);
		}
	}
	const astro::BodyId Bodies[] = {astro::BodyId::Earth, astro::BodyId::Moon};
	constexpr double RowHigh = 27.0, HeadHigh = 41.0, RestHigh = 16.0;
	// As many vessels at a time as there is room for.
	const int32 Room = FMath::Max(1, FMath::FloorToInt32((Bottom - Top - HeadHigh - UE_ARRAY_COUNT(Bodies) * RowHigh - RestHigh) / RowHigh));
	const int32 Pages = FMath::Max(1, FMath::DivideAndRoundUp(Vessels.Num(), Room));
	TrackingPage = FMath::Clamp(TrackingPage, 0, Pages - 1);
	const int32 First = TrackingPage * Room, Shown = FMath::Min(Room, Vessels.Num() - First);

	const double High = HeadHigh + (static_cast<int32>(UE_ARRAY_COUNT(Bodies)) + Shown) * RowHigh + RestHigh;
	const double X = Margin + Padding, Right = X + Inside;
	double Y = Bottom - High;
	Panel(FVector2D(Margin, Y), FVector2D(SideWide, High));
	AMapView* Map = D.GetMapView();
	Paint.Text(OnText, TEXT("TRACKING"), FVector2D(X, Y + 23.0), Fonts().Heading, Ink);
	const FString Focus = Paint.Fit(FString::Printf(TEXT("view round %s"), Map ? *Map->GetFocusName() : TEXT("-")), Fonts().Body, Pages > 1 ? 140.0 : 200.0);
	const double FocusWidth = Paint.Text(OnText, Focus, FVector2D(X + 90.0, Y + 23.0), Fonts().Body, Dim);
	KeyCap(PlanetSimKeys::Label(EPlanetSimKey::MapFocus), FVector2D(X + 98.0 + FocusWidth, Y + 18.0));
	if (Pages > 1)
	{
		const FVector2D Small(24.0, 21.0);
		if (Button(FVector2D(Right - 2.0 * Small.X - 4.0, Y + 7.0), Small, TEXT("\u2039"), false, TrackingPage > 0))
		{
			--TrackingPage;
		}
		if (Button(FVector2D(Right - Small.X, Y + 7.0), Small, TEXT("\u203a"), false, TrackingPage + 1 < Pages))
		{
			++TrackingPage;
		}
	}
	Divider(FVector2D(X, Y + 34.0), Inside);
	Y += HeadHigh - 2.0;

	const FVector2D Size(56.0, 22.0);
	const double FirstButton = Right - 2.0 * Size.X - 4.0, SecondButton = Right - Size.X;
	for (const astro::BodyId Body : Bodies)
	{
		const bool bTargeted = D.GetTarget().bValid && D.GetTarget().bIsBody && D.GetTarget().Body == Body;
		Paint.Text(OnText, PlanetSim::BodyName(Body), FVector2D(X, Y + 0.5 * RowHigh + Drop(Fonts().Body)), Fonts().Body, Ink);
		if (Button(FVector2D(FirstButton, Y + 2.0), Size, TEXT("Focus"), Map && !Map->IsFocusOnVessel() && Map->GetFocusBody() == Body) && Map)
		{
			Map->FocusBody(Body);
		}
		if ((Body != D.GetReferenceBody() || bTargeted) && Button(FVector2D(SecondButton, Y + 2.0), Size, TEXT("Target"), bTargeted))
		{
			bTargeted ? D.ClearTarget() : D.SetTargetBody(Body);
		}
		Y += RowHigh;
	}
	Divider(FVector2D(X, Y + 4.0), Inside);
	Y += 9.0;
	for (int32 Index = First; Index < First + Shown; ++Index)
	{
		AVessel* Other = Vessels[Index];
		const bool bActive = Other == D.GetActiveVesselActor();
		const bool bTargeted = D.GetTarget().bValid && !D.GetTarget().bIsBody && D.GetTarget().Vessel.Get() == Other;
		const double Line = Y + 0.5 * RowHigh + Drop(Fonts().Body);
		if (bActive)
		{
			Paint.Box(OnFill, FVector2D(Margin + 1.0, Y), FVector2D(SideWide - 2.0, RowHigh), Fade(Accent, 0.16f));
			Paint.Box(OnMark, FVector2D(Margin, Y), FVector2D(3.0, RowHigh), Accent);
		}
		const double Space = (bActive ? Right : FirstButton - 8.0) - X;
		const FString Name = Paint.Fit(Other->GetVesselName(), Fonts().Body, 0.6 * Space);
		const double NameWidth = Paint.Text(OnText, Name, FVector2D(X, Line), Fonts().Body, bActive ? FLinearColor::White : Ink);
		Paint.Text(OnText, Paint.Fit(Situation(D, *Other), Fonts().Small, Space - NameWidth - 8.0), FVector2D(X + NameWidth + 8.0, Line), Fonts().Small, Dim);
		if (!bActive)
		{
			if (Button(FVector2D(FirstButton, Y + 2.0), Size, TEXT("Fly")))
			{
				D.SwitchToVessel(Other);
				return;
			}
			if (Button(FVector2D(SecondButton, Y + 2.0), Size, TEXT("Target"), bTargeted))
			{
				bTargeted ? D.ClearTarget() : D.SetTargetVessel(Other);
			}
		}
		Y += RowHigh;
	}
}

// --- Bottom middle: speeds, the ball, SAS --------------------------------------------------

double APlanetSimFlightHUD::FuelLeft(const AVessel& Vessel)
{
	const vessel::VesselModel& Model = Vessel.GetModel();
	const std::vector<vessel::CraftPart>& Parts = Model.GetCraft().parts;
	const double Now = FPlatformTime::Seconds();
	if (FuelVessel.Get() != &Vessel || FuelPartCount != Model.PartCount() || Now > FuelLookup)
	{
		FuelVessel = &Vessel;
		FuelPartCount = Model.PartCount();
		FuelLookup = Now + 0.5;
		FuelParts.Reset();
		// The engines that burn, or else those the next stage lights.
		bool bBurning = false;
		int32 Next = MAX_int32;
		for (int32 Index = 0; Index < FuelPartCount; ++Index)
		{
			// (A jet drinks from its own part.)
			if (Model.Definition(Index).airframe && Model.Definition(Index).airframe->jet)
			{
				FuelParts.AddUnique({Index, static_cast<int32>(vessel::Resource::RP1)});
			}
			if (Model.Definition(Index).engine)
			{
				bBurning |= Parts[Index].activated && !Parts[Index].flamedOut;
				Next = !Parts[Index].activated && Parts[Index].stage >= 0 ? FMath::Min(Next, Parts[Index].stage) : Next;
			}
		}
		for (int32 Index = 0; Index < FuelPartCount; ++Index)
		{
			if (Model.Definition(Index).engine && (bBurning ? Parts[Index].activated && !Parts[Index].flamedOut : !Parts[Index].activated && Parts[Index].stage == Next))
			{
				for (const std::pair<vessel::Resource, double>& Propellant : Model.Definition(Index).engine->propellants)
				{
					for (const int Source : Model.FuelSources(Index, Propellant.first))
					{
						FuelParts.AddUnique({Source, static_cast<int32>(Propellant.first)});
					}
				}
			}
		}
	}
	double Amount = 0.0, Capacity = 0.0;
	for (const TPair<int32, int32>& Each : FuelParts)
	{
		Amount += Parts[Each.Key].resources[Each.Value];
		Capacity += Model.Definition(Each.Key).tank ? Model.Definition(Each.Key).tank->capacity[Each.Value] : 0.0;
	}
	return Capacity > 0.0 ? FMath::Clamp(Amount / Capacity, 0.0, 1.0) : -1.0;
}

void APlanetSimFlightHUD::DrawGauge(const FVector2D& Centre, double Way, double Share, const FString& Label, double LabelLine, const FLinearColor& Color)
{
	using namespace FlightHUDPrivate;
	constexpr double Reach = 42.0, Thick = 6.0;
	const float Radius = static_cast<float>(BallRadius) + 18.0f;
	// Filled upwards from below, on the left of the ball (Way -1) or the right (1).
	const double Middle = Way > 0.0 ? 0.0 : 180.0, Low = Middle + Way * Reach, High = Middle - Way * Reach;
	Screen->Paint.Arc(OnBall, Centre, Radius, Low, High, Faint, Thick);
	if (Share > 0.001)
	{
		Screen->Paint.Arc(OnBall + 1, Centre, Radius, Low, FMath::Lerp(Low, High, FMath::Min(Share, 1.0)), Color, Thick);
	}
	for (const double Quarter : {0.25, 0.5, 0.75})
	{
		const double Angle = FMath::DegreesToRadians(FMath::Lerp(Low, High, Quarter));
		const FVector2D Out(FMath::Cos(Angle), FMath::Sin(Angle));
		Screen->Paint.Line(OnBall + 2, Centre + Out * (Radius - 0.5 * Thick), Centre + Out * (Radius + 0.5 * Thick), Night, 1.5f);
	}
	const double Edge = Centre.X + Way * (BallHalf - 6.0);
	Caption(Label, FVector2D(Edge, LabelLine), Way > 0.0 ? 1.0 : 0.0);
	Figure(Share < 0.0 ? FString(TEXT("-")) : FString::Printf(TEXT("%.0f %%"), Share * 100.0), FVector2D(Way > 0.0 ? Edge - 48.0 : Edge + 62.0, LabelLine), Fonts().Figure, Ink, 1.0);
}

void APlanetSimFlightHUD::DrawInstruments(AUniverseDirector& D, AVessel& Vessel, double Bottom)
{
	using namespace FlightHUDPrivate;
	FHudPaint& Paint = Screen->Paint;
	const FVector2D Centre(FMath::RoundToDouble(0.5 * ViewSize.X), Bottom - 118.0);
	const double Top = Bottom - InstrumentsHigh;
	const double Half = BallHalf + WingWide + Padding;

	// The panel and the ball's place in it, one shape: seen from the ball's centre its outline goes once round.
	{
		constexpr double Cap = 134.0, Corner = 4.0;
		TArray<FVector2f> Outline, Beyond;  // and a pixel farther out, where the colour has faded away
		auto Round = [&](const FVector2D& Middle, double Radius, double From, double To, int32 Steps) {
			for (int32 Index = 0; Index <= Steps; ++Index)
			{
				const double Angle = FMath::DegreesToRadians(FMath::Lerp(From, To, static_cast<double>(Index) / Steps));
				const FVector2D Way(FMath::Cos(Angle), FMath::Sin(Angle));
				Outline.Add(FVector2f(Middle + Way * Radius));
				Beyond.Add(FVector2f(Middle + Way * (Radius + 1.0 / UnitPixels)));
			}
		};
		const double Meet = FMath::RadiansToDegrees(FMath::Asin((Centre.Y - Top) / Cap));  // where the round part leaves the panel's top
		Round(FVector2D(Centre.X - Half + Corner, Top + Corner), Corner, 180.0, 270.0, 4);
		Round(Centre, Cap, 180.0 + Meet, 360.0 - Meet, 64);
		Round(FVector2D(Centre.X + Half - Corner, Top + Corner), Corner, 270.0, 360.0, 4);
		Round(FVector2D(Centre.X + Half - Corner, Bottom - Corner), Corner, 0.0, 90.0, 4);
		Round(FVector2D(Centre.X - Half + Corner, Bottom - Corner), Corner, 90.0, 180.0, 4);
		const int32 Around = Outline.Num();
		TArray<FVector2f> Points = Outline;
		Points.Append(Beyond);
		Points.Add(FVector2f(Centre));
		TArray<SlateIndex> Indices;
		for (int32 Index = 0; Index < Around; ++Index)
		{
			const int32 Next = (Index + 1) % Around;
			for (const int32 Point : {Points.Num() - 1, Index, Next, Index, Next, Around + Next, Index, Around + Next, Around + Index})
			{
				Indices.Add(static_cast<SlateIndex>(Point));
			}
		}
		TArray<FLinearColor> Colors;
		Colors.Init(PanelColor, Points.Num());
		for (int32 Index = Around; Index < 2 * Around; ++Index)
		{
			Colors[Index] = Fade(PanelColor, 0.0f);
		}
		Outline.Add(FVector2f(Outline[0]));
		Paint.Mesh(OnBack, MoveTemp(Points), MoveTemp(Colors), MoveTemp(Indices));
		Paint.Lines(OnFill, MoveTemp(Outline), PanelEdge, 1.0f);
		bMouseOverUi |= IsMouseIn(FVector2D(Centre.X - Half, Top), FVector2D(2.0 * Half, InstrumentsHigh)) || FVector2D::Distance(Mouse, Centre) < Cap;
	}

	PlanetSimNavball::FInput Input;
	Input.Centre = Centre;
	Input.Radius = static_cast<float>(BallRadius);
	Input.Attitude = Vessel.GetHull()->GetComponentQuat();
	Input.Nav = D.GetNavVectors(&Vessel);
	PlanetSimNavball::Draw(Paint, OnBall, Input);
	const FNavVectors& Nav = Input.Nav;

	// Where the nose points.
	{
		double Heading = 0.0, Pitch = 0.0;
		PlanetSimNavball::NoseAngles(Input, Heading, Pitch);
		const FVector2D Size(172.0, 24.0), At(Centre.X - 0.5 * Size.X, Centre.Y - 148.0);
		const double Line = At.Y + 12.0 + Drop(Fonts().Figure);
		Paint.Brush(OnTag, At, Size, PlateBrush());
		const int32 Degrees = FMath::RoundToInt32(Heading) % 360;
		Paint.Text(OnTagText, TEXT("HDG"), FVector2D(At.X + 12.0, Line), Fonts().Caption, Dim);
		Paint.Text(OnTagText, FString::Printf(TEXT("%03d\u00b0"), Degrees), FVector2D(At.X + 76.0, Line), Fonts().Figure, Ink, 1.0);
		Paint.Text(OnTagText, TEXT("PIT"), FVector2D(At.X + 96.0, Line), Fonts().Caption, Dim);
		const int32 Up = FMath::RoundToInt32(Pitch);
		Paint.Text(OnTagText, FString::Printf(TEXT("%s%02d\u00b0"), Up < 0 ? TEXT("\u2212") : TEXT("+"), FMath::Abs(Up)), FVector2D(At.X + 162.0, Line), Fonts().Figure, Ink, 1.0);
	}

	DrawGauge(Centre, -1.0, Vessel.GetThrottle(), TEXT("Thr"), Bottom - 12.0, Accent);
	const double Fuel = FuelLeft(Vessel);
	DrawGauge(Centre, 1.0, Fuel, TEXT("Fuel"), Bottom - 12.0, Fuel < 0.1 ? ImpactColor : Fade(Ink, 0.8f));

	// Speed (click to change what it is measured against) and altitude, with the climb and the ground beside them.
	const double Left = Centre.X - Half + Padding, LargeEnd = Left + 152.0, SmallEnd = Left + WingWide - 27.0;
	const TCHAR* ModeName = Nav.Mode == ENavSpeedMode::Surface ? TEXT("Surface speed") : Nav.Mode == ENavSpeedMode::Target ? TEXT("Target speed") : TEXT("Orbital speed");
	if (Button(FVector2D(Left, Top + 8.0), FVector2D(104.0, 21.0), ModeName, D.GetNavSpeedModeSetting() != ENavSpeedMode::Auto))
	{
		D.CycleNavSpeedMode();
	}
	// The largest figures that fit: distances between planets have many digits.
	auto Main = [&](const FString& Value, double Line) {
		FString Number, UnitName;
		SplitUnit(Value, Number, UnitName);
		const bool bFits = Paint.Width(Number, Fonts().Huge) <= LargeEnd - Left;
		Figure(Value, FVector2D(LargeEnd, Line), bFits ? Fonts().Huge : Fonts().Medium, FLinearColor::White, 1.0);
	};
	auto Beside = [&](const TCHAR* Label, const FString& Value, double LabelLine, double Line) {
		Caption(Label, FVector2D(SmallEnd + 27.0, LabelLine), 1.0);
		Figure(Value, FVector2D(SmallEnd, Line), Fonts().Medium, Ink, 1.0);
	};
	Main(FormatSpeed(Nav.Speed), Top + 61.0);
	const astro::StateVector State = D.GetActiveVesselState();
	const double Climb = astro::Dot(State.velocity, State.position) / FMath::Max(State.position.Length(), 1.0);
	FString ClimbText = FormatSpeed(Climb);
	if (ClimbText == TEXT("-0.0 m/s"))
	{
		ClimbText.RightChopInline(1);
	}
	Beside(TEXT("Vertical"), ClimbText, Top + 23.0, Top + 61.0);

	const double Altitude = D.GetActiveVesselAltitude(), Ground = D.GetActiveVesselSurfaceAltitude();
	Caption(TEXT("Altitude"), FVector2D(Left, Top + 84.0));
	Main(FormatDistance(Altitude), Top + 117.0);
	Beside(TEXT("Ground"), Ground < 20000.0 ? FormatDistance(Ground) : FString(TEXT("-")), Top + 84.0, Top + 117.0);

	// SAS: on or off, and what it holds; each direction above its opposite.
	const FVector2D Cell(94.0, 24.0);
	constexpr double GapX = 4.0, GapY = 5.0;
	const FVector2D Grid(Centre.X + BallHalf, Top + 0.5 * (InstrumentsHigh - 4.0 * Cell.Y - 3.0 * GapY));
	const FVector2D Wide(2.0 * Cell.X + GapX, Cell.Y);
	if (Vessel.GetAirplane())
	{
		DrawPlaneButtons(D, Vessel, Grid, Cell, GapX, GapY);
		return;
	}
	if (Button(Grid, Wide, Vessel.IsSasEnabled() ? TEXT("SAS on") : TEXT("SAS off"), Vessel.IsSasEnabled()))
	{
		Vessel.SetSasEnabled(!Vessel.IsSasEnabled());
	}
	KeyCap(PlanetSimKeys::Label(EPlanetSimKey::Sas), Grid + FVector2D(8.0, 0.5 * Cell.Y));
	struct FModeButton
	{
		ESasMode Mode;
		int32 Column, Row;
		bool bAvailable;
	};
	const FModeButton Modes[] = {
		{ESasMode::Stability, 2, 0, true},
		{ESasMode::Prograde, 0, 1, true}, {ESasMode::Retrograde, 0, 2, true},
		{ESasMode::Normal, 1, 1, true}, {ESasMode::AntiNormal, 1, 2, true},
		{ESasMode::RadialOut, 2, 1, true}, {ESasMode::RadialIn, 2, 2, true},
		{ESasMode::Maneuver, 0, 3, Nav.bHasManeuver}, {ESasMode::Target, 1, 3, Nav.bHasTarget}, {ESasMode::AntiTarget, 2, 3, Nav.bHasTarget},
	};
	for (const FModeButton& Each : Modes)
	{
		const FVector2D At = Grid + FVector2D(Each.Column * (Cell.X + GapX), Each.Row * (Cell.Y + GapY));
		const bool bOn = Vessel.IsSasEnabled() && Vessel.GetSasMode() == Each.Mode;
		if (Button(At, Cell, SasModeName(Each.Mode), bOn, Each.bAvailable, SasSign(Each.Mode)))
		{
			Vessel.StopAutopilot();
			Vessel.SetSasMode(Each.Mode);
		}
	}
}

void APlanetSimFlightHUD::DrawPlaneButtons(AUniverseDirector& D, AVessel& Vessel, const FVector2D& Grid, const FVector2D& Cell, double GapX, double GapY)
{
	FVesselAirplane& Plane = *Vessel.GetAirplane();
	auto At = [&](int32 Column, int32 Row) { return Grid + FVector2D(Column * (Cell.X + GapX), Row * (Cell.Y + GapY)); };
	if (Button(At(0, 0), FVector2D(2.0 * Cell.X + GapX, Cell.Y), Plane.HasAssist() ? TEXT("Stability help on") : TEXT("Stability help off"), Plane.HasAssist()))
	{
		Vessel.SetSasEnabled(!Vessel.IsSasEnabled());
	}
	KeyCap(PlanetSimKeys::Label(EPlanetSimKey::Sas), At(0, 0) + FVector2D(8.0, 0.5 * Cell.Y));
	static const TCHAR* const Views[] = {TEXT("From behind"), TEXT("Cockpit"), TEXT("Free view")};
	UOrbitCameraComponent* Camera = Vessel.GetCamera();
	if (Button(At(2, 0), Cell, Views[static_cast<int32>(Camera->GetView())], Camera->GetView() != EFlightView::Behind))
	{
		Camera->NextView();
	}
	if (Button(At(0, 1), Cell, TEXT("Flaps down"), false, Plane.GetFlaps() < FVesselAirplane::FlapStops))
	{
		Vessel.StepFlaps(1);
	}
	if (Button(At(0, 2), Cell, TEXT("Flaps up"), false, Plane.GetFlaps() > 0))
	{
		Vessel.StepFlaps(-1);
	}
	if (Button(At(1, 1), Cell, TEXT("Air brake"), Plane.IsAirBrakeOut()))
	{
		Vessel.ToggleAirBrake();
	}
	if (Button(At(1, 2), Cell, TEXT("Wheels"), Vessel.AreLegsDown(), !Plane.bGearBroken))
	{
		Vessel.ToggleLegs();
	}
	if (Button(At(2, 1), Cell, TEXT("Park. brake"), Plane.IsParkingBrakeOn()))
	{
		Vessel.ToggleParkingBrake();
	}
	// A fresh start, to try things again.
	using EStart = AUniverseDirector::EPlaneStart;
	if (Button(At(0, 3), Cell, TEXT("To runway"), false))
	{
		D.RestartPlane(EStart::Runway);
	}
	if (Button(At(1, 3), Cell, TEXT("In the air"), false))
	{
		D.RestartPlane(EStart::Air);
	}
	if (Button(At(2, 3), Cell, TEXT("To landing"), false))
	{
		D.RestartPlane(EStart::Approach);
	}
}

// --- Top right: planning maneuvers ---------------------------------------------------------

double APlanetSimFlightHUD::DrawPlanners(AUniverseDirector& D, AVessel& Vessel)
{
	using namespace FlightHUDPrivate;
	// (Under the frame rate, if that is shown in the corner.)
	const FVector2D At(ViewSize.X - Margin - SideWide, PlanetSimSettings::Get().bShowFrameRate ? 32.0 : Margin);
	if (Vessel.GetAirplane() && !D.IsMapActive())
	{
		return At.Y - Between;  // planes fly without
	}
	const FVector2D Size(SideWide, 108.0);
	const double X = At.X + Padding, Right = X + Inside;
	Panel(At, Size);
	Screen->Paint.Text(OnText, TEXT("PLAN A MANEUVER"), FVector2D(X, At.Y + 23.0), Fonts().Heading, Ink);

	// How low to pass at the other end.
	const FVector2D Step(24.0, 21.0);
	const double Plus = Right - Step.X, Minus = Plus - 78.0 - Step.X;
	Caption(TEXT("Periapsis"), FVector2D(Minus - 8.0, At.Y + 22.0), 1.0);
	if (Button(FVector2D(Minus, At.Y + 7.0), Step, TEXT("\u2212")))
	{
		PlanPeriapsisKm = FMath::Max(10.0, PlanPeriapsisKm - (PlanPeriapsisKm > 200.0 ? 50.0 : 10.0));
	}
	if (Button(FVector2D(Plus, At.Y + 7.0), Step, TEXT("+")))
	{
		PlanPeriapsisKm = FMath::Min(20000.0, PlanPeriapsisKm + (PlanPeriapsisKm >= 200.0 ? 50.0 : 10.0));
	}
	Figure(FString::Printf(TEXT("%.0f km"), PlanPeriapsisKm), FVector2D(Plus - 27.0, At.Y + 17.5 + Drop(Fonts().Figure)), Fonts().Figure, Ink, 1.0);

	struct FPlan
	{
		FString Name;
		int32 Kind;
	};
	const FPlan Plans[] = {{TEXT("Circularize Ap"), 0}, {TEXT("Circularize Pe"), 1}, {TEXT("Capture"), 4},
		{PlanetSim::BodyName(astro::BodyId::Moon) + TEXT(" transfer"), 2}, {PlanetSim::BodyName(astro::BodyId::Mars) + TEXT(" transfer"), 5}, {TEXT("Correct course"), 3}};
	const FVector2D Cell(110.0, 25.0);
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Plans); ++Index)
	{
		if (!Button(FVector2D(X + (Index % 3) * (Cell.X + 7.0), At.Y + 38.0 + (Index / 3) * (Cell.Y + 6.0)), Cell, Plans[Index].Name))
		{
			continue;
		}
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
	return At.Y + Size.Y;
}

void APlanetSimFlightHUD::DrawNodePanel(AUniverseDirector& D, AVessel& Vessel, double Top)
{
	using namespace FlightHUDPrivate;
	const TArray<astro::ManeuverNode>& Nodes = Vessel.GetManeuverNodes();
	if (!Nodes.IsValidIndex(SelectedNode))
	{
		return;
	}
	const double Ut = D.GetUniversalTime();
	const int32 Index = SelectedNode;
	const int32 Count = Nodes.Num();
	astro::ManeuverNode Node = Nodes[Index];
	const FVector2D At(ViewSize.X - Margin - SideWide, Top);
	const FVector2D Size(SideWide, 276.0);
	const double X = At.X + Padding, Right = X + Inside;
	Panel(At, Size);

	const FVector2D Step(24.0, 21.0);
	Screen->Paint.Text(OnText, FString::Printf(TEXT("MANEUVER %d OF %d"), Index + 1, Count), FVector2D(X, At.Y + 23.0), Fonts().Heading, Ink);
	if (Button(FVector2D(Right - 2.0 * Step.X - 4.0, At.Y + 7.0), Step, TEXT("\u2039"), false, Index > 0))
	{
		--SelectedNode;
	}
	if (Button(FVector2D(Right - Step.X, At.Y + 7.0), Step, TEXT("\u203a"), false, Index + 1 < Count))
	{
		++SelectedNode;
	}
	double Y = At.Y + 34.0;
	Divider(FVector2D(X, Y), Inside);

	astro::Vec3d Burn;
	const double DeltaV = D.GetNodeBurnVector(&Vessel, Index, Burn) ? Burn.Length() : Node.deltaV.Length();
	const double BurnTime = Vessel.EstimateBurnTime(DeltaV);
	const bool bEnough = FMath::IsFinite(BurnTime);
	Tile(TEXT("In"), Clock(Node.ut - Ut), FVector2D(X, Y + 18.0), Ink);
	Tile(TEXT("\u0394v"), FString::Printf(TEXT("%.1f m/s"), DeltaV), FVector2D(X + 130.0, Y + 18.0), Ink);
	if (bEnough)
	{
		Tile(TEXT("Burn"), FString::Printf(TEXT("%.0f s"), BurnTime), FVector2D(X + 248.0, Y + 18.0), Ink);
	}
	else
	{
		Caption(TEXT("Burn"), FVector2D(X + 248.0, Y + 18.0));
		Screen->Paint.Text(OnText, TEXT("not enough \u0394v"), FVector2D(X + 248.0, Y + 36.0), Fonts().Body, ImpactColor);
	}
	Y += 48.0;

	// The burn's parts and its time, with steps to change them by.
	bool bChanged = false;
	const double Period = D.GetActiveVesselOrbit().Period();
	const bool bOrbit = FMath::IsFinite(Period);
	const TCHAR* Names[] = {TEXT("Prograde"), TEXT("Normal"), TEXT("Radial"), TEXT("Time")};
	const EMarker Signs[] = {EMarker::Prograde, EMarker::Normal, EMarker::RadialOut};
	const double Steps[] = {-10.0, -1.0, -0.1, 0.1, 1.0, 10.0};
	const TCHAR* StepNames[] = {TEXT("\u221210"), TEXT("\u22121"), TEXT("\u22120.1"), TEXT("+0.1"), TEXT("+1"), TEXT("+10")};
	const double TimeSteps[] = {bOrbit ? -Period : -3600.0, -600.0, -60.0, 60.0, 600.0, bOrbit ? Period : 3600.0};
	const TCHAR* TimeNames[] = {bOrbit ? TEXT("\u2212orb") : TEXT("\u22121h"), TEXT("\u221210m"), TEXT("\u22121m"), TEXT("+1m"), TEXT("+10m"), bOrbit ? TEXT("+orb") : TEXT("+1h")};
	const FVector2D Cell(32.0, 22.0);
	const double StepsAt = Right - 6.0 * Cell.X - 5.0 * 3.0;
	for (int32 Axis = 0; Axis < 4; ++Axis)
	{
		const double Middle = Y + 0.5 * Cell.Y;
		if (Axis < 3)
		{
			const double Value = Axis == 0 ? Node.deltaV.x : Axis == 1 ? Node.deltaV.y : Node.deltaV.z;
			PlanetSimNavball::DrawMarker(Screen->Paint, OnMark, Signs[Axis], FVector2D(X + 6.0, Middle), 4.4f, PlanetSimNavball::MarkerColor(Signs[Axis]), 1.3f);
			Figure(FString::Printf(TEXT("%.1f"), Value), FVector2D(StepsAt - 9.0, Middle + Drop(Fonts().Figure)), Fonts().Figure, Ink, 1.0);
		}
		Screen->Paint.Text(OnText, Names[Axis], FVector2D(X + 18.0, Middle + Drop(Fonts().Button)), Fonts().Button, Dim);
		for (int32 Each = 0; Each < 6; ++Each)
		{
			if (Button(FVector2D(StepsAt + Each * (Cell.X + 3.0), Y), Cell, Axis < 3 ? StepNames[Each] : TimeNames[Each]))
			{
				if (Axis == 0) Node.deltaV.x += Steps[Each];
				else if (Axis == 1) Node.deltaV.y += Steps[Each];
				else if (Axis == 2) Node.deltaV.z += Steps[Each];
				else Node.ut = FMath::Max(Ut + 5.0, Node.ut + TimeSteps[Each]);
				bChanged = true;
			}
		}
		Y += Cell.Y + 4.0;
	}
	if (bChanged)
	{
		SelectedNode = Vessel.SetManeuverNode(Index, Node);
	}
	Y += 4.0;
	Divider(FVector2D(X, Y), Inside);
	Y += 6.0;

	// Where it leads.
	auto Row = [&](const TCHAR* Label, const FString& Value, const FLinearColor& Color) {
		Caption(Label, FVector2D(X, Y + 9.0 + Drop(Fonts().Caption)));
		Screen->Paint.Text(OnText, Screen->Paint.Fit(Value, Fonts().Body, Inside - 76.0), FVector2D(X + 76.0, Y + 9.0 + Drop(Fonts().Body)), Fonts().Body, Color);
	};
	for (const astro::TrajectoryPatch& Patch : D.GetActiveTrajectory())
	{
		if (Patch.startTime >= Node.ut && Patch.startTime <= Node.ut + 1e-3)
		{
			Row(TEXT("After"), FString::Printf(TEXT("%s   (%s)"), *OrbitSummary(Patch.orbit, Patch.body), *PlanetSim::BodyName(Patch.body)), PlannedColor);
			break;
		}
	}
	Y += 18.0;
	if (const TOptional<astro::Encounter> Encounter = D.GetActiveEncounter())
	{
		Row(TEXT("Encounter"), FString::Printf(TEXT("%s   Pe %s"), *PlanetSim::BodyName(Encounter->body), *FormatDistance(Encounter->periapsisAltitude)),
			Encounter->periapsisAltitude < 0.0 ? ImpactColor : OtherSoiColor);
	}
	Y += 24.0;

	const FVector2D Wide(110.0, 26.0);
	const FManeuverAutopilot* Flying = Vessel.GetManeuverAutopilot();
	const bool bFlying = Flying && !Flying->IsComplete();
	if (Button(FVector2D(X, Y), Wide, bFlying ? TEXT("Abort burn") : TEXT("Execute"), bFlying))
	{
		bFlying ? Vessel.StopAutopilot() : (void)D.ExecuteNextNode();
	}
	if (Button(FVector2D(X + Wide.X + 7.0, Y), Wide, TEXT("Warp to node"), D.GetWarpTarget() > 0.0))
	{
		D.WarpToNextNode();
	}
	if (Button(FVector2D(X + 2.0 * (Wide.X + 7.0), Y), Wide, TEXT("Delete")))
	{
		if (bFlying && Index == 0)
		{
			Vessel.StopAutopilot();
		}
		Vessel.RemoveManeuverNode(Index);
		SelectedNode = FMath::Max(0, Index - 1);
	}
}

// --- The rest: details and keys --------------------------------------------------------------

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
	constexpr double RowHigh = 18.0;
	const FVector2D Size(350.0, Lines.Num() * RowHigh + 34.0);
	// Beside the vessel's panel, under the clock where that is in the way.
	const FVector2D At(Margin + SideWide + Between, Margin + SideWide + Between + Size.X < 0.5 * ViewSize.X - 206.0 ? Margin : Margin + 100.0);
	Panel(At, Size);
	Caption(TEXT("Technical details"), At + FVector2D(Padding, 20.0));
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		Screen->Paint.Text(OnText, Lines[Index], At + FVector2D(Padding, 40.0 + Index * RowHigh), Fonts().Small, Ink);
	}
}

double APlanetSimFlightHUD::DrawHints(AUniverseDirector& D)
{
	using namespace FlightHUDPrivate;
	using K = EPlanetSimKey;
	auto Key = [](K Action) { return PlanetSimKeys::Label(Action); };
	// One-letter keys read better together.
	auto Keys = [&Key](std::initializer_list<K> Actions) {
		FString Joined;
		for (const K Action : Actions)
		{
			Joined += (Joined.IsEmpty() || (Key(Action).Len() == 1 && Joined.Len() < 4) ? TEXT("") : TEXT(" ")) + Key(Action);
		}
		return Joined;
	};
	struct FHint
	{
		FString Key, Does;
		double Width = 0.0;
	};
	TArray<FHint> Hints;
	if (D.IsMapActive())
	{
		Hints = {{TEXT("Right-drag"), TEXT("rotate")}, {TEXT("Wheel"), TEXT("zoom")}, {Key(K::MapFocus), TEXT("next body")}, {TEXT("Click an orbit"), TEXT("add a node")},
			{TEXT("Drag its handles"), TEXT("change the burn")}, {Key(K::DeleteNode), TEXT("delete the node")}, {Key(K::Map), TEXT("back to flight")}, {TEXT("Esc"), TEXT("menu")}};
	}
	else if (const AVessel* Flown = D.GetActiveVesselActor(); Flown && Flown->GetAirplane())
	{
		Hints = {{Keys({K::PitchDown, K::PitchUp}), TEXT("nose")}, {Keys({K::YawLeft, K::YawRight}), TEXT("roll")}, {Keys({K::RollLeft, K::RollRight}), TEXT("rudder")},
			{Key(K::ThrottleUp) + TEXT(" ") + Key(K::ThrottleDown), TEXT("throttle")}, {Key(K::ThrottleFull), TEXT("afterburner")}, {Key(K::ThrottleCut), TEXT("idle")},
			{Keys({K::FlapsDown, K::FlapsUp}), TEXT("flaps")}, {Key(K::Legs), TEXT("wheels")}, {Key(K::Stage), TEXT("wheel brakes")}, {Key(K::AirBrake), TEXT("air brake")},
			{Key(K::ParkingBrake), TEXT("parking brake")}, {Key(K::View), TEXT("view")}, {Key(K::Map), TEXT("map")}, {Key(K::QuickSave), TEXT("save")}, {Key(K::QuickLoad), TEXT("load")},
			{Key(K::HideUi), TEXT("hide this")}, {TEXT("Esc"), TEXT("menu")}};
	}
	else
	{
		Hints = {{Key(K::Map), TEXT("map")}, {Keys({K::PitchDown, K::YawLeft, K::PitchUp, K::YawRight}) + TEXT(" ") + Keys({K::RollLeft, K::RollRight}), TEXT("steer")},
			{Key(K::ThrottleUp) + TEXT(" ") + Key(K::ThrottleDown), TEXT("throttle")}, {Key(K::ThrottleFull), TEXT("full")}, {Key(K::ThrottleCut), TEXT("cut")},
			{Key(K::Stage), TEXT("stage")}, {Key(K::Sas), TEXT("SAS")}, {Key(K::WarpSlower) + TEXT(" ") + Key(K::WarpFaster) + TEXT(" ") + Key(K::WarpStop), TEXT("time warp")},
			{Key(K::PreviousVessel) + TEXT(" ") + Key(K::NextVessel), TEXT("vessel")}, {Key(K::QuickSave), TEXT("save")}, {Key(K::QuickLoad), TEXT("load")},
			{Key(K::AscentPilot), TEXT("ascent pilot")}, {Key(K::Hangar), TEXT("hangar")}, {Key(K::HideUi), TEXT("hide this")}, {TEXT("Esc"), TEXT("menu")}};
	}

	// In lines as wide as the screen allows, each in the middle.
	constexpr double LineHigh = 22.0, Space = 16.0;
	TArray<TArray<FHint>> Lines;
	double Used = 0.0;
	for (FHint& Hint : Hints)
	{
		Hint.Width = FMath::Max(17.0, Screen->Paint.Width(Hint.Key, Fonts().Key) + 10.0) + 5.0 + Screen->Paint.Width(Hint.Does, Fonts().Small);
		if (Lines.IsEmpty() || Used + Space + Hint.Width > ViewSize.X - 2.0 * Margin)
		{
			Lines.AddDefaulted();
			Used = -Space;
		}
		Used += Space + Hint.Width;
		Lines.Last().Add(Hint);
	}
	const double Top = ViewSize.Y - Lines.Num() * LineHigh - 4.0;
	Screen->Paint.Box(OnBack, FVector2D(0.0, Top), FVector2D(ViewSize.X, ViewSize.Y - Top), Fade(Night, 0.6f));
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		double Total = -Space;
		for (const FHint& Hint : Lines[Index])
		{
			Total += Space + Hint.Width;
		}
		double X = FMath::RoundToDouble(0.5 * (ViewSize.X - Total));
		const double Middle = Top + 2.0 + (Index + 0.5) * LineHigh;
		for (const FHint& Hint : Lines[Index])
		{
			const double CapWide = KeyCap(Hint.Key, FVector2D(X, Middle));
			Screen->Paint.Text(OnText, Hint.Does, FVector2D(X + CapWide + 5.0, Middle + Drop(Fonts().Small)), Fonts().Small, Dim);
			X += Hint.Width + Space;
		}
	}
	return Top;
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
	if (!bProjectionValid || !FSceneView::ProjectWorldToScreen(World, ViewRect, ViewProjection, OutScreen))
	{
		return false;
	}
	OutScreen /= UnitPixels;
	return true;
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

void APlanetSimFlightHUD::MapText(const FString& Label, const FVector2D& At, const FLinearColor& Color, double Share)
{
	Screen->Paint.Text(FlightHUDPrivate::OnMapTexts, Label, At, FlightHUDPrivate::Fonts().Map, Color, Share);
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
	// The pieces that aren't behind a body.
	TArray<FVector2f> Points;
	auto Finish = [&]() {
		Screen->Paint.Lines(FlightHUDPrivate::OnMap, MoveTemp(Points), Color, Thickness);
		Points.Reset();
	};
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		const double Nu = Nu0 + Span * Index / Segments;
		const FVector World = PatchPointToWorld(D, Body, Orbit.StateAtTrueAnomaly(Nu).position, ReferenceTime);
		FVector2D Spot;
		if (!Project(World, Spot) || IsOccluded(World))
		{
			Finish();
			continue;
		}
		Points.Add(FVector2f(Spot));
		if (bCollectSamples)
		{
			const std::optional<double> Time = Orbit.NextTimeAtTrueAnomaly(Nu, Start);
			if (Time && *Time <= End)
			{
				OrbitSamples.Add({Spot, *Time});
			}
		}
	}
	Finish();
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
		FVector2D Spot;
		if (Project(Centre, Spot))
		{
			MapText(PlanetSim::BodyName(Body), Spot + FVector2D(0.0, 5.0), Ink, 0.5);
		}
	}
	// The Moon's orbit, faint.
	if (FrameBody == astro::BodyId::Earth)
	{
		const astro::Orbit MoonOrbit = astro::BodyOrbit(astro::BodyId::Moon, Ut);
		DrawConic(D, MoonOrbit, astro::BodyId::Earth, Ut, Ut + MoonOrbit.Period(), Ut, Fade(Ink, 0.28f), 1.0f, false);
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
		const double Span = Orbit.IsElliptic() ? Orbit.Period() : astro::kSecondsPerDay;
		DrawConic(D, Orbit, Body, Ut, Ut + Span, Ut, Fade(Ink, 0.38f), 1.0f, false);
		FVector2D Spot;
		const FVector World = PatchPointToWorld(D, Body, State.position, Ut);
		if (Project(World, Spot) && !IsOccluded(World))
		{
			Screen->Paint.Circle(OnMapMarks, Spot, 4.0f, Ink, 1.5f);
			MapText(Other->GetVesselName(), Spot + FVector2D(9.0, 5.0), Fade(Ink, 0.8f));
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
		DrawConic(D, Patch.orbit, Patch.body, Patch.startTime, Patch.endTime, Reference, Color, 2.0f, true);
		const double Radius = astro::GetBody(Patch.body).meanRadius;

		auto Marker = [&](double Time, const FString& Label, const FLinearColor& MarkerColor) {
			const FVector World = PatchPointToWorld(D, Patch.body, Patch.orbit.PositionAt(Time), Reference);
			FVector2D Spot;
			if (Project(World, Spot) && !IsOccluded(World))
			{
				Screen->Paint.Spot(OnMapMarks, Spot, 4.0f, MarkerColor);
				MapText(Label, Spot + FVector2D(8.0, -5.0), MarkerColor);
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
			FVector2D Spot, Edge;
			if (Project(Centre, Spot) && Project(Centre + CameraRight * Radius * PlanetSim::UnrealUnitsPerMeter, Edge))
			{
				const float Round = FMath::Max(3.0f, static_cast<float>((Edge - Spot).Size()));
				Screen->Paint.Circle(OnMapMarks, Spot, Round, Fade(OtherSoiColor, 0.6f), 1.0f);
				MapText(FString::Printf(TEXT("%s at encounter"), *PlanetSim::BodyName(Patch.body)), Spot + FVector2D(0.0, Round + 16.0), Fade(OtherSoiColor, 0.85f), 0.5);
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
			FVector2D Spot;
			if (!Project(World, Spot))
			{
				break;
			}
			NodeScreens[NodeIndex] = Spot;
			const bool bSelected = NodeIndex == SelectedNode;
			const double R = bSelected ? 9.0 : 7.0;
			const FLinearColor Blue = PlanetSimNavball::MarkerColor(EMarker::Maneuver);
			Screen->Paint.Lines(OnMapMarks, {FVector2f(Spot + FVector2D(0.0, -R)), FVector2f(Spot + FVector2D(R, 0.0)), FVector2f(Spot + FVector2D(0.0, R)),
				FVector2f(Spot + FVector2D(-R, 0.0)), FVector2f(Spot + FVector2D(0.0, -R))}, Blue, 2.0f);
			// Beside it, or over the handles round it.
			MapText(FString::Printf(TEXT("Node %d   %.1f m/s"), NodeIndex + 1, Nodes[NodeIndex].deltaV.Length()), Spot + (bSelected ? FVector2D(0.0, -66.0) : FVector2D(14.0, 18.0)), Blue,
				bSelected ? 0.5 : 0.0);
			if (!bSelected)
			{
				break;
			}
			const astro::ManeuverAxes Axes = astro::ManeuverFrame(State);
			const astro::Vec3d Directions[3] = {Axes.prograde, Axes.normal, Axes.radial};
			const EMarker Signs[3][2] = {{EMarker::Prograde, EMarker::Retrograde}, {EMarker::Normal, EMarker::AntiNormal}, {EMarker::RadialOut, EMarker::RadialIn}};
			const double Length = FVector::Dist(CameraLocation, World) * 0.05;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const FVector Direction = D.BciDirectionToWorld(Directions[Axis]);
				FVector2D Tip;
				FVector2D ScreenDirection = Project(World + Direction * Length, Tip) ? (Tip - Spot) : FVector2D::ZeroVector;
				if (ScreenDirection.Size() < 2.0)
				{
					const double Angle = UE_DOUBLE_PI * (0.25 + 0.6 * Axis);
					ScreenDirection = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
				}
				ScreenDirection.Normalize();
				for (const double Sign : {1.0, -1.0})
				{
					const FVector2D HandleScreen = Spot + ScreenDirection * Sign * 48.0;
					const bool bDragging = DragHandle == Handles.Num();
					const EMarker Kind = Signs[Axis][Sign > 0.0 ? 0 : 1];
					Screen->Paint.Line(OnMap, Spot + ScreenDirection * Sign * 13.0, HandleScreen - ScreenDirection * Sign * 8.0, Fade(PlanetSimNavball::MarkerColor(Kind), 0.5f), 1.0f);
					PlanetSimNavball::DrawMarker(Screen->Paint, OnMapMarks, Kind, HandleScreen, bDragging ? 8.0f : 6.0f, PlanetSimNavball::MarkerColor(Kind), 1.8f);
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
			if (FVector2D::Distance(Mouse, Handles[Index].Screen) < 11.0)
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
		const double Pull = FVector2D::DotProduct(Mouse - DragOrigin, Handle.Direction) / 30.0;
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
		constexpr double R = 7.0;
		Screen->Paint.Lines(OnMapMarks, {FVector2f(VesselScreen + FVector2D(0.0, -R)), FVector2f(VesselScreen + FVector2D(R, 0.7 * R)), FVector2f(VesselScreen + FVector2D(-R, 0.7 * R)),
			FVector2f(VesselScreen + FVector2D(0.0, -R))}, VesselColor, 2.0f);
	}
	if (PlanetSimKeys::Pressed(PlayerOwner, EPlanetSimKey::DeleteNode) && Nodes.IsValidIndex(SelectedNode))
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
		if (FVector2D::Distance(Mouse, NodeScreens[Index]) < 12.0)
		{
			SelectedNode = Index;
			bClickUsed = true;
			return;
		}
	}
	// Add a node at the nearest point of the orbit.
	const double Ut = D.GetUniversalTime();
	const FOrbitSample* Best = nullptr;
	double BestDistance = 14.0;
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
