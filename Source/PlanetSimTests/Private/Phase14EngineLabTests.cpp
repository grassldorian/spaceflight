// Phase 14 tests: engines of one's own. Designs survive their files and become parts with models;
// the Engine Lab changes, saves and hands them over; the test stand runs them to their rated time,
// shuts a failing one down, and shows what happens when it does not.
#include "FlightTestUtils.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineLab/EngineLabDirector.h"
#include "EngineLab/EngineTestDirector.h"
#include "Flight/PlanetSimGameMode.h"
#include "FX/VesselFxComponent.h"
#include "Materials/MaterialInterface.h"
#include "Rocket/EngineMesh.h"
#include "StaticMeshResources.h"
#include "Vessels/CustomEngines.h"
#include "Vessels/PartModels.h"
#include "Vessels/VesselData.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase14TestsPrivate
{
	FString TestFolder()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EngineLabTests"));
	}

	// The player's own engines stay out of the tests, and the tests' out of theirs.
	void UseTestFolder()
	{
		IFileManager::Get().DeleteDirectory(*TestFolder(), false, true);
		PlanetSim::SetCustomEngineDirectory(TestFolder());
	}

	void LeaveTestFolder()
	{
		IFileManager::Get().DeleteDirectory(*TestFolder(), false, true);
		PlanetSim::SetCustomEngineDirectory(FString());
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

	// Runs Step every frame once the play session has an actor of the kind, until it returns true.
	template <typename ActorType>
	class TActorStep : public IAutomationLatentCommand
	{
	public:
		TActorStep(FAutomationTestBase* InTest, TFunction<bool(ActorType&)> InStep, double InTimeout = 60.0)
			: Test(InTest), Step(MoveTemp(InStep)), Timeout(InTimeout)
		{
		}

		virtual bool Update() override
		{
			if (GetCurrentRunTime() > Timeout)
			{
				Test->AddError(FString::Printf(TEXT("%s: step timed out after %.0f s."), *ActorType::StaticClass()->GetName(), Timeout));
				return true;
			}
			if (UWorld* World = FindPieWorld())
			{
				for (TActorIterator<ActorType> It(World); It; ++It)
				{
					return It->HasActorBegunPlay() && Step(**It);
				}
			}
			return false;
		}

	private:
		FAutomationTestBase* Test;
		TFunction<bool(ActorType&)> Step;
		double Timeout;
	};

	const rocket::EngineDesign& Preset(const char* Id)
	{
		for (const rocket::EngineDesign& Design : rocket::Presets())
		{
			if (Design.id == Id)
			{
				return Design;
			}
		}
		return rocket::Presets()[0];
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEngineFileTest, "PlanetSim.EngineLab.DesignsSurviveTheirFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEngineFileTest::RunTest(const FString& Parameters)
{
	using namespace Phase14TestsPrivate;
	UseTestFolder();
	FString Error;
	for (const rocket::EngineDesign& Design : rocket::Presets())
	{
		rocket::EngineDesign Read;
		const FString Json = PlanetSim::EngineDesignToJson(Design);
		TestTrue(FString::Printf(TEXT("%s reads (%s)"), UTF8_TO_TCHAR(Design.name.c_str()), *Error), PlanetSim::EngineDesignFromJson(Json, Read, Error));
		TestEqual(TEXT("and is the same"), PlanetSim::EngineDesignToJson(Read), Json);
	}
	rocket::EngineDesign Read;
	TestFalse(TEXT("no JSON is an error"), PlanetSim::EngineDesignFromJson(TEXT("{"), Read, Error));
	TestFalse(TEXT("no name is an error"), PlanetSim::EngineDesignFromJson(TEXT("{\"propellants\": \"Kerolox\"}"), Read, Error));
	TestFalse(TEXT("made-up propellants are an error"), PlanetSim::EngineDesignFromJson(TEXT("{\"name\": \"X\", \"propellants\": \"Soup\", \"cycle\": \"Expander\"}"), Read, Error));
	TestTrue(TEXT("an engine called by someone else's path"), PlanetSim::EngineDesignFromJson(
		FString::Printf(TEXT("{\"id\": \"../../x\", \"name\": \"X\", \"propellants\": \"%s\", \"cycle\": \"%s\", \"thrustVacuum\": 1e30}"),
			UTF8_TO_TCHAR(rocket::Name(rocket::Presets()[0].propellants)), UTF8_TO_TCHAR(rocket::Name(rocket::Presets()[0].cycle))), Read, Error));
	TestFalse(TEXT("stays in the folder"), FString(UTF8_TO_TCHAR(Read.id.c_str())).Contains(TEXT("/")) || FString(UTF8_TO_TCHAR(Read.id.c_str())).Contains(TEXT(".")));
	TestTrue(TEXT("and within the ranges"), Read.thrustVacuum < 1e9);

	TestEqual(TEXT("nothing saved yet"), PlanetSim::LoadEngineDesigns().Num(), 0);
	rocket::EngineDesign Own = Preset("custom_swift_250");
	Own.name = "Test Swift";
	Own.id = rocket::MakeId(Own.name);
	Own.tested = true;
	TestTrue(TEXT("saved"), PlanetSim::SaveEngineDesign(Own, Error));
	TestTrue(TEXT("the one worked on too"), PlanetSim::SaveWorkingDesign(Preset("custom_heron")));
	const TArray<rocket::EngineDesign> All = PlanetSim::LoadEngineDesigns();
	if (TestEqual(TEXT("one saved engine"), All.Num(), 1))
	{
		TestEqual(TEXT("the same again"), PlanetSim::EngineDesignToJson(All[0]), PlanetSim::EngineDesignToJson(Own));
		TestTrue(TEXT("which is the Swift under another name"), PlanetSim::IsSameEngine(All[0], Preset("custom_swift_250")));
		TestFalse(TEXT("and not the Heron"), PlanetSim::IsSameEngine(All[0], Preset("custom_heron")));
	}
	TestTrue(TEXT("the one worked on loads"), PlanetSim::LoadWorkingDesign(Read));
	TestTrue(TEXT("and is the Heron"), PlanetSim::IsSameEngine(Read, Preset("custom_heron")));
	TestTrue(TEXT("deleted"), PlanetSim::DeleteEngineDesign(UTF8_TO_TCHAR(Own.id.c_str())));
	TestEqual(TEXT("and gone"), PlanetSim::LoadEngineDesigns().Num(), 0);
	LeaveTestFolder();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnginePartTest, "PlanetSim.EngineLab.EnginesHaveModelsThatFit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEnginePartTest::RunTest(const FString& Parameters)
{
	using namespace Phase14TestsPrivate;
	for (rocket::EngineDesign Design : rocket::Presets())
	{
		Design.name = "Model Test " + Design.name;
		Design.id = rocket::MakeId(Design.name);
		const PlanetSim::FCustomEngine& Engine = PlanetSim::RegisterEngine(Design);
		const vessel::PartDefinition Part = rocket::MakePart(Engine.Design, Engine.Performance);
		const FString Name = UTF8_TO_TCHAR(Design.name.c_str());
		const UStaticMesh* Fixed = PlanetSim::FindPartModel(Part);
		const UStaticMesh* Moving = PlanetSim::FindPartModel(Part, TEXT("_gimbal"));
		if (!TestNotNull(*(Name + TEXT(": what stays")), Fixed) || !TestNotNull(*(Name + TEXT(": what swings")), Moving))
		{
			continue;
		}
		// What swings is modelled about its pivot or about the part's middle: either way the bell ends at the part's foot.
		const FBox Above = Fixed->GetBoundingBox(), Below = Moving->GetBoundingBox();
		const double Foot = FMath::Min(Above.Min.Z, Below.Min.Z) / 100.0, Top = FMath::Max(Above.Max.Z, Below.Max.Z) / 100.0;
		TestTrue(FString::Printf(TEXT("%s: %.2f..%.2f m high, the profile %.2f..%.2f"), *Name, Foot, Top, Part.MinZ(), Part.MaxZ()),
			FMath::Abs(Foot - Part.MinZ()) < 0.1 && FMath::Abs(Top - Part.MaxZ()) < 0.35);
		TestTrue(*(Name + TEXT(": swings about a point above its throat")), Part.engine->gimbalZ > 0.0 && Part.engine->gimbalZ <= Part.MaxZ());
		for (const UStaticMesh* Model : {Fixed, Moving})
		{
			TestEqual(*(Name + TEXT(": levels of detail")), Model->GetNumLODs(), 3);
			const FStaticMeshRenderData* Data = Model->GetRenderData();
			if (!Data || Data->LODResources.Num() < 3)
			{
				AddError(Name + TEXT(": nothing to draw"));
				continue;
			}
			TestTrue(*(Name + TEXT(": the far one is cheaper")), Data->LODResources[2].GetNumTriangles() < 0.5 * Data->LODResources[0].GetNumTriangles());
			for (int32 Level = 0; Level < 3; ++Level)
			{
				for (int32 Section = 0; Section < Data->LODResources[Level].Sections.Num(); ++Section)
				{
					// Every section is drawn with the material its slot names.
					const int32 Slot = Data->LODResources[Level].Sections[Section].MaterialIndex;
					const FStaticMaterial* Material = Model->GetStaticMaterials().IsValidIndex(Slot) ? &Model->GetStaticMaterials()[Slot] : nullptr;
					TestTrue(*(Name + TEXT(": its material")), Material && Material->MaterialInterface
						&& Material->MaterialInterface->GetName() == TEXT("MI_Part_") + Material->MaterialSlotName.ToString());
#if WITH_EDITOR
					TestEqual(*(Name + TEXT(": also as the editor keeps it")), Model->GetSectionInfoMap().Get(Level, Section).MaterialIndex, Slot);
#endif
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEngineLabTest, "PlanetSim.EngineLab.DesignSaveAndHandOver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEngineLabTest::RunTest(const FString& Parameters)
{
	using namespace Phase14TestsPrivate;
	UseTestFolder();
	PlanetSim::SaveWorkingDesign(Preset("custom_kestrel_booster"));
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		APlanetSimGameMode::TravelToEngineLab(&Director);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(TActorStep<AEngineLabDirector>(this, [this](AEngineLabDirector& Lab) {
		if (!Lab.IsModelCurrent())
		{
			return false;
		}
		TestTrue(TEXT("opens what was worked on"), PlanetSim::IsSameEngine(Lab.GetDesign(), Preset("custom_kestrel_booster")));
		TestTrue(TEXT("with its model"), Lab.GetModelTriangles() > 10000);

		// More thrust and a longer bell: more of both, and the numbers stay in range.
		const rocket::EnginePerformance Before = Lab.GetPerformance();
		const int32 Revision = Lab.GetRevision();
		rocket::EngineDesign Next = Lab.GetDesign();
		Next.thrustVacuum *= 1.4;
		Next.areaRatio = 30.0;
		Next.gimbalDeg = 500.0;
		Lab.SetDesign(Next);
		TestTrue(TEXT("the panel hears of it"), Lab.GetRevision() > Revision);
		TestTrue(TEXT("heavier, larger, better in vacuum"), Lab.GetPerformance().mass.Total() > Before.mass.Total() && Lab.GetPerformance().exitRadius > Before.exitRadius
			&& Lab.GetPerformance().ispVacuum > Before.ispVacuum);
		TestTrue(TEXT("a gimbal that can be built"), Lab.GetDesign().gimbalDeg < 30.0);
		TestFalse(TEXT("the model is yet to follow"), Lab.IsModelCurrent());
		Lab.SetEngineName(TEXT("  Lab Test Engine "));
		TestEqual(TEXT("its name"), FString(UTF8_TO_TCHAR(Lab.GetDesign().name.c_str())), FString(TEXT("Lab Test Engine")));
		TestFalse(TEXT("not saved"), Lab.IsSaved());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(TActorStep<AEngineLabDirector>(this, [this](AEngineLabDirector& Lab) {
		if (!Lab.IsModelCurrent())
		{
			return false;
		}
		FString Error;
		TestTrue(FString::Printf(TEXT("saved (%s)"), *Error), Lab.Save(Error));
		TestTrue(TEXT("and knows it"), Lab.IsSaved());
		const UPartCatalogSubsystem* Parts = Lab.GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>();
		const vessel::PartDefinition* Part = Parts->GetCatalog().Find(Lab.GetDesign().id);
		if (TestNotNull(TEXT("a part in the catalogue"), Part) && TestTrue(TEXT("which is an engine"), Part->engine.has_value()))
		{
			TestTrue(TEXT("of the thrust worked out"), FMath::IsNearlyEqual(Part->engine->thrustVacuum, Lab.GetDesign().thrustVacuum, 0.02 * Part->engine->thrustVacuum));
		}

		// One that cannot work stays out of the hangar, and off the stand.
		rocket::EngineDesign Wrong = Preset("custom_heron");
		Wrong.cycle = rocket::Cycle::Expander;
		Wrong.thrustVacuum = 2.0e7;
		Wrong.chamberPressure = 3.0e7;
		Wrong.name = "Lab Test Wrong";
		Lab.OpenDesign(Wrong);
		TestTrue(TEXT("an impossible engine is seen as one"), Lab.GetPerformance().HasImpossible());
		TestFalse(TEXT("and not saved"), Lab.Save(Error));
		TestTrue(TEXT("the saved one opens again"), Lab.OpenById(TEXT("custom_lab_test_engine")));
		APlanetSimGameMode::TravelToHangar(&Lab, FString());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FHangarStep(this, [this](AHangarDirector& Hangar) {
		// It can be built with like any other part.
		const UPartCatalogSubsystem* Parts = Hangar.GetGameInstance()->GetSubsystem<UPartCatalogSubsystem>();
		TestTrue(TEXT("still in the catalogue in the hangar"), Parts->GetCatalog().Find("custom_lab_test_engine") != nullptr);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FLeaveTestFolder());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEngineStandTest, "PlanetSim.EngineLab.TestStandRuns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEngineStandTest::RunTest(const FString& Parameters)
{
	using namespace Phase14TestsPrivate;
	UseTestFolder();
	rocket::EngineDesign Design = Preset("custom_kestrel_booster");
	Design.tested = false;
	PlanetSim::SaveWorkingDesign(Design);
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		APlanetSimGameMode::TravelToTestStand(&Director);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(TActorStep<AEngineTestDirector>(this, [this](AEngineTestDirector& Stand) {
		AVessel* Vessel = Stand.GetVessel();
		if (!Vessel || !Vessel->EngineTest)
		{
			return false;
		}
		TestTrue(TEXT("the engine worked on hangs there"), PlanetSim::IsSameEngine(Stand.GetEngine().Design, Preset("custom_kestrel_booster")));
		TestEqual(TEXT("not running"), Vessel->EngineTest->Fraction, 0.0);
		Stand.Start();
		Stand.StepRun(4.0);
		Stand.SetGimbal(FVector2D(3.0, 0.0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(TActorStep<AEngineTestDirector>(this, [this](AEngineTestDirector& Stand) {
		AVessel* Vessel = Stand.GetVessel();
		const rocket::RunState& State = Stand.GetRun().State();
		const rocket::EnginePerformance& P = Stand.GetEngine().Performance;
		TestTrue(TEXT("it runs"), State.phase == rocket::RunPhase::Running);
		TestTrue(FString::Printf(TEXT("at its sea level thrust (%.0f of %.0f kN)"), State.thrust / 1e3, P.thrustSeaLevel / 1e3),
			FMath::IsNearlyEqual(State.thrust, P.thrustSeaLevel, 0.04 * P.thrustSeaLevel));
		TestTrue(TEXT("the flame burns"), Vessel->GetFx()->GetBurningEngineCount() == 1);
		TestTrue(TEXT("it is held still"), Vessel->GetVelocity().Size() < 1.0);
		TestTrue(TEXT("the plots fill"), Stand.GetHistory().Thrust.Num() > 30);
		// The bell has swung, and nothing else.
		int32 Swung = 0;
		TInlineComponentArray<UStaticMeshComponent*> Components(Vessel);
		for (const UStaticMeshComponent* Component : Components)
		{
			const double Angle = FMath::RadiansToDegrees(Component->GetRelativeRotation().Quaternion().GetAngle());
			Swung += FMath::IsNearlyEqual(Angle, 3.0, 0.2) ? 1 : 0;
		}
		TestEqual(TEXT("the bell swung 3 degrees"), Swung, 1);

		// Altitude: more thrust. Then on to its rated time.
		Stand.SetAltitude(30.0);
		Stand.StepRun(3.0);
		TestTrue(TEXT("more thrust in the altitude cell"), State.thrust > 1.05 * P.thrustSeaLevel);
		Stand.SetAltitude(0.0);
		Stand.StepRun(P.ratedBurnTime + 5.0);
		TestTrue(TEXT("it has run its rated time"), Stand.GetRun().PassedRatedTime());
		TestTrue(TEXT("and counts as tested"), Stand.GetEngine().Design.tested);
		rocket::EngineDesign Working;
		TestTrue(TEXT("also in the Engine Lab"), PlanetSim::LoadWorkingDesign(Working) && Working.tested);
		Stand.Stop();
		Stand.StepRun(5.0);
		TestTrue(TEXT("stopped"), State.phase == rocket::RunPhase::Stopped);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FLeaveTestFolder());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEngineFailureTest, "PlanetSim.EngineLab.TestStandFailures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEngineFailureTest::RunTest(const FString& Parameters)
{
	using namespace Phase14TestsPrivate;
	UseTestFolder();
	PlanetSim::SaveWorkingDesign(Preset("custom_tern_vacuum"));  // its bell is far too long for sea level
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		APlanetSimGameMode::TravelToTestStand(&Director);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(TActorStep<AEngineTestDirector>(this, [this](AEngineTestDirector& Stand) {
		AVessel* Vessel = Stand.GetVessel();
		if (!Vessel)
		{
			return false;
		}
		const rocket::RunState& State = Stand.GetRun().State();
		Stand.Start();
		Stand.StepRun(60.0);
		TestTrue(TEXT("the stand's computer shuts it down in time"), State.phase == rocket::RunPhase::Stopped && State.aborted);
		TestFalse(TEXT("and says so"), Stand.GetMessage().IsEmpty());
		TestFalse(TEXT("untested"), Stand.GetEngine().Design.tested);

		Stand.FitNewEngine();
		Stand.SetAutoAbort(false);
		Stand.Start();
		Stand.StepRun(60.0);
		TestTrue(TEXT("left alone, the flow tears the bell apart"), State.phase == rocket::RunPhase::Failed && State.failure == rocket::Failure::BellTorn);
		TestTrue(TEXT("and the engine is gone"), Vessel->IsHidden());

		Stand.FitNewEngine();
		TestFalse(TEXT("a new one hangs there"), Vessel->IsHidden());
		Stand.SetAltitude(40.0);
		Stand.Start();
		Stand.StepRun(60.0);
		TestTrue(TEXT("in the altitude cell it just runs"), State.phase == rocket::RunPhase::Running && State.wear < 0.5);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FLeaveTestFolder());
	return true;
}

#endif
