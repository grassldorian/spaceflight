#include "UI/MainMenuHUD.h"

#include "Engine/Canvas.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Kismet/KismetSystemLibrary.h"

#include "Astro/Time.h"
#include "Flight/OrbitCameraComponent.h"
#include "Flight/PlanetSimGameMode.h"
#include "Flight/QualitySettings.h"
#include "UI/FlightHUD.h"
#include "UI/HudDraw.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

void AMainMenuHUD::OpenMenu(APlayerController* Controller)
{
	if (Controller)
	{
		Controller->ClientSetHUD(AMainMenuHUD::StaticClass());
	}
}

void AMainMenuHUD::OpenFlight(APlayerController* Controller)
{
	if (Controller)
	{
		Controller->ClientSetHUD(APlanetSimFlightHUD::StaticClass());
	}
}

bool AMainMenuHUD::Button(const FVector2D& Position, const FVector2D& Size, const FString& Label, const FString& Hint)
{
	using namespace PlanetSimHud;
	const bool bHover = Mouse.X >= Position.X && Mouse.Y >= Position.Y && Mouse.X < Position.X + Size.X && Mouse.Y < Position.Y + Size.Y;
	if (bHover)
	{
		Hover = Hint;
	}
	FillRect(Canvas, Position, Size, bHover ? FLinearColor(0.16f, 0.36f, 0.72f, 0.92f) : FLinearColor(0.08f, 0.09f, 0.12f, 0.82f));
	OutlineRect(Canvas, Position, Size, FLinearColor(0.45f, 0.52f, 0.65f, 0.7f));
	const float Scale = 1.15f * S;
	Text(Canvas, Label, FVector2D(Position.X + 18.0f * S, Position.Y + (Size.Y - TextSize(Canvas, Label, Scale).Y) * 0.5f), FLinearColor::White, Scale);
	return bHover && bClick;
}

void AMainMenuHUD::DrawHUD()
{
	Super::DrawHUD();
	using namespace PlanetSimHud;
	if (!Director.IsValid())
	{
		for (TActorIterator<AUniverseDirector> It(GetWorld()); It; ++It)
		{
			Director = *It;
			break;
		}
	}
	AUniverseDirector* D = Director.Get();
	if (!Canvas || !PlayerOwner || !D)
	{
		return;
	}
	S = FMath::Max(0.75f, Canvas->ClipY / 1080.0f);
	float MouseX = 0.0f, MouseY = 0.0f;
	if (PlayerOwner->GetMousePosition(MouseX, MouseY))
	{
		Mouse = FVector2D(MouseX, MouseY);
	}
	bClick = PlayerOwner->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	Hover.Reset();

	// The camera circles slowly around the active vessel: the hub's view of the pad.
	if (AVessel* Vessel = D->GetActiveVesselActor())
	{
		if (UOrbitCameraComponent* Camera = Vessel->GetCamera())
		{
			Camera->AddYawPitch(3.0f * GetWorld()->DeltaRealTimeSeconds, 0.0f);
		}
	}

	// Panel on the left.
	const FVector2D PanelPos(60.0f * S, 90.0f * S);
	const FVector2D PanelSize(520.0f * S, Canvas->ClipY - 180.0f * S);
	FillRect(Canvas, PanelPos, PanelSize, FLinearColor(0.02f, 0.025f, 0.04f, 0.62f));
	Text(Canvas, TEXT("PlanetSim"), PanelPos + FVector2D(32.0f * S, 28.0f * S), FLinearColor::White, 1.6f * S, 0.0f, true);
	Text(Canvas, TEXT("The real Solar System at 1:1"), PanelPos + FVector2D(34.0f * S, 92.0f * S), FLinearColor(0.7f, 0.78f, 0.9f), 1.0f * S);
	const astro::CalendarDate Date = astro::CalendarFromSecondsSinceJ2000(D->GetUniversalTime());
	Text(Canvas, FString::Printf(TEXT("Space Center, %04d-%02d-%02d %02d:%02d UTC"), Date.year, Date.month, Date.day, Date.hour, Date.minute),
		PanelPos + FVector2D(34.0f * S, 122.0f * S), FLinearColor(0.6f, 0.65f, 0.72f), 0.95f * S);

	const FVector2D Size(PanelSize.X - 64.0f * S, 58.0f * S);
	float Y = PanelPos.Y + 180.0f * S;
	const float Step = 72.0f * S;
	APlayerController* Controller = PlayerOwner;
	const FString Craft = D->LaunchCraftName;

	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, FString::Printf(TEXT("Fly  (%s)"), *Craft),
			TEXT("Take the controls: the rocket on the pad, or the flight you left.")))
	{
		OpenFlight(Controller);
		return;
	}
	Y += Step;
	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, TEXT("Hangar"), TEXT("Build or edit a rocket from parts, then launch it.")))
	{
		APlanetSimGameMode::TravelToHangar(this, Craft);
		return;
	}
	Y += Step;
	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, TEXT("Engine Lab"), TEXT("Design a rocket engine, fire it on the test stand, and fly it.")))
	{
		APlanetSimGameMode::TravelToEngineLab(this);
		return;
	}
	Y += Step;
	const bool bHaveSave = IFileManager::Get().FileExists(*AUniverseDirector::GetSavePath(TEXT("quicksave")));
	if (bHaveSave && Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, TEXT("Continue"), TEXT("Load the quicksave (F5 saves in flight).")))
	{
		D->LoadGame(TEXT("quicksave"));
		OpenFlight(Controller);
		return;
	}
	Y += bHaveSave ? Step : 0.0f;
	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, TEXT("Mission: land on Mars"),
			TEXT("A Mars lander on a transfer stage, parked in low orbit for the December 2026 window. Open the map (M) and plan the transfer.")))
	{
		D->LaunchCraftName = TEXT("MarsLander");
		D->RelaunchCraft();
		D->PlaceActiveVesselInParkingOrbitFor(astro::BodyId::Mars, 300e3);
		OpenFlight(Controller);
		return;
	}
	Y += Step;
	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, TEXT("Mission: land on the Moon"),
			TEXT("A lander hovering 1.5 km above the Apollo 12 site. Stage to light the engine.")))
	{
		D->LaunchCraftName = TEXT("Lander");
		D->RelaunchCraft();
		D->PlaceActiveVesselAboveSurface(astro::BodyId::Moon, -3.0128, -23.4219, 1500.0);
		OpenFlight(Controller);
		return;
	}
	Y += Step;
	const int32 Quality = PlanetSimQuality::GetLevel();
	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, FString::Printf(TEXT("Graphics: %s"), PlanetSimQuality::LevelName(Quality)),
			TEXT("Low, Medium (60 fps on a GTX 1060), High (heat haze, finer plumes) or Epic. Click to change.")))
	{
		PlanetSimQuality::SetLevel((Quality + 1) % 4);
	}
	Y += Step;
	if (Button(FVector2D(PanelPos.X + 32.0f * S, Y), Size, TEXT("Quit"), TEXT("Leave the game.")))
	{
		UKismetSystemLibrary::QuitGame(this, Controller, EQuitPreference::Quit, false);
		return;
	}
	Y += Step + 10.0f * S;
	if (!Hover.IsEmpty())
	{
		Text(Canvas, Hover, FVector2D(PanelPos.X + 34.0f * S, Y), FLinearColor(0.75f, 0.8f, 0.88f), 0.9f * S);
	}
	Text(Canvas, TEXT("Esc in flight returns here."), FVector2D(PanelPos.X + 34.0f * S, PanelPos.Y + PanelSize.Y - 40.0f * S),
		FLinearColor(0.5f, 0.55f, 0.62f), 0.85f * S);
}
