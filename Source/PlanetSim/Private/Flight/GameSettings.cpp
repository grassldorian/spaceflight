#include "Flight/GameSettings.h"

#include "Engine/UserInterfaceSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

namespace GameSettingsPrivate
{
	const TCHAR* Section = TEXT("PlanetSim.Game");

	// Calls Do(name, value, lowest, highest) for every setting.
	template <typename TSettings, typename TNumber, typename TFlag>
	void Each(TSettings& S, TNumber&& Number, TFlag&& Flag)
	{
		Number(TEXT("MasterVolume"), S.MasterVolume, 0.0f, 1.0f);
		Number(TEXT("EngineVolume"), S.EngineVolume, 0.0f, 1.0f);
		Number(TEXT("AirVolume"), S.AirVolume, 0.0f, 1.0f);
		Number(TEXT("InterfaceVolume"), S.InterfaceVolume, 0.0f, 1.0f);
		Number(TEXT("MouseSpeed"), S.MouseSpeed, 0.2f, 3.0f);
		Number(TEXT("FieldOfView"), S.FieldOfView, 50.0f, 110.0f);
		Number(TEXT("CockpitMotion"), S.CockpitMotion, 0.0f, 1.5f);
		Number(TEXT("InterfaceScale"), S.InterfaceScale, 0.75f, 1.5f);
		Flag(TEXT("InvertMouse"), S.bInvertMouse);
		Flag(TEXT("Autosave"), S.bAutosave);
		Flag(TEXT("ShowFrameRate"), S.bShowFrameRate);
		Flag(TEXT("Stick"), S.bStick);
		Number(TEXT("StickDeadZone"), S.StickDeadZone, 0.0f, 0.3f);
		Number(TEXT("StickCurve"), S.StickCurve, 0.0f, 1.0f);
		Flag(TEXT("StickInvertPitch"), S.bStickInvertPitch);
		Flag(TEXT("StickInvertThrottle"), S.bStickInvertThrottle);
		Flag(TEXT("StickTwist"), S.bStickTwist);
	}

	FPlanetSimSettings Clean(FPlanetSimSettings S)
	{
		Each(S, [](const TCHAR*, float& Value, float Low, float High) { Value = FMath::IsFinite(Value) ? FMath::Clamp(Value, Low, High) : High; }, [](const TCHAR*, bool&) {});
		S.MenuScene = FMath::Clamp(S.MenuScene, 0, 4);
		for (uint8& Button : S.StickButtons)
		{
			Button = Button < static_cast<uint8>(EStickAction::Count) ? Button : 0;
		}
		return S;
	}

	FPlanetSimSettings Read()
	{
		FPlanetSimSettings S;
		if (GConfig)
		{
			Each(S, [](const TCHAR* Name, float& Value, float, float) { GConfig->GetFloat(Section, Name, Value, GGameUserSettingsIni); },
				[](const TCHAR* Name, bool& Value) { GConfig->GetBool(Section, Name, Value, GGameUserSettingsIni); });
			GConfig->GetInt(Section, TEXT("MenuScene"), S.MenuScene, GGameUserSettingsIni);
			GConfig->GetString(Section, TEXT("StickDevice"), S.StickDevice, GGameUserSettingsIni);
			for (int32 Index = 0; Index < PlanetSimStick::ButtonCount; ++Index)
			{
				int32 Action = S.StickButtons[Index];
				GConfig->GetInt(Section, *FString::Printf(TEXT("StickButton%d"), Index + 1), Action, GGameUserSettingsIni);
				S.StickButtons[Index] = static_cast<uint8>(FMath::Clamp(Action, 0, 255));
			}
		}
		return Clean(S);
	}

	FPlanetSimSettings& Current()
	{
		static FPlanetSimSettings Settings = PlanetSimSettings::IsScreenshotRun() ? FPlanetSimSettings() : Read();
		return Settings;
	}
}

const FPlanetSimSettings& PlanetSimSettings::Get()
{
	return GameSettingsPrivate::Current();
}

void PlanetSimSettings::Set(const FPlanetSimSettings& Settings)
{
	using namespace GameSettingsPrivate;
	Current() = Clean(Settings);
	if (GConfig && !IsScreenshotRun())
	{
		Each(Current(), [](const TCHAR* Name, float& Value, float, float) { GConfig->SetFloat(Section, Name, Value, GGameUserSettingsIni); },
			[](const TCHAR* Name, bool& Value) { GConfig->SetBool(Section, Name, Value, GGameUserSettingsIni); });
		GConfig->SetInt(Section, TEXT("MenuScene"), Current().MenuScene, GGameUserSettingsIni);
		GConfig->SetString(Section, TEXT("StickDevice"), *Current().StickDevice, GGameUserSettingsIni);
		for (int32 Index = 0; Index < PlanetSimStick::ButtonCount; ++Index)
		{
			GConfig->SetInt(Section, *FString::Printf(TEXT("StickButton%d"), Index + 1), Current().StickButtons[Index], GGameUserSettingsIni);
		}
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	Apply();
}

void PlanetSimSettings::Reload()
{
	GameSettingsPrivate::Current() = GameSettingsPrivate::Read();
}

void PlanetSimSettings::Apply()
{
	if (GIsEditor || !FApp::CanEverRender())
	{
		return;  // the editor's own panels would grow too
	}
	GetMutableDefault<UUserInterfaceSettings>()->ApplicationScale = Get().InterfaceScale;
	if (IsScreenshotRun())
	{
		// Frame times are measured: nothing may hold them back.
		for (const TCHAR* Name : {TEXT("r.VSync"), TEXT("t.MaxFPS")})
		{
			if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
			{
				Variable->Set(0, ECVF_SetByCode);
			}
		}
	}
}

float PlanetSimSettings::Volume(ESound Sound)
{
	const FPlanetSimSettings& S = Get();
	return S.MasterVolume * (Sound == ESound::Engine ? S.EngineVolume : Sound == ESound::Air ? S.AirVolume : S.InterfaceVolume);
}

bool PlanetSimSettings::IsScreenshotRun()
{
	static const bool bShot = [] {
		FString Path;
		return FParse::Value(FCommandLine::Get(), TEXT("PsScreenshot="), Path);
	}();
	return bShot;
}
