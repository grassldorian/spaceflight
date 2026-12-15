#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "UI/MenuWidgets.h"

#include "GameUiSubsystem.generated.h"

class AUniverseDirector;
class SGameMenu;
class SLoadingCover;
class UAudioComponent;
class UPlanetSimSynth;
class UTexture2D;

// Which scene is on.
enum class EGamePlace : uint8
{
	Menu,
	Flight,
	Hangar,
	EngineLab,
	TestStand,
};

// Where to go, and what the loading screen says about it.
struct FGameTrip
{
	FString Options;  // of the URL: mode=...
	FString Title;
	FString Line;
	FString Picture;  // in Data/UI/Pictures, or a full path
};

// What the player sees over every scene and what outlives a change of scene: the menu, the cover
// that hides loading, the interface's sounds and its pictures.
UCLASS()
class PLANETSIM_API UGameUiSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UGameUiSubsystem* Get(const UObject* WorldContext);
	// Of the game that is running (for widgets).
	static UGameUiSubsystem* GetActive();

	// --- The menu
	// The main menu, over AMenuDirector's scene.
	void OpenMain();
	// Over the scene that is on, which stops meanwhile.
	void OpenPause();
	// Back to the scene.
	void Close();
	bool IsOpen() const { return Menu.IsValid(); }
	SGameMenu* GetMenu() const { return Menu.Get(); }
	// Esc, or F10 (in the editor Esc stops the game). Scenes that use Esc themselves ask first.
	static bool WantsMenu(const APlayerController* Controller);
	EGamePlace GetPlace() const { return Place; }
	// The flight scene's, if there is one.
	AUniverseDirector* GetUniverse() const;
	// Frames a second over the last half second.
	float GetFrameRate() const { return FrameRate; }

	// --- Changing the scene
	// Fades out, loads and fades in again; at once in the editor, in tests and for pictures.
	void Travel(const FGameTrip& Trip);
	void LoadFlight(const FString& SaveName);
	// Fades out and ends the game.
	void Quit();
	void StartMission(const FString& Id);
	// Time: as in ?time= (APlanetSimGameMode), empty for now.
	void Launch(const FString& Craft, const FString& Time);
	// The save the next flight is to start from; forgets it.
	FString TakePendingSave();
	// The game mode, when a scene has been set up.
	void SceneStarted(EGamePlace InPlace);
	bool IsCovered() const { return Phase != EPhase::None; }
	void ShowCoverForPicture(const FGameTrip& Trip);  // dev aid

	// Saves the flight with a picture, and says so.
	bool SaveFlight(const FString& Name);
	// Before a flight is left, if the settings say so and there is something to keep.
	// Then does what would end the flight, once the save has its picture.
	void Autosave(TFunction<void()> Then = nullptr);
	bool WantsAutosave() const;

	// --- Sounds and pictures
	void PlaySound(PlanetSimUi::ESound Sound);
	// A picture by its name in Data/UI/Pictures or its full path; read again when the file has changed.
	// Null if there is none.
	const FSlateBrush* Picture(const FString& File);

private:
	enum class EPhase : uint8
	{
		None,
		Out,       // the cover fades in
		Loading,   // until the next scene has started
		Settling,  // until it has its ground and clouds
		In,        // the cover fades out
	};

	struct FPicture
	{
		FDateTime Stamp;
		TSharedPtr<FSlateBrush> Brush;
	};

	bool Tick(float Delta);
	void OpenScene(const FString& Options);
	void ShowCover(const FGameTrip& Trip);
	void DropCover();
	void SetPhase(EPhase InPhase);
	bool IsSceneReady() const;
	void SlowScene(bool bSlow);
	void HoldInput(bool bHold);
	void ShowHud(bool bShow);
	void PictureFlight(const FString& SaveName);
	void AddMenu(const TSharedRef<SGameMenu>& InMenu);
	void ShowFrameRate(bool bShow);

	TSharedPtr<SGameMenu> Menu;
	TSharedPtr<SLoadingCover> Cover;
	EGamePlace Place = EGamePlace::Flight;
	EPhase Phase = EPhase::None;
	double PhaseTime = 0.0;  // s in it
	int32 PhaseFrames = 0;
	FString NextOptions;
	bool bQuitting = false;
	FString PendingSave;
	bool bPaused = false;  // by the menu
	bool bSlowed = false;
	FTSTicker::FDelegateHandle Ticker;
	TSharedPtr<SWidget> RateText;
	float FrameRate = 0.0f;
	int32 RateFrames = 0;
	double RateSince = 0.0;

	UPROPERTY()
	TObjectPtr<UPlanetSimSynth> Synth;
	UPROPERTY()
	TObjectPtr<UAudioComponent> Audio;
	double LastHover = 0.0;

	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Textures;
	TMap<FString, FPicture> Pictures;

	FString PictureName;  // of the save that gets the next screenshot
	FDelegateHandle PictureHandle;
	TFunction<void()> AfterPicture;
	double PictureAsked = 0.0;
	bool bHudWasShown = true;
};
