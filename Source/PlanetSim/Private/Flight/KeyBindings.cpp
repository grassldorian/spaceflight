#include "Flight/KeyBindings.h"

#include "GameFramework/PlayerController.h"
#include "Misc/ConfigCacheIni.h"

namespace KeyBindingsPrivate
{
	const TCHAR* Section = TEXT("PlanetSim.Keys");

	const PlanetSimKeys::FAction& Entry(int32 Index)
	{
		static const PlanetSimKeys::FAction Actions[] = {
			{TEXT("PitchDown"), TEXT("Pitch down"), TEXT("Steering"), EKeys::W},
			{TEXT("PitchUp"), TEXT("Pitch up"), TEXT("Steering"), EKeys::S},
			{TEXT("YawLeft"), TEXT("Yaw left"), TEXT("Steering"), EKeys::A},
			{TEXT("YawRight"), TEXT("Yaw right"), TEXT("Steering"), EKeys::D},
			{TEXT("RollLeft"), TEXT("Roll left"), TEXT("Steering"), EKeys::Q},
			{TEXT("RollRight"), TEXT("Roll right"), TEXT("Steering"), EKeys::E},
			{TEXT("ThrottleUp"), TEXT("Throttle up"), TEXT("Engines"), EKeys::LeftShift},
			{TEXT("ThrottleDown"), TEXT("Throttle down"), TEXT("Engines"), EKeys::LeftControl},
			{TEXT("ThrottleFull"), TEXT("Full throttle"), TEXT("Engines"), EKeys::Z},
			{TEXT("ThrottleCut"), TEXT("Cut throttle"), TEXT("Engines"), EKeys::X},
			{TEXT("Stage"), TEXT("Next stage (starts the engines)"), TEXT("Engines"), EKeys::SpaceBar},
			{TEXT("Sas"), TEXT("Hold attitude (SAS)"), TEXT("Vessel"), EKeys::T},
			{TEXT("Legs"), TEXT("Landing legs, wheels"), TEXT("Vessel"), EKeys::G},
			{TEXT("AscentPilot"), TEXT("Ascent autopilot"), TEXT("Vessel"), EKeys::F8},
			{TEXT("FlapsDown"), TEXT("Flaps down"), TEXT("Plane"), EKeys::F},
			{TEXT("FlapsUp"), TEXT("Flaps up"), TEXT("Plane"), EKeys::V},
			{TEXT("AirBrake"), TEXT("Air brake"), TEXT("Plane"), EKeys::B},
			{TEXT("ParkingBrake"), TEXT("Parking brake"), TEXT("Plane"), EKeys::P},
			{TEXT("WarpFaster"), TEXT("Faster time"), TEXT("Time and map"), EKeys::Period},
			{TEXT("WarpSlower"), TEXT("Slower time"), TEXT("Time and map"), EKeys::Comma},
			{TEXT("WarpStop"), TEXT("Normal time"), TEXT("Time and map"), EKeys::Slash},
			{TEXT("Map"), TEXT("Map"), TEXT("Time and map"), EKeys::M},
			{TEXT("MapFocus"), TEXT("Map: next body"), TEXT("Time and map"), EKeys::Tab},
			{TEXT("DeleteNode"), TEXT("Map: delete the maneuver"), TEXT("Time and map"), EKeys::Delete},
			{TEXT("PreviousVessel"), TEXT("Previous vessel"), TEXT("Flights"), EKeys::LeftBracket},
			{TEXT("NextVessel"), TEXT("Next vessel"), TEXT("Flights"), EKeys::RightBracket},
			{TEXT("QuickSave"), TEXT("Quicksave"), TEXT("Flights"), EKeys::F5},
			{TEXT("QuickLoad"), TEXT("Quickload"), TEXT("Flights"), EKeys::F9},
			{TEXT("Relaunch"), TEXT("Back to the pad"), TEXT("Flights"), EKeys::R},
			{TEXT("Hangar"), TEXT("Hangar"), TEXT("Flights"), EKeys::H},
			{TEXT("ToOrbit"), TEXT("Cheat: into low orbit"), TEXT("Flights"), EKeys::F6},
			{TEXT("ToMoon"), TEXT("Cheat: on the way to the Moon"), TEXT("Flights"), EKeys::F7},
			{TEXT("View"), TEXT("Camera: behind the craft, or round it"), TEXT("View"), EKeys::C},
			{TEXT("HideUi"), TEXT("Hide the instruments"), TEXT("View"), EKeys::F1},
			{TEXT("Details"), TEXT("Technical details"), TEXT("View"), EKeys::F3},
		};
		static_assert(UE_ARRAY_COUNT(Actions) == PlanetSimKeys::Count);
		return Actions[FMath::Clamp(Index, 0, PlanetSimKeys::Count - 1)];
	}

	struct FKeyTable
	{
		FKey Keys[PlanetSimKeys::Count];

		FKeyTable()
		{
			for (int32 Index = 0; Index < PlanetSimKeys::Count; ++Index)
			{
				Keys[Index] = Entry(Index).Default;
				FString Saved;
				if (GConfig && GConfig->GetString(Section, Entry(Index).Id, Saved, GGameUserSettingsIni) && FKey(*Saved).IsValid())
				{
					Keys[Index] = FKey(*Saved);
				}
			}
		}

		void Save() const
		{
			if (!GConfig)
			{
				return;
			}
			for (int32 Index = 0; Index < PlanetSimKeys::Count; ++Index)
			{
				// Only what was changed is written: new defaults still reach everyone else.
				if (Keys[Index] == Entry(Index).Default)
				{
					GConfig->RemoveKey(Section, Entry(Index).Id, GGameUserSettingsIni);
				}
				else
				{
					GConfig->SetString(Section, Entry(Index).Id, *Keys[Index].GetFName().ToString(), GGameUserSettingsIni);
				}
			}
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	};

	FKeyTable& Table()
	{
		static FKeyTable Keys;
		return Keys;
	}
}

const PlanetSimKeys::FAction& PlanetSimKeys::Action(EPlanetSimKey Key)
{
	return KeyBindingsPrivate::Entry(static_cast<int32>(Key));
}

FKey PlanetSimKeys::Get(EPlanetSimKey Key)
{
	return KeyBindingsPrivate::Table().Keys[FMath::Clamp(static_cast<int32>(Key), 0, Count - 1)];
}

bool PlanetSimKeys::CanUse(const FKey& Key)
{
	return Key.IsValid() && !Key.IsMouseButton() && !Key.IsAxis1D() && !Key.IsTouch() && !Key.IsGesture() && Key != EKeys::Escape && Key != EKeys::F10 &&
		Key != EKeys::Tilde && Key != EKeys::Enter;
}

EPlanetSimKey PlanetSimKeys::Set(EPlanetSimKey Key, const FKey& To)
{
	FKey* Keys = KeyBindingsPrivate::Table().Keys;
	const int32 Mine = static_cast<int32>(Key);
	EPlanetSimKey Other = EPlanetSimKey::Count;
	if (Mine >= Count || !CanUse(To) || Keys[Mine] == To)
	{
		return Other;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Index != Mine && Keys[Index] == To)
		{
			Keys[Index] = Keys[Mine];
			Other = static_cast<EPlanetSimKey>(Index);
			break;
		}
	}
	Keys[Mine] = To;
	KeyBindingsPrivate::Table().Save();
	return Other;
}

void PlanetSimKeys::Reset()
{
	for (int32 Index = 0; Index < Count; ++Index)
	{
		KeyBindingsPrivate::Table().Keys[Index] = KeyBindingsPrivate::Entry(Index).Default;
	}
	KeyBindingsPrivate::Table().Save();
}

bool PlanetSimKeys::IsChanged()
{
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (KeyBindingsPrivate::Table().Keys[Index] != KeyBindingsPrivate::Entry(Index).Default)
		{
			return true;
		}
	}
	return false;
}

FString PlanetSimKeys::KeyLabel(const FKey& Key)
{
	if (Key == EKeys::LeftShift || Key == EKeys::RightShift)
	{
		return Key == EKeys::LeftShift ? TEXT("Shift") : TEXT("Right Shift");
	}
	if (Key == EKeys::LeftControl || Key == EKeys::RightControl)
	{
		return Key == EKeys::LeftControl ? TEXT("Ctrl") : TEXT("Right Ctrl");
	}
	if (Key == EKeys::SpaceBar)
	{
		return TEXT("Space");
	}
	if (Key == EKeys::Delete)
	{
		return TEXT("Del");
	}
	return Key.IsValid() ? Key.GetDisplayName(false).ToString() : TEXT("None");
}

FString PlanetSimKeys::Label(EPlanetSimKey Key)
{
	return KeyLabel(Get(Key));
}

bool PlanetSimKeys::Pressed(const APlayerController* Controller, EPlanetSimKey Key)
{
	return Controller && Controller->WasInputKeyJustPressed(Get(Key));
}

bool PlanetSimKeys::Down(const APlayerController* Controller, EPlanetSimKey Key)
{
	return Controller && Controller->IsInputKeyDown(Get(Key));
}
