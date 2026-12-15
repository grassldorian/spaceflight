#include "UI/GameUiSubsystem.h"

#include "Brushes/SlateImageBrush.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SViewport.h"

#include "Flight/GameSettings.h"
#include "Flight/Missions.h"
#include "Flight/PlanetSimGameMode.h"
#include "Flight/SavedFlights.h"
#include "FX/ProceduralSound.h"
#include "PlanetSim.h"
#include "UI/SGameMenu.h"
#include "UI/SLoadingCover.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/VesselData.h"

namespace GameUiPrivate
{
	TWeakObjectPtr<UGameUiSubsystem> Active;

	constexpr int32 MenuLayer = 50;  // the scenes' panels are at 10
	constexpr int32 CoverLayer = 100;
	constexpr double OutSeconds = 0.35;
	constexpr double LongestWait = 14.0;   // for ground and clouds
	constexpr double StillSeconds = 0.35;  // at full speed again before the cover goes: exposure and clouds settle
	constexpr double InSeconds = 0.9;
	constexpr float SlowRate = 0.01f;      // of time, while the ground is being built

	// In the editor, in tests and for pictures scenes change at once.
	bool HasCovers()
	{
		return !GIsEditor && FApp::CanEverRender() && !PlanetSimSettings::IsScreenshotRun() && FSlateApplication::IsInitialized();
	}

	// Dev aid, to try the menus without hands: -PsPlay="3 key Down|3.5 key Enter|9 shot launch|12 PsMenu none".
	// Seconds since the game started, then key <name>, type <text>, click <x> <y> (pixels), shot <name> (Saved/Shots/play_<name>.png,
	// with the interface) or a console command. It goes on across scenes.
	class FScript
	{
	public:
		FScript()
		{
			FString Line;
			TArray<FString> Steps;
			if (FParse::Value(FCommandLine::Get(), TEXT("PsPlay="), Line, false))
			{
				Line.TrimQuotes().ParseIntoArray(Steps, TEXT("|"));
			}
			for (const FString& Step : Steps)
			{
				FString When, What;
				if (Step.TrimStartAndEnd().Split(TEXT(" "), &When, &What))
				{
					List.Add({FCString::Atod(*When), What.TrimStartAndEnd()});
				}
			}
		}
		void Tick(double Delta, UWorld* World)
		{
			Seconds += Delta;
			if (Delta > 0.2 && !List.IsEmpty())
			{
				UE_LOG(LogPlanetSim, Display, TEXT("Script, %.1f s: a frame took %.2f s"), Seconds, Delta);
			}
			while (!List.IsEmpty() && Seconds >= List[0].Key)
			{
				const FString What = List[0].Value;
				List.RemoveAt(0);
				UE_LOG(LogPlanetSim, Display, TEXT("Script, %.1f s: %s"), Seconds, *What);
				Do(What, World);
			}
		}

	private:
		static void Do(const FString& What, UWorld* World)
		{
			FString Verb, Rest;
			if (!What.Split(TEXT(" "), &Verb, &Rest))
			{
				Verb = What;
			}
			FSlateApplication& Slate = FSlateApplication::Get();
			if (Verb == TEXT("key"))
			{
				const FKey Key(*Rest);
				const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
				Slate.ProcessKeyDownEvent(Event);
				Slate.ProcessKeyUpEvent(Event);
			}
			else if (Verb == TEXT("type"))
			{
				for (const TCHAR Letter : Rest)
				{
					Slate.ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false));
				}
			}
			else if (Verb == TEXT("click"))
			{
				FString X, Y;
				const TSharedPtr<SViewport> View = GEngine->GameViewport ? GEngine->GameViewport->GetGameViewportWidget() : nullptr;
				if (View && Rest.Split(TEXT(" "), &X, &Y))
				{
					const FVector2D At = FVector2D(View->GetCachedGeometry().GetAbsolutePosition()) + FVector2D(FCString::Atod(*X), FCString::Atod(*Y));
					const FModifierKeysState None;
					Slate.ProcessMouseMoveEvent(FPointerEvent(0, FSlateApplication::CursorPointerIndex, At, At - FVector2D(3.0, 0.0), TSet<FKey>(), EKeys::Invalid, 0.0f, None));
					Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>({EKeys::LeftMouseButton}), EKeys::LeftMouseButton, 0.0f, None));
					Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, None));
				}
			}
			else if (Verb == TEXT("shot"))
			{
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Shots") / (TEXT("play_") + Rest + TEXT(".png"))), true, false);
			}
			else if (APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr)
			{
				Controller->ConsoleCommand(What);
			}
		}

		TArray<TPair<double, FString>> List;
		double Seconds = 0.0;
	};
}

void UGameUiSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	GameUiPrivate::Active = this;
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UGameUiSubsystem::Tick));
}

void UGameUiSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	UGameViewportClient::OnScreenshotCaptured().Remove(PictureHandle);
	DropCover();
	ShowFrameRate(false);
	if (Menu && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Menu.ToSharedRef());
	}
	Menu.Reset();
	if (Audio)
	{
		Audio->Stop();
	}
	if (GameUiPrivate::Active == this)
	{
		GameUiPrivate::Active.Reset();
	}
	Super::Deinitialize();
}

UGameUiSubsystem* UGameUiSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UGameUiSubsystem>() : nullptr;
}

UGameUiSubsystem* UGameUiSubsystem::GetActive()
{
	return GameUiPrivate::Active.Get();
}

AUniverseDirector* UGameUiSubsystem::GetUniverse() const
{
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AUniverseDirector> It(World); It; ++It)
		{
			return *It;
		}
	}
	return nullptr;
}

// --- The menu ---------------------------------------------------------------------------

bool UGameUiSubsystem::WantsMenu(const APlayerController* Controller)
{
	return Controller && (Controller->WasInputKeyJustPressed(EKeys::Escape) || Controller->WasInputKeyJustPressed(EKeys::F10));
}

void UGameUiSubsystem::AddMenu(const TSharedRef<SGameMenu>& InMenu)
{
	Menu = InMenu;
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(InMenu, GameUiPrivate::MenuLayer);
	}
}

void UGameUiSubsystem::OpenMain()
{
	if (!Menu)
	{
		AddMenu(SNew(SGameMenu).Ui(this).InGame(false));
	}
}

void UGameUiSubsystem::OpenPause()
{
	UWorld* World = GetWorld();
	if (Menu || IsCovered() || Place == EGamePlace::Menu || !World)
	{
		return;
	}
	if (!UGameplayStatics::IsGamePaused(World))
	{
		bPaused = UGameplayStatics::SetGamePaused(World, true);
	}
	ShowHud(false);
	AddMenu(SNew(SGameMenu).Ui(this).InGame(true));
}

void UGameUiSubsystem::Close()
{
	if (!Menu)
	{
		return;
	}
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Menu.ToSharedRef());
	}
	Menu.Reset();
	if (bPaused && GetWorld())
	{
		UGameplayStatics::SetGamePaused(GetWorld(), false);
	}
	bPaused = false;
	ShowHud(true);
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UGameUiSubsystem::ShowHud(bool bShow)
{
	const APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (Controller && Controller->MyHUD)
	{
		Controller->MyHUD->bShowHUD = bShow;
	}
}

void UGameUiSubsystem::ShowFrameRate(bool bShow)
{
	UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
	if (!Viewport || bShow == RateText.IsValid())
	{
		return;
	}
	if (bShow)
	{
		RateText = SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0.0f, 8.0f, 12.0f, 0.0f).Visibility(EVisibility::HitTestInvisible)
		[
			PlanetSimUi::Text([this]() { return FString::Printf(TEXT("%.0f"), FrameRate); }, PlanetSimUi::EFace::Figures, 13.0f, PlanetSimUi::Fade(PlanetSimUi::Ink, 0.8f))
		];
		Viewport->AddViewportWidgetContent(RateText.ToSharedRef(), GameUiPrivate::MenuLayer + 10);
	}
	else
	{
		Viewport->RemoveViewportWidgetContent(RateText.ToSharedRef());
		RateText.Reset();
	}
}

// --- Changing the scene -----------------------------------------------------------------

void UGameUiSubsystem::OpenScene(const FString& Options)
{
	Close();
	AfterPicture = nullptr;
	SlowScene(false);
	UGameplayStatics::OpenLevel(this, FName(TEXT("/Engine/Maps/Entry")), true, Options);
}

void UGameUiSubsystem::Travel(const FGameTrip& Trip)
{
	if (!GameUiPrivate::HasCovers())
	{
		OpenScene(Trip.Options);
		return;
	}
	if (Phase == EPhase::Out || Phase == EPhase::Loading)
	{
		return;  // on the way already
	}
	NextOptions = Trip.Options;
	ShowCover(Trip);
	SetPhase(EPhase::Out);
	HoldInput(true);
}

void UGameUiSubsystem::Quit()
{
	if (!GameUiPrivate::HasCovers())
	{
		UKismetSystemLibrary::QuitGame(this, GetWorld()->GetFirstPlayerController(), EQuitPreference::Quit, false);
		return;
	}
	bQuitting = true;
	Travel(FGameTrip());
}

void UGameUiSubsystem::ShowCover(const FGameTrip& Trip)
{
	DropCover();
	Cover = SNew(SLoadingCover).Title(Trip.Title).Line(Trip.Line).Picture(Trip.Picture.IsEmpty() ? nullptr : Picture(Trip.Picture));
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->AddViewportWidgetContent(Cover.ToSharedRef(), GameUiPrivate::CoverLayer);
	}
}

void UGameUiSubsystem::ShowCoverForPicture(const FGameTrip& Trip)
{
	ShowCover(Trip);
	Cover->SetShown(1.0f);
	Cover->SetProgress(0.6f);
}

void UGameUiSubsystem::DropCover()
{
	if (Cover && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Cover.ToSharedRef());
	}
	Cover.Reset();
}

void UGameUiSubsystem::SetPhase(EPhase InPhase)
{
	Phase = InPhase;
	PhaseTime = 0.0;
	PhaseFrames = 0;
}

void UGameUiSubsystem::SceneStarted(EGamePlace InPlace)
{
	Place = InPlace;
	if (!GameUiPrivate::HasCovers())
	{
		return;
	}
	if (!Cover)
	{
		ShowCover(FGameTrip());  // the game has just started
	}
	Cover->SetShown(1.0f);
	Cover->SetProgress(0.5f);
	SetPhase(EPhase::Settling);
	HoldInput(true);
	SlowScene(true);
}

bool UGameUiSubsystem::Tick(float Delta)
{
	const double Step = FMath::Min<double>(FApp::GetDeltaTime(), 0.1);
	const double Now = FPlatformTime::Seconds();
	// (In a screenshot run too: there the player's settings and saves are left alone.)
	if (GameUiPrivate::HasCovers() || (!GIsEditor && PlanetSimSettings::IsScreenshotRun() && FSlateApplication::IsInitialized()))
	{
		static GameUiPrivate::FScript Script;
		Script.Tick(FApp::GetDeltaTime(), GetWorld());
	}
	++RateFrames;
	if (Now - RateSince > 0.5)
	{
		FrameRate = static_cast<float>(RateFrames / (Now - RateSince));
		RateFrames = 0;
		RateSince = Now;
		ShowFrameRate(PlanetSimSettings::Get().bShowFrameRate);
	}
	if (PictureHandle.IsValid() && FPlatformTime::Seconds() - PictureAsked > 2.0)
	{
		// The screenshot never came.
		UGameViewportClient::OnScreenshotCaptured().Remove(PictureHandle);
		PictureHandle.Reset();
		ShowHud(bHudWasShown);
	}
	if (AfterPicture && !PictureHandle.IsValid())
	{
		const TFunction<void()> Then = MoveTemp(AfterPicture);
		AfterPicture = nullptr;
		Then();
	}
	if (Phase == EPhase::None || !Cover)
	{
		return true;
	}
	PhaseTime += Step;
	++PhaseFrames;
	switch (Phase)
	{
	case EPhase::Out:
		Cover->SetShown(FMath::SmoothStep(0.0f, 1.0f, static_cast<float>(PhaseTime / GameUiPrivate::OutSeconds)));
		Cover->SetProgress(0.1f);
		if (PhaseTime > GameUiPrivate::OutSeconds + 0.06 && PhaseFrames > 3)
		{
			SetPhase(EPhase::Loading);
			Cover->SetProgress(0.35f);
			if (bQuitting)
			{
				FPlatformMisc::RequestExit(false);
				break;
			}
			OpenScene(NextOptions);
		}
		break;
	case EPhase::Loading:
		break;
	case EPhase::Settling:
		Cover->SetProgress(static_cast<float>(0.5 + 0.4 * (1.0 - FMath::Exp(-0.5 * PhaseTime))));
		if ((PhaseTime > 0.5 && PhaseFrames > 15 && IsSceneReady()) || PhaseTime > GameUiPrivate::LongestWait)
		{
			UE_LOG(LogPlanetSim, Log, TEXT("The scene was ready after %.1f s"), PhaseTime);
			SlowScene(false);
			const APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
			if (Controller && Controller->PlayerCameraManager)
			{
				Controller->PlayerCameraManager->SetGameCameraCutThisFrame();
			}
			Cover->SetProgress(1.0f);
			SetPhase(EPhase::In);
		}
		break;
	case EPhase::In:
		Cover->SetShown(1.0f - FMath::SmoothStep(0.0f, 1.0f, static_cast<float>((PhaseTime - GameUiPrivate::StillSeconds) / GameUiPrivate::InSeconds)));
		if (PhaseTime > 0.6 * GameUiPrivate::InSeconds + GameUiPrivate::StillSeconds)
		{
			HoldInput(false);
		}
		if (PhaseTime > GameUiPrivate::InSeconds + GameUiPrivate::StillSeconds)
		{
			SetPhase(EPhase::None);
			DropCover();
		}
		break;
	default:
		break;
	}
	return true;
}

bool UGameUiSubsystem::IsSceneReady() const
{
	const AUniverseDirector* Director = GetUniverse();
	return !Director || Director->IsSceneReady();
}

void UGameUiSubsystem::SlowScene(bool bSlow)
{
	// Nothing falls or flies on while it can't be seen. (Paused, the ground wouldn't be built.)
	UWorld* World = GetWorld();
	const AUniverseDirector* Director = GetUniverse();
	if (World && Director && bSlow != bSlowed && Director->GetWarpIndex() == 0)
	{
		UGameplayStatics::SetGlobalTimeDilation(World, bSlow ? GameUiPrivate::SlowRate : 1.0f);
	}
	bSlowed = bSlow && Director;
}

void UGameUiSubsystem::HoldInput(bool bHold)
{
	if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		Viewport->SetIgnoreInput(bHold);
	}
}

void UGameUiSubsystem::Launch(const FString& Craft, const FString& Time)
{
	FGameTrip Trip;
	Trip.Options = FString::Printf(TEXT("mode=flight?craft=%s"), *Craft) + (Time.IsEmpty() ? FString() : TEXT("?time=") + Time);
	Trip.Title = PlanetSimUi::CraftTitle(Craft);
	Trip.Line = TEXT("To the launch pad");
	Trip.Picture = TEXT("pad.jpg");
	Travel(Trip);
}

void UGameUiSubsystem::StartMission(const FString& Id)
{
	if (const FMission* Mission = PlanetSimMissions::Find(Id))
	{
		FGameTrip Trip;
		Trip.Options = FString::Printf(TEXT("mode=flight?craft=%s?mission=%s"), Mission->Craft, Mission->Id);
		Trip.Title = Mission->Title;
		Trip.Line = Mission->Place;
		Trip.Picture = Mission->Picture;
		Travel(Trip);
	}
}

void UGameUiSubsystem::LoadFlight(const FString& SaveName)
{
	FSavedFlight Flight;
	if (!PlanetSimSaves::Read(SaveName, Flight))
	{
		return;
	}
	PendingSave = SaveName;  // a name may hold spaces, which a URL can't
	FGameTrip Trip;
	Trip.Options = FString::Printf(TEXT("mode=flight?craft=%s"), *Flight.Craft);
	Trip.Title = Flight.Craft.IsEmpty() ? Flight.Title : PlanetSimUi::CraftTitle(Flight.Craft);
	Trip.Line = Flight.Situation;
	Trip.Picture = PlanetSimSaves::PicturePath(SaveName);
	Travel(Trip);
}

FString UGameUiSubsystem::TakePendingSave()
{
	FString Name;
	Swap(Name, PendingSave);
	return Name;
}

// --- Saving -----------------------------------------------------------------------------

bool UGameUiSubsystem::SaveFlight(const FString& Name)
{
	AUniverseDirector* Director = GetUniverse();
	if (!Director || !Director->SaveGame(Name))
	{
		return false;
	}
	PictureFlight(Name);
	return true;
}

bool UGameUiSubsystem::WantsAutosave() const
{
	const AUniverseDirector* Director = GetUniverse();
	if (Place != EGamePlace::Flight || !Director || !Director->GetActiveVesselActor() || Director->IsCrashed() || !PlanetSimSettings::Get().bAutosave || PlanetSimSettings::IsScreenshotRun())
	{
		return false;
	}
	// A rocket that hasn't left the pad, or a plane on its runway, isn't worth the place of a real flight.
	const FString Where = PlanetSimSaves::DescribeSituation(*Director);
	return Where != TEXT("On the launch pad") && Where != TEXT("On the runway");
}

void UGameUiSubsystem::Autosave(TFunction<void()> Then)
{
	if (WantsAutosave())
	{
		SaveFlight(PlanetSimSaves::Autosave);
	}
	if (Then && PictureHandle.IsValid())
	{
		AfterPicture = MoveTemp(Then);
	}
	else if (Then)
	{
		Then();
	}
}

void UGameUiSubsystem::PictureFlight(const FString& SaveName)
{
	if (!FApp::CanEverRender() || PictureHandle.IsValid() || !GetWorld() || !GetWorld()->GetGameViewport())
	{
		return;
	}
	PictureName = SaveName;
	PictureAsked = FPlatformTime::Seconds();
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	bHudWasShown = Controller && Controller->MyHUD && Controller->MyHUD->bShowHUD;
	ShowHud(false);
	PictureHandle = UGameViewportClient::OnScreenshotCaptured().AddWeakLambda(this, [this](int32 Width, int32 Height, const TArray<FColor>& Colors) {
		// (Removed from inside its own broadcast, which multicast delegates allow.)
		UGameViewportClient::OnScreenshotCaptured().Remove(PictureHandle);
		PictureHandle.Reset();
		ShowHud(bHudWasShown);
		// The middle of it at 16 to 9.
		const int32 Wide = FMath::Min(Width, Height * 16 / 9), High = FMath::Min(Height, Width * 9 / 16);
		if (Wide < 16 || High < 9 || Colors.Num() < Width * Height)
		{
			return;
		}
		TArray<FColor> Middle;
		Middle.Reserve(Wide * High);
		for (int32 Row = 0; Row < High; ++Row)
		{
			const FColor* From = Colors.GetData() + (Row + (Height - High) / 2) * Width + (Width - Wide) / 2;
			for (int32 Column = 0; Column < Wide; ++Column)
			{
				Middle.Add(FColor(From[Column].R, From[Column].G, From[Column].B, 255));
			}
		}
		TArray<FColor> Small;
		FImageUtils::ImageResize(Wide, High, Middle, 640, 360, Small, false, true);
		if (!FImageUtils::SaveImageByExtension(*PlanetSimSaves::PicturePath(PictureName), FImageView(Small.GetData(), 640, 360), 85))
		{
			UE_LOG(LogPlanetSim, Warning, TEXT("No picture of the save '%s'"), *PictureName);
		}
	});
	FScreenshotRequest::RequestScreenshot(false);
}

// --- Sounds and pictures ----------------------------------------------------------------

void UGameUiSubsystem::PlaySound(PlanetSimUi::ESound Sound)
{
	const float Volume = PlanetSimSettings::Volume(PlanetSimSettings::ESound::Interface);
	if (Volume <= 0.0f || !GetWorld() || !FApp::CanEverRenderAudio())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (Sound == PlanetSimUi::ESound::Hover)
	{
		if (Now - LastHover < 0.05)
		{
			return;
		}
		LastHover = Now;
	}
	if (!Synth)
	{
		Synth = NewObject<UPlanetSimSynth>(this);
	}
	if (!IsValid(Audio) || !Audio->IsPlaying())
	{
		Audio = UGameplayStatics::CreateSound2D(this, Synth, 1.0f, 1.0f, 0.0f, nullptr, /*bPersistAcrossLevelTransition=*/true, /*bAutoDestroy=*/false);
		if (!Audio)
		{
			return;
		}
		Audio->bIsUISound = true;
		Audio->Play();
	}
	switch (Sound)
	{
	case PlanetSimUi::ESound::Hover:
		Synth->Trigger(0.05f * Volume, 5200.0f, 0.0f, 1240.0f, 0.35f, 95.0f);
		break;
	case PlanetSimUi::ESound::Click:
		Synth->Trigger(0.20f * Volume, 2600.0f, 0.1f, 540.0f, 0.7f, 38.0f);
		break;
	case PlanetSimUi::ESound::Back:
		Synth->Trigger(0.18f * Volume, 1800.0f, 0.2f, 360.0f, 0.7f, 34.0f);
		break;
	case PlanetSimUi::ESound::Start:
		Synth->Trigger(0.42f * Volume, 520.0f, 0.85f, 82.0f, 0.55f, 3.6f);
		break;
	}
}

const FSlateBrush* UGameUiSubsystem::Picture(const FString& File)
{
	const FString Path = FPaths::IsRelative(File) && !File.Contains(TEXT("/")) ? FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("UI/Pictures"), File) : File;
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Path);
	if (Stamp == FDateTime::MinValue() || !FApp::CanEverRender())
	{
		return nullptr;
	}
	FPicture& Entry = Pictures.FindOrAdd(Path);
	if (!Entry.Brush || Entry.Stamp != Stamp)
	{
		UTexture2D* Texture = FImageUtils::ImportFileAsTexture2D(Path);
		if (!Texture)
		{
			return Entry.Brush.Get();
		}
		Textures.Add(Path, Texture);
		Entry.Stamp = Stamp;
		if (Entry.Brush)
		{
			// Widgets may still point at the brush.
			Entry.Brush->SetResourceObject(Texture);
		}
		else
		{
			Entry.Brush = MakeShared<FSlateImageBrush>(Texture, FVector2D(Texture->GetSizeX(), Texture->GetSizeY()));
		}
	}
	return Entry.Brush.Get();
}
