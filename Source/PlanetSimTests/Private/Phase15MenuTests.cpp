// Phase 15 tests: the menu. Settings, keys and graphics options survive their file; saves are listed,
// named and deleted; missions start where they say; the menu's cameras stay out of the ground; its
// pages build and its entries lead where they should; a flight that is left is kept.
#include "FlightTestUtils.h"

#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

#include <limits>

#include "EngineLab/EngineLabDirector.h"
#include "Flight/GameSettings.h"
#include "Flight/KeyBindings.h"
#include "Flight/Missions.h"
#include "Flight/PlanetSimGameMode.h"
#include "Flight/QualitySettings.h"
#include "Flight/SavedFlights.h"
#include "FX/ProceduralSound.h"
#include "UI/GameUiSubsystem.h"
#include "UI/MenuDirector.h"
#include "UI/MenuWidgets.h"
#include "UI/SGameMenu.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"
#include "Vessels/VesselData.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase15TestsPrivate
{
	FString TestFolder()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SavesTest"));
	}

	// The player's saves stay out of the tests, and the tests' out of theirs.
	void UseTestFolder()
	{
		IFileManager::Get().DeleteDirectory(*TestFolder(), false, true);
		AUniverseDirector::SetSaveDirectory(TestFolder());
	}

	void LeaveTestFolder()
	{
		IFileManager::Get().DeleteDirectory(*TestFolder(), false, true);
		AUniverseDirector::SetSaveDirectory(FString());
	}

	class FLeaveTestFolder : public IAutomationLatentCommand
	{
	public:
		virtual bool Update() override
		{
			LeaveTestFolder();
			return true;
		}
	};

	// Runs Step every frame while the play session is at that place, until it returns true.
	class FUiStep : public IAutomationLatentCommand
	{
	public:
		FUiStep(FAutomationTestBase* InTest, EGamePlace InPlace, TFunction<bool(UGameUiSubsystem&, UWorld&)> InStep, double InTimeout = 60.0)
			: Test(InTest), Place(InPlace), Step(MoveTemp(InStep)), Timeout(InTimeout)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > Timeout)
			{
				Test->AddError(FString::Printf(TEXT("Menu step at place %d timed out after %.0f s."), static_cast<int32>(Place), Timeout));
				return true;
			}
			UWorld* World = FindPieWorld();
			UGameUiSubsystem* Ui = World && World->HasBegunPlay() ? UGameUiSubsystem::Get(World) : nullptr;
			return Ui && Ui->GetPlace() == Place && Step(*Ui, *World);
		}

	private:
		FAutomationTestBase* Test;
		EGamePlace Place;
		TFunction<bool(UGameUiSubsystem&, UWorld&)> Step;
		double Timeout;
	};

	AMenuDirector* FindMenuDirector(UWorld& World)
	{
		for (TActorIterator<AMenuDirector> It(&World); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}

	void GoToMenu(FAutomationTestBase* Test)
	{
		StartFlight();
		ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(Test, [](AUniverseDirector& Director) {
			APlanetSimGameMode::TravelToMenu(&Director);
			return true;
		}));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuSettingsTest, "PlanetSim.Menu.SettingsSurviveTheirFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuSettingsTest::RunTest(const FString& Parameters)
{
	const FOwnSettingsFile Own;
	const FPlanetSimSettings Players = PlanetSimSettings::Get();
	FPlanetSimSettings Changed;
	Changed.MasterVolume = 0.5f;
	Changed.EngineVolume = 0.25f;
	Changed.InterfaceVolume = 0.75f;
	Changed.MouseSpeed = 1.5f;
	Changed.bInvertMouse = true;
	Changed.FieldOfView = 75.0f;
	Changed.InterfaceScale = 1.25f;
	Changed.MenuScene = 2;
	Changed.bAutosave = false;
	Changed.bShowFrameRate = true;
	PlanetSimSettings::Set(Changed);
	TestEqual(TEXT("engines are as loud as both sliders say"), PlanetSimSettings::Volume(PlanetSimSettings::ESound::Engine), 0.125f, 1e-4f);
	PlanetSimSettings::Reload();
	TestTrue(TEXT("read back as they were written"), PlanetSimSettings::Get() == Changed);
	Changed.MasterVolume = 7.0f;
	Changed.FieldOfView = 1.0f;
	Changed.InterfaceScale = std::numeric_limits<float>::quiet_NaN();
	Changed.MenuScene = 99;
	PlanetSimSettings::Set(Changed);
	TestEqual(TEXT("not louder than full"), PlanetSimSettings::Get().MasterVolume, 1.0f);
	TestEqual(TEXT("no keyhole"), PlanetSimSettings::Get().FieldOfView, 50.0f);
	TestTrue(TEXT("a number, whatever was asked for"), FMath::IsFinite(PlanetSimSettings::Get().InterfaceScale));
	TestEqual(TEXT("a scene there is"), PlanetSimSettings::Get().MenuScene, 4);
	PlanetSimSettings::Set(Players);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuKeysTest, "PlanetSim.Menu.KeysCanBeChanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuKeysTest::RunTest(const FString& Parameters)
{
	const FOwnSettingsFile Own;
	FKey Players[PlanetSimKeys::Count];
	TSet<FName> Defaults, Ids;
	for (int32 Index = 0; Index < PlanetSimKeys::Count; ++Index)
	{
		const EPlanetSimKey Key = static_cast<EPlanetSimKey>(Index);
		Players[Index] = PlanetSimKeys::Get(Key);
		Defaults.Add(PlanetSimKeys::Action(Key).Default.GetFName());
		Ids.Add(FName(PlanetSimKeys::Action(Key).Id));
		TestTrue(FString::Printf(TEXT("%s starts with a usable key"), PlanetSimKeys::Action(Key).Name), PlanetSimKeys::CanUse(PlanetSimKeys::Action(Key).Default));
	}
	TestEqual(TEXT("every default only once"), Defaults.Num(), PlanetSimKeys::Count);
	TestEqual(TEXT("every name in the file only once"), Ids.Num(), PlanetSimKeys::Count);

	PlanetSimKeys::Reset();
	TestFalse(TEXT("as delivered"), PlanetSimKeys::IsChanged());
	TestTrue(TEXT("a free key takes nothing away"), PlanetSimKeys::Set(EPlanetSimKey::Legs, EKeys::N) == EPlanetSimKey::Count && PlanetSimKeys::Get(EPlanetSimKey::Legs) == EKeys::N);
	FString InFile;
	TestTrue(TEXT("it is in the file"), GConfig->GetString(TEXT("PlanetSim.Keys"), TEXT("Legs"), InFile, GGameUserSettingsIni) && InFile == TEXT("N"));
	TestTrue(TEXT("a key in use is swapped"), PlanetSimKeys::Set(EPlanetSimKey::Map, EKeys::N) == EPlanetSimKey::Legs && PlanetSimKeys::Get(EPlanetSimKey::Legs) == EKeys::M);
	TestTrue(TEXT("changed"), PlanetSimKeys::IsChanged());
	PlanetSimKeys::Set(EPlanetSimKey::Stage, EKeys::Escape);
	TestTrue(TEXT("Esc stays the menu's"), PlanetSimKeys::Get(EPlanetSimKey::Stage) == EKeys::SpaceBar);
	TestFalse(TEXT("so do the mouse's buttons"), PlanetSimKeys::CanUse(EKeys::LeftMouseButton));
	TestEqual(TEXT("short names"), PlanetSimKeys::Label(EPlanetSimKey::Stage), FString(TEXT("Space")));
	PlanetSimKeys::Reset();
	TestFalse(TEXT("as delivered again"), PlanetSimKeys::IsChanged());
	TestFalse(TEXT("nothing left in the file"), GConfig->GetString(TEXT("PlanetSim.Keys"), TEXT("Legs"), InFile, GGameUserSettingsIni));
	for (int32 Index = 0; Index < PlanetSimKeys::Count; ++Index)
	{
		PlanetSimKeys::Set(static_cast<EPlanetSimKey>(Index), Players[Index]);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuGraphicsTest, "PlanetSim.Menu.GraphicsOptionsHaveTheirOwnLevel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuGraphicsTest::RunTest(const FString& Parameters)
{
	using namespace PlanetSimQuality;
	const FOwnSettingsFile Own;
	const int32 Players = GetLevel();
	int32 PlayersOwn[static_cast<int32>(EQualityOption::Count)];
	for (int32 Index = 0; Index < static_cast<int32>(EQualityOption::Count); ++Index)
	{
		PlayersOwn[Index] = GetOwn(static_cast<EQualityOption>(Index));
	}
	SetLevel(1);
	TestFalse(TEXT("a plain preset"), IsCustom());
	const float CloudsBefore = CloudSampleScale();
	const int32 StepsBefore = VolumeSteps();
	SetOwn(EQualityOption::Clouds, 2);
	TestTrue(TEXT("finer clouds"), CloudSampleScale() > CloudsBefore && GetLevel(EQualityOption::Clouds) == 2);
	TestTrue(TEXT("and nothing else"), VolumeSteps() == StepsBefore && GetLevel(EQualityOption::Shadows) == 1 && GetLevel() == 1);
	TestTrue(TEXT("says so"), IsCustom());
	SetOwn(EQualityOption::Effects, 3);
	TestTrue(TEXT("more steps through a plume"), VolumeSteps() > StepsBefore);
	SetOwn(EQualityOption::Resolution, 5);
	TestEqual(TEXT("half the resolution at least"), GetLevel(EQualityOption::Resolution), 50);
	ApplySaved();
	TestTrue(TEXT("read back from the file"), GetOwn(EQualityOption::Clouds) == 2 && GetOwn(EQualityOption::Effects) == 3);
	SetLevel(0);
	TestTrue(TEXT("a preset drops them"), !IsCustom() && GetLevel(EQualityOption::Clouds) == 0);
	SetLevel(Players);
	for (int32 Index = 0; Index < static_cast<int32>(EQualityOption::Count); ++Index)
	{
		SetOwn(static_cast<EQualityOption>(Index), PlayersOwn[Index]);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuSavesTest, "PlanetSim.Menu.SavesAreListedNamedAndDeleted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuSavesTest::RunTest(const FString& Parameters)
{
	using namespace Phase15TestsPrivate;
	TestEqual(TEXT("spaces stay, the rest goes"), PlanetSimSaves::CleanName(TEXT("  To the Moon: 2/3? ")), FString(TEXT("To the Moon 23")));
	TestEqual(TEXT("no way out of the folder"), PlanetSimSaves::CleanName(TEXT("../../x")), FString(TEXT("x")));
	TestTrue(TEXT("nothing usable"), PlanetSimSaves::CleanName(TEXT("?*")).IsEmpty());
	TestTrue(TEXT("a name Windows keeps"), PlanetSimSaves::CleanName(TEXT("con")).IsEmpty() && PlanetSimSaves::CleanName(TEXT("LPT1")).IsEmpty());
	TestEqual(TEXT("but not every one like it"), PlanetSimSaves::CleanName(TEXT("Contact")), FString(TEXT("Contact")));
	TestTrue(TEXT("not endless"), PlanetSimSaves::CleanName(FString::ChrN(300, TEXT('a'))).Len() <= 40);
	const FDateTime Now(2026, 12, 3, 12, 0, 0);
	TestEqual(TEXT("one"), PlanetSimSaves::Ago(Now - FTimespan::FromMinutes(1.5), Now), FString(TEXT("1 minute ago")));
	TestEqual(TEXT("many"), PlanetSimSaves::Ago(Now - FTimespan::FromHours(5.0), Now), FString(TEXT("5 hours ago")));
	TestEqual(TEXT("long ago"), PlanetSimSaves::Ago(Now - FTimespan::FromDays(300.0), Now), FString(TEXT("2026-02-06")));
	TestEqual(TEXT("a craft's title"), PlanetSimUi::CraftTitle(TEXT("MarsLander")), FString(TEXT("Mars Lander")));
	TestEqual(TEXT("with a number"), PlanetSimUi::CraftTitle(TEXT("Orbiter2")), FString(TEXT("Orbiter 2")));

	UseTestFolder();
	TestEqual(TEXT("nothing there"), PlanetSimSaves::List().Num(), 0);
	auto Write = [](const TCHAR* Name, const TCHAR* Text, double HoursOld) {
		const FString Path = AUniverseDirector::GetSavePath(Name);
		FFileHelper::SaveStringToFile(Text, *Path);
		IFileManager::Get().SetTimeStamp(*Path, FDateTime::UtcNow() - FTimespan::FromHours(HoursOld));
	};
	Write(TEXT("Old one"), TEXT("{\"ut\": 849000000, \"active\": 0, \"launchCraft\": \"Orbiter2\", \"vessels\": [{\"body\": \"Earth\"}]}"), 3.0);
	Write(TEXT("quicksave"), TEXT("{\"ut\": 849000600, \"situation\": \"In orbit around Earth\", \"launchCraft\": \"Lander\", \"vessels\": [{}, {}]}"), 1.0);
	Write(TEXT("Broken"), TEXT("{\"ut\": 849"), 0.0);
	Write(TEXT("Something else"), TEXT("{\"name\": \"no save\"}"), 0.0);
	const TArray<FSavedFlight> Flights = PlanetSimSaves::List();
	if (TestEqual(TEXT("two saves; what is none is left out"), Flights.Num(), 2))
	{
		TestEqual(TEXT("the newest first"), Flights[0].Title, FString(TEXT("Quicksave")));
		TestTrue(TEXT("as it was written down"), Flights[0].Situation == TEXT("In orbit around Earth") && Flights[0].Vessels == 2 && Flights[0].Craft == TEXT("Lander"));
		TestEqual(TEXT("an old file says little"), Flights[1].Situation, FString(TEXT("Near Earth")));
		TestTrue(TEXT("an hour old"), FMath::Abs((FDateTime::Now() - Flights[0].SavedAt).GetTotalMinutes() - 60.0) < 2.0);
	}
	TestFalse(TEXT("a path is no name"), PlanetSimSaves::Delete(TEXT("../SavesTest/Old one")));
	TestTrue(TEXT("deleted"), PlanetSimSaves::Delete(TEXT("Old one")) && PlanetSimSaves::List().Num() == 1);
	LeaveTestFolder();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuSoundTest, "PlanetSim.Menu.InterfaceSoundsAreHeardAndEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuSoundTest::RunTest(const FString& Parameters)
{
	UPlanetSimSynth* Synth = NewObject<UPlanetSimSynth>();
	auto Loudest = [Synth](int32 Samples) {
		TArray<uint8> Audio;
		const int32 Bytes = Synth->OnGeneratePCMAudio(Audio, Samples);
		const int16* Wave = reinterpret_cast<const int16*>(Audio.GetData());
		int32 Peak = 0;
		for (int32 Index = 0; Index < FMath::Min<int32>(Bytes, Audio.Num()) / 2; ++Index)
		{
			Peak = FMath::Max(Peak, FMath::Abs<int32>(Wave[Index]));
		}
		return Peak;
	};
	TestTrue(TEXT("silent at first"), Loudest(2048) < 10);
	Synth->Trigger(0.2f, 2600.0f, 0.1f, 540.0f, 0.7f, 38.0f);  // the click
	const int32 Click = Loudest(2048);
	TestTrue(FString::Printf(TEXT("the click is heard (%d)"), Click), Click > 600 && Click < 20000);
	Loudest(UPlanetSimSynth::Rate);
	TestTrue(TEXT("and over a second later"), Loudest(2048) < 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuMissionsTest, "PlanetSim.Menu.MissionsStartWhereTheySay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuMissionsTest::RunTest(const FString& Parameters)
{
	TestNull(TEXT("no such mission"), PlanetSimMissions::Find(TEXT("nowhere")));
	for (const FMission& Mission : PlanetSimMissions::All())
	{
		TestTrue(FString::Printf(TEXT("%s has its picture"), Mission.Title), FPaths::FileExists(FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("UI/Pictures"), Mission.Picture)));
		TestTrue(TEXT("and can be found"), PlanetSimMissions::Find(Mission.Id) == &Mission);
	}
	StartFlight();
	struct FPlace
	{
		const TCHAR* Id;
		const TCHAR* Situation;
	};
	static const FPlace Places[] = {{TEXT("orbit"), TEXT("On the launch pad")}, {TEXT("reentry"), TEXT("km above Earth")}, {TEXT("lunarreturn"), TEXT("km above Earth")},
		{TEXT("moon"), TEXT("km above the Moon")}, {TEXT("mars"), TEXT("In orbit around Earth")}, {TEXT("marsentry"), TEXT("Mars")}, {TEXT("flight"), TEXT("On the runway")}, {TEXT("landing"), TEXT("km above Earth")}};
	TestEqual(TEXT("every mission is tried"), static_cast<int32>(UE_ARRAY_COUNT(Places)), PlanetSimMissions::All().Num());
	for (const FPlace& Place : Places)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Place](AUniverseDirector& Director) {
			const FMission* Mission = PlanetSimMissions::Find(Place.Id);
			TestTrue(FString::Printf(TEXT("%s starts"), Place.Id), Mission && PlanetSimMissions::Start(*Mission, Director));
			TestFalse(TEXT("and says what to do"), Director.GetStatusMessage().IsEmpty());
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
		ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Place](AUniverseDirector& Director) {
			const FString Situation = PlanetSimSaves::DescribeSituation(Director);
			TestTrue(FString::Printf(TEXT("%s: %s"), Place.Id, *Situation), Situation.Contains(Place.Situation));
			TestFalse(TEXT("nothing broken"), Director.IsCrashed());
			return true;
		}));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuCameraTest, "PlanetSim.Menu.CamerasStayOutOfTheGround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuCameraTest::RunTest(const FString& Parameters)
{
	using namespace Phase15TestsPrivate;
	GoToMenu(this);
	for (const EMenuScene Scene : {EMenuScene::Evening, EMenuScene::Night, EMenuScene::Orbit, EMenuScene::Moon})
	{
		TSharedRef<double> Since = MakeShared<double>(0.0);
		ADD_LATENT_AUTOMATION_COMMAND(FUiStep(this, EGamePlace::Menu, [this, Scene, Since](UGameUiSubsystem& Ui, UWorld& World) {
			AMenuDirector* Menu = FindMenuDirector(World);
			if (!Menu)
			{
				return false;
			}
			Menu->ChangeScene(Scene);
			if (Menu->GetScene() != Scene)
			{
				return false;
			}
			*Since += World.DeltaRealTimeSeconds;
			const AUniverseDirector* Universe = Ui.GetUniverse();
			const AVessel* Vessel = Universe ? Universe->GetActiveVesselActor() : nullptr;
			if (*Since < 1.0 || !Vessel)
			{
				return false;  // until the frame has followed
			}
			TestTrue(TEXT("the player has the menu's camera"), World.GetFirstPlayerController()->GetPawn() == Menu);
			const TConstArrayView<FMenuShot> Shots = AMenuDirector::Shots(Scene);
			TestTrue(TEXT("more than one shot"), Shots.Num() > 1);
			for (int32 Index = 0; Index < Shots.Num(); ++Index)
			{
				for (const double Share : {0.0, 0.5, 1.0})
				{
					const FString Which = FString::Printf(TEXT("%s, shot %d at %.1f: "), AMenuDirector::SceneName(Scene), Index, Share);
					FVector At, Look, Up;
					if (!TestTrue(Which + TEXT("placed"), Menu->PlaceShot(Shots[Index], Share, At, Look, Up)))
					{
						continue;
					}
					const double Height = Universe->GetHeightAboveGround(At);
					const double Away = FVector::Dist(At, Vessel->GetCenterOfMassWorld()) / PlanetSim::UnrealUnitsPerMeter;
					TestTrue(Which + FString::Printf(TEXT("%.1f m above the ground"), Height), Height > 1.1);
					TestTrue(Which + FString::Printf(TEXT("%.0f m from the vessel"), Away), Away > 8.0 && Away < 700.0);
					TestTrue(Which + TEXT("looks at something"), FVector::Dist(At, Look) > 500.0);
				}
			}
			return true;
		}, 90.0));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuMainTest, "PlanetSim.Menu.MainMenuOpensItsPages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuMainTest::RunTest(const FString& Parameters)
{
	using namespace Phase15TestsPrivate;
	UseTestFolder();
	GoToMenu(this);
	ADD_LATENT_AUTOMATION_COMMAND(FUiStep(this, EGamePlace::Menu, [this](UGameUiSubsystem& Ui, UWorld& World) {
		SGameMenu* Menu = Ui.GetMenu();
		if (!Menu)
		{
			return false;
		}
		TestTrue(TEXT("nothing to continue"), !Menu->GetEntries().Contains(TEXT("Continue")) && !Menu->GetEntries().Contains(TEXT("Flights")));
		for (const TCHAR* Entry : {TEXT("Launch"), TEXT("Missions"), TEXT("Settings"), TEXT("Credits")})
		{
			TestTrue(FString::Printf(TEXT("%s opens"), Entry), Menu->Choose(Entry) && Menu->GetPage() != EMenuPage::None);
			Menu->Back();
			TestTrue(TEXT("and closes"), Menu->GetPage() == EMenuPage::None && Ui.IsOpen());
		}
		for (const TCHAR* Page : {TEXT("display"), TEXT("sound"), TEXT("controls"), TEXT("flights"), TEXT("settings")})
		{
			TestTrue(FString::Printf(TEXT("%s builds"), Page), Menu->OpenByName(Page));
		}
		TestFalse(TEXT("no such page"), Menu->OpenByName(TEXT("shop")));
		Menu->Back();
		Menu->Back();
		TestTrue(TEXT("the main menu stays"), Ui.IsOpen());

		// A save appears: so do its entries.
		FFileHelper::SaveStringToFile(TEXT("{\"ut\": 849000000, \"launchCraft\": \"Orbiter2\", \"vessels\": [{\"body\": \"Earth\"}]}"), *AUniverseDirector::GetSavePath(TEXT("One")));
		Menu->RefreshEntries();
		TestTrue(TEXT("something to continue"), Menu->GetEntries().Contains(TEXT("Continue")) && Menu->GetEntries().Contains(TEXT("Flights")));
		PlanetSimSaves::Delete(TEXT("One"));
		Menu->RefreshEntries();
		TestFalse(TEXT("and no more"), Menu->GetEntries().Contains(TEXT("Continue")));

		// Quitting asks first; staying stays.
		Menu->Choose(TEXT("Quit"));
		TestTrue(TEXT("asks"), Menu->GetPage() == EMenuPage::Question);
		Menu->Back();
		TestTrue(TEXT("stays"), Ui.IsOpen() && Menu->GetPage() == EMenuPage::None);
		Ui.StartMission(TEXT("moon"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FUiStep(this, EGamePlace::Flight, [this](UGameUiSubsystem& Ui, UWorld& World) {
		const AUniverseDirector* Universe = Ui.GetUniverse();
		if (!Universe || !Universe->GetActiveVesselActor())
		{
			return false;
		}
		TestFalse(TEXT("the menu is gone"), Ui.IsOpen());
		TestTrue(TEXT("over the Moon"), PlanetSimSaves::DescribeSituation(*Universe).Contains(TEXT("the Moon")));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FLeaveTestFolder());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuPauseTest, "PlanetSim.Menu.PauseSavesAndLeaves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMenuPauseTest::RunTest(const FString& Parameters)
{
	using namespace Phase15TestsPrivate;
	UseTestFolder();
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FUiStep(this, EGamePlace::Flight, [this](UGameUiSubsystem& Ui, UWorld& World) {
		AUniverseDirector* Universe = Ui.GetUniverse();
		if (!Universe || !Universe->GetActiveVesselActor())
		{
			return false;
		}
		TestFalse(TEXT("a rocket on the pad needs no autosave"), Ui.WantsAutosave());
		Ui.OpenPause();
		TestTrue(TEXT("the flight stops"), Ui.IsOpen() && UGameplayStatics::IsGamePaused(&World));
		TestFalse(TEXT("nothing to load"), Ui.GetMenu()->GetEntries().Contains(TEXT("Load flight")));
		Ui.GetMenu()->Choose(TEXT("Resume"));
		TestTrue(TEXT("and goes on"), !Ui.IsOpen() && !UGameplayStatics::IsGamePaused(&World));
		Universe->PlaceActiveVesselInOrbit(150e3);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FUiStep(this, EGamePlace::Flight, [this](UGameUiSubsystem& Ui, UWorld& World) {
		TestTrue(TEXT("a flight in orbit does"), Ui.WantsAutosave());
		Ui.OpenPause();
		Ui.GetMenu()->Open(EMenuPage::Save);
		TestTrue(TEXT("saved"), Ui.SaveFlight(TEXT("Menu test")));
		FSavedFlight Flight;
		TestTrue(TEXT("can be read"), PlanetSimSaves::Read(TEXT("Menu test"), Flight));
		TestTrue(Flight.Situation, Flight.Situation.StartsWith(TEXT("In orbit around Earth")));
		Ui.GetMenu()->RefreshEntries();
		TestTrue(TEXT("something to load"), Ui.GetMenu()->GetEntries().Contains(TEXT("Load flight")));
		// Leaving keeps the flight.
		TestTrue(TEXT("to the hangar"), Ui.GetMenu()->Choose(TEXT("Hangar")));
		TestTrue(TEXT("autosaved"), PlanetSimSaves::Read(PlanetSimSaves::Autosave, Flight));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FHangarStep(this, [this](AHangarDirector& Hangar) {
		UGameUiSubsystem* Ui = UGameUiSubsystem::Get(&Hangar);
		if (!Ui || Ui->GetPlace() != EGamePlace::Hangar || Hangar.GetCraft().parts.empty())
		{
			return false;
		}
		TestFalse(TEXT("the flight's menu is gone"), Ui->IsOpen());
		TestFalse(TEXT("nothing changed yet"), Hangar.HasUnsavedChanges());
		Hangar.AutoStage();
		Hangar.SelectPart(static_cast<int32>(Hangar.GetCraft().parts.size()) - 1);
		Hangar.DeleteSelected();
		TestTrue(TEXT("a part less"), Hangar.HasUnsavedChanges());
		Ui->OpenPause();
		Ui->GetMenu()->Choose(TEXT("Main menu"));
		TestTrue(TEXT("asks before the change is lost"), Ui->GetMenu() && Ui->GetMenu()->GetPage() == EMenuPage::Question);
		Ui->GetMenu()->Back();
		Ui->Close();
		Ui->LoadFlight(TEXT("No such flight"));  // nothing happens
		Ui->LoadFlight(TEXT("Menu test"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FUiStep(this, EGamePlace::Flight, [this](UGameUiSubsystem& Ui, UWorld& World) {
		AUniverseDirector* Universe = Ui.GetUniverse();
		if (!Universe || !Universe->GetActiveVesselActor())
		{
			return false;
		}
		TestTrue(TEXT("the saved flight goes on"), PlanetSimSaves::DescribeSituation(*Universe).StartsWith(TEXT("In orbit around Earth")));
		TestTrue(TEXT("the save was used up"), Ui.TakePendingSave().IsEmpty());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FLeaveTestFolder());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
