#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class SGameMenu;
class SWidget;
class UGameUiSubsystem;

// What SGameMenu shows beside its entries. Pages are 1260 wide and as high as the space they get.
namespace PlanetSimPages
{
	constexpr float Width = 1260.0f;

	TSharedRef<SWidget> Launch(UGameUiSubsystem& Ui, SGameMenu& Menu);
	TSharedRef<SWidget> Missions(UGameUiSubsystem& Ui, SGameMenu& Menu);
	TSharedRef<SWidget> Flights(UGameUiSubsystem& Ui, SGameMenu& Menu);
	TSharedRef<SWidget> Save(UGameUiSubsystem& Ui, SGameMenu& Menu);
	// Tab: 0 graphics, 1 display, 2 sound, 3 controls.
	TSharedRef<SWidget> Settings(UGameUiSubsystem& Ui, SGameMenu& Menu, int32 Tab);
	TSharedRef<SWidget> Credits();
}
