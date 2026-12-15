#pragma once

#include "CoreMinimal.h"

class AUniverseDirector;

// A flight in Saved/Saves, as the menu lists it.
struct FSavedFlight
{
	FString Name;       // the file's, without .json
	FString Title;      // "Quicksave", "Autosave" or the name
	FString Craft;
	FString Situation;  // "In orbit around Earth, 200 x 210 km"
	FString Date;       // in the game
	FDateTime SavedAt;  // local time
	int32 Vessels = 0;
	double Ut = 0.0;
};

namespace PlanetSimSaves
{
	const TCHAR* const Quicksave = TEXT("quicksave");
	const TCHAR* const Autosave = TEXT("autosave");

	// Newest first. Files that are no saves are left out.
	PLANETSIM_API TArray<FSavedFlight> List();
	PLANETSIM_API bool Read(const FString& Name, FSavedFlight& Out);
	PLANETSIM_API bool Delete(const FString& Name);
	PLANETSIM_API FString PicturePath(const FString& Name);
	// What a player typed, as a file name; empty if nothing usable is left.
	PLANETSIM_API FString CleanName(const FString& Typed);
	// Where the active vessel is and what it does, in a few words.
	PLANETSIM_API FString DescribeSituation(const AUniverseDirector& Director);
	// "3 minutes ago", "yesterday"...
	PLANETSIM_API FString Ago(const FDateTime& When, const FDateTime& Now);
}
