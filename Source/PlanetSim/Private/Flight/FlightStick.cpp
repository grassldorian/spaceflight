#include "Flight/FlightStick.h"

#include "Flight/GameSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include "PlanetSim.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

// Unreal's own input sees gamepads and, with a plugin, "raw" devices that each have to be set up by
// hand with their numbers. DirectInput knows which axis is the stick, the twist and the lever.

namespace FlightStickPrivate
{
	using PlanetSimStick::FReading;

	constexpr float SearchSeconds = 3.0f, PollSeconds = 0.006f;

#if PLATFORM_WINDOWS
	class FStickReader : public FRunnable
	{
	public:
		FStickReader() { Thread = FRunnableThread::Create(this, TEXT("FlightStick"), 128 * 1024, TPri_AboveNormal); }

		virtual ~FStickReader() override
		{
			if (Thread)
			{
				Thread->Kill(true);
				delete Thread;
			}
		}

		virtual void Stop() override { bStop = true; }

		FReading Read() const
		{
			FScopeLock Lock(&Guard);
			return Shown;
		}

		TArray<FString> Devices()
		{
			bCount = true;
			FScopeLock Lock(&Guard);
			return Names;
		}

		void Want(const FString& Name)
		{
			FScopeLock Lock(&Guard);
			Wanted = Name;
		}

		virtual uint32 Run() override
		{
			// DirectInput wants a window of ours; a hidden one keeps it apart from the game's.
			const HINSTANCE Instance = GetModuleHandleW(nullptr);
			Window = CreateWindowExW(0, L"STATIC", L"PlanetSim flight stick", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, Instance, nullptr);
			if (!Window || FAILED(DirectInput8Create(Instance, DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void**>(&Input), nullptr)))
			{
				UE_LOG(LogPlanetSim, Warning, TEXT("Flight sticks can't be read: no DirectInput."));
				return 1;
			}
			double NextSearch = 0.0;
			while (!bStop)
			{
				MSG Message;
				while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
				{
					DispatchMessageW(&Message);
				}
				const double Now = FPlatformTime::Seconds();
				FString Name;
				{
					FScopeLock Lock(&Guard);
					Name = Wanted;
				}
				if (Device && Name != Chosen)
				{
					Release();
					NextSearch = 0.0;
				}
				if ((!Device || bCount) && Now >= NextSearch)
				{
					bCount = false;
					Search(Name);
					NextSearch = Now + SearchSeconds;
				}
				if (Device)
				{
					Poll(Now);
				}
				FPlatformProcess::Sleep(Device ? PollSeconds : 0.05f);
			}
			Release();
			Input->Release();
			DestroyWindow(Window);
			return 0;
		}

	private:
		struct FFound
		{
			GUID Id;
			FString Name;
			uint8 Type = 0;
			uint16 Vendor = 0, Product = 0;
			int32 Score = -1;
		};
		struct FAxes
		{
			int32 Count = 0;
			bool bX = false, bY = false, bZ = false, bTwist = false, bSlider = false, bHat = false;
			LPDIRECTINPUTDEVICE8W Ranged = nullptr;  // set: gives each axis its range
		};

		static ::BOOL CALLBACK OnDevice(const DIDEVICEINSTANCEW* Instance, void* Out)
		{
			FFound Found;
			Found.Id = Instance->guidInstance;
			Found.Name = FString(Instance->tszInstanceName).TrimStartAndEnd();
			Found.Type = LOBYTE(LOWORD(Instance->dwDevType));
			Found.Vendor = LOWORD(Instance->guidProduct.Data1);
			Found.Product = HIWORD(Instance->guidProduct.Data1);
			static_cast<TArray<FFound>*>(Out)->Add(Found);
			return DIENUM_CONTINUE;
		}

		static ::BOOL CALLBACK OnObject(const DIDEVICEOBJECTINSTANCEW* Object, void* Out)
		{
			FAxes& Axes = *static_cast<FAxes*>(Out);
			if (Object->dwType & DIDFT_AXIS)
			{
				++Axes.Count;
				Axes.bX |= Object->guidType == GUID_XAxis;
				Axes.bY |= Object->guidType == GUID_YAxis;
				Axes.bZ |= Object->guidType == GUID_ZAxis;
				Axes.bTwist |= Object->guidType == GUID_RzAxis;
				Axes.bSlider |= Object->guidType == GUID_Slider;
				if (Axes.Ranged)
				{
					DIPROPRANGE Range;
					Range.diph.dwSize = sizeof(DIPROPRANGE);
					Range.diph.dwHeaderSize = sizeof(DIPROPHEADER);
					Range.diph.dwHow = DIPH_BYID;
					Range.diph.dwObj = Object->dwType;
					Range.lMin = -10000;
					Range.lMax = 10000;
					Axes.Ranged->SetProperty(DIPROP_RANGE, &Range.diph);
				}
			}
			Axes.bHat |= (Object->dwType & DIDFT_POV) != 0;
			return DIENUM_CONTINUE;
		}

		void Search(const FString& Name)
		{
			TArray<FFound> Found;
			Input->EnumDevices(DI8DEVCLASS_GAMECTRL, &OnDevice, &Found, DIEDFL_ATTACHEDONLY);
			{
				FScopeLock Lock(&Guard);
				Names.Reset();
				for (const FFound& Each : Found)
				{
					Names.AddUnique(Each.Name);
				}
			}
			if (Device)
			{
				return;  // only counted
			}
			const FFound* Best = nullptr;
			for (FFound& Each : Found)
			{
				LPDIRECTINPUTDEVICE8W Candidate = nullptr;
				if ((!Name.IsEmpty() && Each.Name != Name) || FAILED(Input->CreateDevice(Each.Id, &Candidate, nullptr)))
				{
					continue;
				}
				FAxes Axes;
				Candidate->EnumObjects(&OnObject, &Axes, DIDFT_AXIS | DIDFT_POV);
				Candidate->Release();
				Each.Score = !Axes.bX || !Axes.bY ? -1 : !Name.IsEmpty() ? 1
					: PlanetSimStick::Suits(Each.Type, Each.Vendor, Each.Product, Axes.Count, Axes.bTwist, Axes.bSlider || Axes.bZ, Axes.bHat, Each.Name);
				if (Each.Score >= 0 && (!Best || Each.Score > Best->Score))
				{
					Best = &Each;
				}
			}
			if (Best)
			{
				Open(*Best, Name);
			}
		}

		void Open(const FFound& Found, const FString& Name)
		{
			if (FAILED(Input->CreateDevice(Found.Id, &Device, nullptr)))
			{
				Device = nullptr;
				return;
			}
			Has = FAxes();
			Has.Ranged = Device;
			if (FAILED(Device->SetDataFormat(&c_dfDIJoystick2)) || FAILED(Device->SetCooperativeLevel(Window, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE)))
			{
				Release();
				return;
			}
			Device->EnumObjects(&OnObject, &Has, DIDFT_AXIS | DIDFT_POV);
			Chosen = Name;
			DeviceName = Found.Name;
			LastGood = FPlatformTime::Seconds();
			bHeard = false;
			UE_LOG(LogPlanetSim, Log, TEXT("Flight stick: %s (%04X:%04X), %d axes%s%s%s"), *Found.Name, Found.Vendor, Found.Product, Has.Count, Has.bTwist ? TEXT(", twist") : TEXT(""),
				Has.bSlider || Has.bZ ? TEXT(", lever") : TEXT(""), Has.bHat ? TEXT(", hat") : TEXT(""));
		}

		void Poll(double Now)
		{
			DIJOYSTATE2 State;
			if (FAILED(Device->Poll()) || FAILED(Device->GetDeviceState(sizeof(State), &State)))
			{
				Device->Acquire();
				if (Now - LastGood > 1.0)
				{
					UE_LOG(LogPlanetSim, Log, TEXT("Flight stick gone: %s"), *DeviceName);
					Release();
				}
				return;
			}
			LastGood = Now;
			auto Share = [](LONG Value) { return FMath::Clamp(static_cast<float>(Value) / 10000.0f, -1.0f, 1.0f); };
			FReading Reading;
			Reading.bConnected = true;
			Reading.Name = DeviceName;
			Reading.Right = Share(State.lX);
			Reading.Back = Share(State.lY);
			Reading.Twist = Has.bTwist ? Share(State.lRz) : 0.0f;
			// Some sticks say nothing until they are touched, and then DirectInput has every axis in its middle:
			// where the lever really stands is not known before that.
			bHeard |= State.lX != 0 || State.lY != 0 || State.lZ != 0 || State.lRz != 0 || State.rglSlider[0] != 0;
			Reading.Throttle = !bHeard ? -1.0f : Has.bSlider ? 0.5f - 0.5f * Share(State.rglSlider[0]) : Has.bZ ? 0.5f - 0.5f * Share(State.lZ) : -1.0f;
			Reading.Hat = Has.bHat && LOWORD(State.rgdwPOV[0]) != 0xFFFF ? static_cast<int32>(State.rgdwPOV[0] / 100) : -1;
			for (int32 Button = 0; Button < 32; ++Button)
			{
				Reading.Buttons |= (State.rgbButtons[Button] & 0x80) ? 1u << Button : 0u;
			}
			FScopeLock Lock(&Guard);
			Shown = Reading;
		}

		void Release()
		{
			if (Device)
			{
				Device->Unacquire();
				Device->Release();
				Device = nullptr;
			}
			FScopeLock Lock(&Guard);
			Shown = FReading();
		}

		std::atomic<bool> bStop{false}, bCount{false};
		mutable FCriticalSection Guard;
		FReading Shown;
		TArray<FString> Names;
		FString Wanted;
		// The thread's own.
		HWND Window = nullptr;
		LPDIRECTINPUT8W Input = nullptr;
		LPDIRECTINPUTDEVICE8W Device = nullptr;
		FAxes Has;
		FString Chosen, DeviceName;
		double LastGood = 0.0;
		bool bHeard = false;
		FRunnableThread* Thread = nullptr;  // last: it runs as soon as it is made
	};

	FStickReader* Reader()
	{
		static TUniquePtr<FStickReader> It;
		static bool bTried = false;
		if (!bTried && FApp::CanEverRender() && !IsRunningCommandlet() && !FApp::IsUnattended())
		{
			bTried = true;
			It = MakeUnique<FStickReader>();
			FCoreDelegates::OnPreExit.AddLambda([]() { It.Reset(); });
		}
		return It.Get();
	}
#endif

	TOptional<FReading>& Pretended()
	{
		static TOptional<FReading> It;
		return It;
	}

	FAutoConsoleCommand StickCommand(TEXT("PsStick"), TEXT("A made-up flight stick: right back twist (-1..1) throttle (0..1) [buttons, a bit each] [hat, degrees]. Nothing: the real one."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
			if (Args.Num() < 4)
			{
				PlanetSimStick::Pretend({});
				return;
			}
			FReading Reading;
			Reading.bConnected = true;
			Reading.Name = TEXT("Made-up stick");
			Reading.Right = FMath::Clamp(FCString::Atof(*Args[0]), -1.0f, 1.0f);
			Reading.Back = FMath::Clamp(FCString::Atof(*Args[1]), -1.0f, 1.0f);
			Reading.Twist = FMath::Clamp(FCString::Atof(*Args[2]), -1.0f, 1.0f);
			Reading.Throttle = FMath::Clamp(FCString::Atof(*Args[3]), 0.0f, 1.0f);
			Reading.Buttons = Args.Num() > 4 ? static_cast<uint32>(FCString::Atoi(*Args[4])) : 0;
			Reading.Hat = Args.Num() > 5 ? FCString::Atoi(*Args[5]) : -1;
			PlanetSimStick::Pretend(Reading);
		}));
}

PlanetSimStick::FReading PlanetSimStick::Read()
{
	if (FlightStickPrivate::Pretended())
	{
		return *FlightStickPrivate::Pretended();
	}
#if PLATFORM_WINDOWS
	if (PlanetSimSettings::Get().bStick)
	{
		if (FlightStickPrivate::FStickReader* Reader = FlightStickPrivate::Reader())
		{
			Reader->Want(PlanetSimSettings::Get().StickDevice);
			return Reader->Read();
		}
	}
#endif
	return FReading();
}

TArray<FString> PlanetSimStick::Devices()
{
#if PLATFORM_WINDOWS
	if (FlightStickPrivate::FStickReader* Reader = FlightStickPrivate::Reader())
	{
		return Reader->Devices();
	}
#endif
	return {};
}

void PlanetSimStick::Pretend(const TOptional<FReading>& Reading)
{
	FlightStickPrivate::Pretended() = Reading;
}

float PlanetSimStick::Shape(float Value, float DeadZone, float Curve)
{
	// (The last hundredth is given away: some sticks never quite reach their end.)
	const float Size = FMath::Clamp((FMath::Abs(Value) - DeadZone) / FMath::Max(0.99f - DeadZone, 0.1f), 0.0f, 1.0f);
	return FMath::Sign(Value) * FMath::Lerp(Size, Size * Size * Size, FMath::Clamp(Curve, 0.0f, 1.0f));
}

FVector PlanetSimStick::Steering(const FReading& Reading, const FPlanetSimSettings& S)
{
	if (!Reading.bConnected)
	{
		return FVector::ZeroVector;
	}
	// A twist is hard to keep still: it gets twice the dead zone.
	return FVector(Shape(Reading.Back, S.StickDeadZone, S.StickCurve) * (S.bStickInvertPitch ? -1.0 : 1.0), Shape(Reading.Right, S.StickDeadZone, S.StickCurve),
		S.bStickTwist ? Shape(Reading.Twist, 2.0f * S.StickDeadZone + 0.02f, S.StickCurve) : 0.0f);
}

float PlanetSimStick::Throttle(const FReading& Reading, const FPlanetSimSettings& S)
{
	if (!Reading.bConnected || Reading.Throttle < 0.0f)
	{
		return -1.0f;
	}
	const float Lever = S.bStickInvertThrottle ? 1.0f - Reading.Throttle : Reading.Throttle;
	return FMath::Clamp((Lever - 0.015f) / 0.97f, 0.0f, 1.0f);
}

const TCHAR* PlanetSimStick::ActionName(EStickAction Action)
{
	static const TCHAR* const Names[] = {TEXT("Nothing"), TEXT("Wheel brakes"), TEXT("Air brake"), TEXT("Flaps down"), TEXT("Flaps up"), TEXT("Wheels, landing legs"), TEXT("Camera"),
		TEXT("Parking brake"), TEXT("Stability help, SAS"), TEXT("Next stage"), TEXT("Map")};
	static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EStickAction::Count));
	return Names[FMath::Clamp(static_cast<int32>(Action), 0, static_cast<int32>(EStickAction::Count) - 1)];
}

int32 PlanetSimStick::Suits(uint8 Type, uint16 Vendor, uint16 Product, int32 Axes, bool bTwist, bool bLever, bool bHat, const FString& Name)
{
	constexpr uint8 Joystick = 0x14, Driving = 0x16, Flight = 0x17;  // DI8DEVTYPE_*
	// Makers of sticks: Thrustmaster, VKB, Virpil, CH, Saitek, Winwing. Windows takes some of theirs for other things.
	const bool bMaker = Vendor == 0x044F || Vendor == 0x231D || Vendor == 0x3344 || Vendor == 0x068E || Vendor == 0x06A3 || Vendor == 0x4098;
	const bool bKeyboard = Vendor == 0x8089 && Product == 0x0009;  // calls itself a game controller
	const bool bPad = Vendor == 0x054C || Vendor == 0x045E || Name.Contains(TEXT("gamepad")) || Name.Contains(TEXT("xbox")) || Name.Contains(TEXT("wheel")) || Name.Contains(TEXT("pedal"));
	if ((Type != Joystick && Type != Flight && (!bMaker || Type == Driving)) || bKeyboard || bPad || Axes < 2)
	{
		return -1;
	}
	return (Type == Flight ? 10 : 0) + (bTwist ? 4 : 0) + (bLever ? 4 : 0) + (bHat ? 2 : 0) + FMath::Min(Axes, 6) + (Vendor == 0x044F ? 5 : 0);  // (Thrustmaster)
}
