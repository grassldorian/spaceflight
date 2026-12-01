#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include "MainMenuHUD.generated.h"

class AUniverseDirector;

// The main menu and Space Center hub, drawn over the live scene at the launch
// site (the camera slowly circles the rocket on the pad). Choices: fly the rocket
// on the pad, open the hangar, continue from the quicksave, start a Mars mission
// (parked in orbit for the next window) or a Moon landing, quit. Esc in flight
// comes back here.
UCLASS()
class PLANETSIM_API AMainMenuHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	// Swaps the player's HUD between the menu and the flight UI.
	static void OpenMenu(APlayerController* Controller);
	static void OpenFlight(APlayerController* Controller);

private:
	bool Button(const FVector2D& Position, const FVector2D& Size, const FString& Label, const FString& Hint);

	TWeakObjectPtr<AUniverseDirector> Director;
	FVector2D Mouse = FVector2D::ZeroVector;
	bool bClick = false;
	float S = 1.0f;
	FString Hover;
};
