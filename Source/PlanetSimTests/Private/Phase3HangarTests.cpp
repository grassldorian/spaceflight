// Phase 3 tests: craft files round-trip, and the hangar builds, saves and
// launches a rocket end to end.
#include "FlightTestUtils.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Tests/AutomationEditorCommon.h"

#include "Astro/Rocketry.h"
#include "Flight/PlanetSimGameMode.h"
#include "Vessel/CraftEditing.h"
#include "Vessel/VesselModel.h"
#include "Vessels/VesselData.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase3HangarTestsPrivate
{
	bool LoadCoreCatalog(vessel::PartCatalog& Catalog, FString& Error)
	{
		return PlanetSim::LoadPartCatalogFile(FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Parts"), TEXT("core_parts.json")), Catalog, Error);
	}

	vessel::Craft Single(const char* Definition)
	{
		vessel::Craft Craft;
		vessel::CraftPart Part;
		Part.definition = Definition;
		Craft.parts.push_back(Part);
		return Craft;
	}
}

using namespace Phase3HangarTestsPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCraftJsonRoundTripTest, "PlanetSim.Vessel.CraftJsonRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCraftJsonRoundTripTest::RunTest(const FString& Parameters)
{
	vessel::PartCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("core catalog loads"), LoadCoreCatalog(Catalog, Error)))
	{
		AddError(Error);
		return false;
	}

	// Core with a resized procedural tank, a nose cone and three radial boosters.
	vessel::Craft Craft;
	Craft.name = "Round Trip Test";
	std::string Why;
	vessel::AttachStack(Craft, Catalog, -1, "", Single("pod_c1"), "", &Why);
	vessel::Craft ProcTank = Single("tank_proc_kerolox");
	ProcTank.parts[0].diameter = 3.7;
	ProcTank.parts[0].length = 22.5;
	const int Tank = vessel::AttachStack(Craft, Catalog, 0, "bottom", ProcTank, "top", &Why);
	const int Engine = vessel::AttachStack(Craft, Catalog, Tank, "bottom", Single("engine_kl9"), "top", &Why);
	TestTrue(TEXT("stack parts attached"), Tank > 0 && Engine > 0);
	const astro::Vec3d SidePoint = Craft.parts[Tank].position + astro::Vec3d(1.85, 0.0, -4.0);
	const std::vector<int> Radials = vessel::AttachSurface(Craft, Catalog, Tank, SidePoint, {1.0, 0.0, 0.0}, Single("decoupler_rd1"), 3, 0.0, &Why);
	TestEqual(TEXT("three radial decouplers"), static_cast<int32>(Radials.size()), 3);
	for (const int Radial : Radials)
	{
		const astro::Vec3d P = Craft.parts[Radial].position;
		const astro::Vec3d Out = astro::Vec3d(P.x, P.y, 0.0).Normalized();
		vessel::AttachSurface(Craft, Catalog, Radial, P + Out * 0.25, Out, Single("srb_s12"), 1, 0.0, &Why);
	}
	vessel::AutoStage(Craft, Catalog);
	vessel::FillTanks(Craft, Catalog);

	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RoundTrip.craft.json"));
	TestTrue(TEXT("saved"), PlanetSim::SaveCraftFile(Path, Craft, Error));
	vessel::Craft Loaded;
	TestTrue(FString::Printf(TEXT("loaded (%s)"), *Error), PlanetSim::LoadCraftFile(Path, Catalog, Loaded, Error));
	IFileManager::Get().Delete(*Path);

	TestEqual(TEXT("name"), FString(UTF8_TO_TCHAR(Loaded.name.c_str())), FString(TEXT("Round Trip Test")));
	TestEqual(TEXT("part count"), static_cast<int32>(Loaded.parts.size()), static_cast<int32>(Craft.parts.size()));
	if (Loaded.parts.size() == Craft.parts.size())
	{
		double WorstPosition = 0.0, WorstRotation = 0.0;
		bool bSame = true;
		for (size_t Index = 0; Index < Craft.parts.size(); ++Index)
		{
			const vessel::CraftPart& A = Craft.parts[Index];
			const vessel::CraftPart& B = Loaded.parts[Index];
			WorstPosition = FMath::Max(WorstPosition, astro::Distance(A.position, B.position));
			WorstRotation = FMath::Max(WorstRotation, astro::Distance(A.rotation.Rotate({1.0, 2.0, 3.0}), B.rotation.Rotate({1.0, 2.0, 3.0})));
			bSame &= A.definition == B.definition && A.parent == B.parent && A.stage == B.stage && A.symmetryGroup == B.symmetryGroup &&
					 A.surfaceAttached == B.surfaceAttached && A.diameter == B.diameter && A.length == B.length;
		}
		TestTrue(TEXT("structure, stages, symmetry and sizes survive"), bSame);
		TestTrue(FString::Printf(TEXT("positions survive (worst %.3g m)"), WorstPosition), WorstPosition < 1e-6);
		TestTrue(FString::Printf(TEXT("rotations survive (worst %.3g)"), WorstRotation), WorstRotation < 1e-6);
	}
	const vessel::VesselModel Before(Catalog, Craft);
	const vessel::VesselModel After(Catalog, Loaded);
	TestTrue(TEXT("same mass after reload"), FMath::IsNearlyEqual(Before.ComputeMassProperties().mass, After.ComputeMassProperties().mass, 1e-6));
	TestTrue(TEXT("procedural tank holds ~231 t"),
		FMath::IsNearlyEqual(After.ResourceTotal(vessel::Resource::LOX) + After.ResourceTotal(vessel::Resource::RP1), 3.141592653589793 * 1.85 * 1.85 * 22.5 * 0.95 * 3.56 / (2.56 / 1141.0 + 1.0 / 820.0), 1.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHangarBuildSaveLaunchTest, "PlanetSim.Hangar.BuildSaveAndLaunch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHangarBuildSaveLaunchTest::RunTest(const FString& Parameters)
{
	static const FString CraftName = TEXT("_HangarTest");
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		APlanetSimGameMode::TravelToHangar(&Director, FString());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FHangarStep(this, [this](AHangarDirector& Hangar) {
		Hangar.NewCraft();
		TestTrue(TEXT("empty craft"), Hangar.GetCraft().parts.empty());

		// Build Orbiter 2 from scratch, one part at a time, the way the mouse does.
		struct FStep
		{
			const TCHAR* Part;
			int32 Parent;
			const TCHAR* ParentNode;
			const TCHAR* Node;
		};
		const FStep Steps[] = {
			{TEXT("pod_c1"), INDEX_NONE, TEXT(""), TEXT("")},
			{TEXT("tank_kt37_10"), 0, TEXT("bottom"), TEXT("top")},
			{TEXT("engine_kv980"), 1, TEXT("bottom"), TEXT("top")},
			{TEXT("decoupler_sd37"), 2, TEXT("bottom"), TEXT("top")},
			{TEXT("tank_kt37_36"), 3, TEXT("bottom"), TEXT("top")},
			{TEXT("engine_kl9"), 4, TEXT("bottom"), TEXT("top")},
		};
		for (const FStep& Step : Steps)
		{
			Hangar.HoldNewPart(Step.Part);
			TestTrue(FString::Printf(TEXT("holding %s"), Step.Part), Hangar.IsHolding());
			TestTrue(FString::Printf(TEXT("attached %s"), Step.Part), Hangar.AttachHeldToNode(Step.Parent, Step.ParentNode, Step.Node));
		}
		const vessel::Craft& Craft = Hangar.GetCraft();
		TestEqual(TEXT("six parts"), static_cast<int32>(Craft.parts.size()), 6);
		TestEqual(TEXT("booster cluster fires first"), Craft.parts[5].stage, 0);
		TestEqual(TEXT("upper engine fires second"), Craft.parts[2].stage, 1);
		TestEqual(TEXT("decoupler fires with the upper engine"), Craft.parts[3].stage, 1);
		TestEqual(TEXT("no warnings"), Hangar.GetWarnings().Num(), 0);
		TestTrue(FString::Printf(TEXT("mass %.0f kg"), Hangar.GetTotalMass()), FMath::IsNearlyEqual(Hangar.GetTotalMass(), 510700.0, 1.0));
		if (TestEqual(TEXT("two stages analysed"), Hangar.GetStagesVacuum().Num(), 2))
		{
			TestTrue(TEXT("booster delta-v"), FMath::IsNearlyEqual(Hangar.GetStagesVacuum()[0].deltaV, astro::DeltaV(311.0, 510700.0, 130700.0), 1.0));
		}

		// Undo removes the last part; redo brings it back.
		Hangar.Undo();
		TestEqual(TEXT("undo"), static_cast<int32>(Hangar.GetCraft().parts.size()), 5);
		Hangar.Redo();
		TestEqual(TEXT("redo"), static_cast<int32>(Hangar.GetCraft().parts.size()), 6);

		Hangar.SetCraftName(CraftName);
		FString Error;
		TestTrue(TEXT("saved"), Hangar.SaveCraft(Error));
		TestTrue(TEXT("file exists"), FPaths::FileExists(PlanetSim::GetCraftPath(CraftName)));
		TestTrue(TEXT("listed"), PlanetSim::ListSavedCrafts().Contains(CraftName));
		Hangar.Launch();
		return true;
	}));
	// Flight with the craft we just built.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		if (Vessel->GetVesselName() != CraftName)
		{
			return false;  // still the old world
		}
		TestEqual(TEXT("launched with six parts"), Vessel->GetModel().PartCount(), 6);
		TestTrue(TEXT("full launch mass"), FMath::IsNearlyEqual(Vessel->GetMassProperties().mass, 510700.0, 1.0));
		TestTrue(TEXT("on the pad"), Director.GetActiveVesselAltitude() < 60.0 && Director.GetActiveVesselSurfaceSpeed() < 0.5);
		IFileManager::Get().Delete(*PlanetSim::GetCraftPath(CraftName));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
