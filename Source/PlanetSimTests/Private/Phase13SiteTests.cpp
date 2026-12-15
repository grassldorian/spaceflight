// Phase 13 tests: the launch complex. Its layout reads and every model in it exists with detail
// levels; the service tower and its arms suit the vessel on the pad, let go at liftoff and are clear
// of it as it climbs; the ground under the space center is flat and dry.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "FX/VesselFxComponent.h"
#include "Planets/LaunchPadActor.h"
#include "Planets/Runway.h"
#include "Planets/SiteActor.h"
#include "Terrain/Terrain.h"
#include "Universe/AstroConversions.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase13TestsPrivate
{
	UStaticMesh* FindModel(const FString& Model)
	{
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/PlanetSim/Site/SM_Site_%s.SM_Site_%s"), *Model, *Model), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	struct FPiece
	{
		FBox Box;  // in the site's space (cm)
		double FromMiddle;  // how near its own box comes to the line up through the pad's middle (m)
	};

	// Every instance of a model.
	TArray<FPiece> FindPieces(const ASiteActor& Site, const TCHAR* Model)
	{
		TArray<FPiece> Pieces;
		TInlineComponentArray<UInstancedStaticMeshComponent*> Components(&Site);
		for (const UInstancedStaticMeshComponent* Component : Components)
		{
			if (Component->GetStaticMesh() && Component->GetStaticMesh()->GetName() == FString(TEXT("SM_Site_")) + Model)
			{
				for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
				{
					FTransform Transform;
					Component->GetInstanceTransform(Index, Transform, false);
					const FBox Local = Component->GetStaticMesh()->GetBoundingBox();
					FPiece& Piece = Pieces.Add_GetRef({Local.TransformBy(Transform), 1e9});
					for (double Z = Piece.Box.Min.Z; Z <= Piece.Box.Max.Z; Z += 5.0)
					{
						const FVector On = Transform.InverseTransformPosition(FVector(0.0, 0.0, Z));
						Piece.FromMiddle = FMath::Min(Piece.FromMiddle, FVector::Dist(On, Local.GetClosestPointTo(On)) / 100.0);
					}
				}
			}
		}
		return Pieces;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSiteLayoutTest, "PlanetSim.Site.LayoutAndModels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSiteLayoutTest::RunTest(const FString& Parameters)
{
	FSiteLayout Layout;
	FString Error;
	TestFalse(TEXT("no JSON is an error"), FSiteLayout::Parse(TEXT("{"), Layout, Error));
	TestFalse(TEXT("no models is an error"), FSiteLayout::Parse(TEXT("{\"models\": []}"), Layout, Error));
	TestTrue(TEXT("a row is spread out"), FSiteLayout::Parse(
		TEXT("{\"models\": [{\"model\": \"A\", \"at\": [1, 2, 3], \"yaw\": 90}], \"rows\": [{\"model\": \"B\", \"from\": [0, 0], \"to\": [0, 30], \"spacing\": 6}]}"), Layout, Error));
	if (TestEqual(TEXT("one model and five of a row"), Layout.Pieces.Num(), 6))
	{
		TestEqual(TEXT("where it stands"), Layout.Pieces[0].Place, FVector(1.0, 2.0, 3.0));
		TestEqual(TEXT("the row runs north"), Layout.Pieces[5].Place, FVector(0.0, 24.0, 0.0));
		TestTrue(TEXT("and its pieces turn that way"), FMath::IsNearlyEqual(Layout.Pieces[5].Yaw, 90.0));
	}

	if (!TestTrue(TEXT("the Cape's layout loads"), FSiteLayout::Load(TEXT("cape"), Layout, Error)))
	{
		AddError(Error);
		return false;
	}
	TSet<FString> Models = {TEXT("TowerBase"), TEXT("TowerStorey"), TEXT("TowerTop"), TEXT("CrewArm"), TEXT("CrewArmEnd"), TEXT("UmbilicalArm"), TEXT("UmbilicalEnd"),
		TEXT("HoldDown"), TEXT("HoldDownBase")};
	for (const FSitePiece& Piece : Layout.Pieces)
	{
		Models.Add(Piece.Model);
	}
	for (const FSitePiece& Plant : Layout.Plants)
	{
		Models.Add(Plant.Model);
	}
	TestTrue(FString::Printf(TEXT("%d plants grow there"), Layout.Plants.Num()), Layout.Plants.Num() > 1000 && Layout.Plants.Num() < 20000);
	int32 Triangles = 0;
	for (const FString& Name : Models)
	{
		const UStaticMesh* Model = Phase13TestsPrivate::FindModel(Name);
		if (!TestNotNull(*FString::Printf(TEXT("%s has a model"), *Name), Model))
		{
			continue;
		}
		Triangles += Model->GetNumTriangles(0);
		// The runway's paving is flat and painted: thinned out, it would lose its marks, so it has only the one.
		TestTrue(FString::Printf(TEXT("%s: has detail levels"), *Name), Model->GetNumLODs() >= 3 || Name.StartsWith(TEXT("Runway")));
		for (const FStaticMaterial& Slot : Model->GetStaticMaterials())
		{
			TestNotNull(*FString::Printf(TEXT("%s: slot %s has a material"), *Name, *Slot.MaterialSlotName.ToString()), Slot.MaterialInterface.Get());
		}
	}
	AddInfo(FString::Printf(TEXT("%d models, %d triangles, %d pieces"), Models.Num(), Triangles, Layout.Pieces.Num()));
	// Metres, the right way up: the tallest is the assembly building, its doors facing east to the pad.
	if (const UStaticMesh* Vab = Phase13TestsPrivate::FindModel(TEXT("Vab")))
	{
		const double Height = Vab->GetBoundingBox().Max.Z / 100.0;
		TestTrue(FString::Printf(TEXT("the assembly building is %.0f m high"), Height), Height > 120.0 && Height < 200.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSiteArmsTest, "PlanetSim.Site.TowerSuitsTheVesselAndLetsGo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSiteArmsTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		using namespace Phase13TestsPrivate;
		AVessel* Vessel = Director.GetActiveVesselActor();
		const ASiteActor* Site = Director.GetSite();
		if (!TestNotNull(TEXT("the site exists"), Site))
		{
			return true;
		}
		TestFalse(TEXT("and is shown"), Site->IsHidden());
		TestEqual(TEXT("the arms hold the vessel"), Site->GetRetraction(), 0.0);
		const double Top = ALaunchPadActor::TopHeight + Vessel->GetModel().MaxZ() - Vessel->GetModel().MinZ();
		TestTrue(FString::Printf(TEXT("the tower (%.0f m) is as high as the vessel (%.0f m)"), Site->GetTowerTop(), Top),
			Site->GetTowerTop() > Top && Site->GetTowerTop() < Top + 15.0);
		TestEqual(TEXT("umbilicals at both tanks"), Site->GetUmbilicalCount(), 2);
		TestEqual(TEXT("one crew arm"), FindPieces(*Site, TEXT("CrewArmEnd")).Num(), 1);
		TestEqual(TEXT("four hold-down arms"), FindPieces(*Site, TEXT("HoldDownBase")).Num(), 4);
		// The arms reach the hull without going into it.
		for (const FPiece& End : FindPieces(*Site, TEXT("UmbilicalEnd")))
		{
			TestTrue(FString::Printf(TEXT("an umbilical ends %.2f m from the middle"), End.FromMiddle), End.FromMiddle > 1.2 && End.FromMiddle < 2.6);
		}
		for (const FPiece& Arm : FindPieces(*Site, TEXT("HoldDown")))
		{
			TestTrue(FString::Printf(TEXT("a hold-down arm reaches to %.2f m from the middle"), Arm.FromMiddle), Arm.FromMiddle > 1.2 && Arm.FromMiddle < 2.1);
		}
		double Above = 0.0, Aside = 0.0;
		TestTrue(TEXT("the pad is here"), Director.GetPadClearance(*Vessel, Above, Aside));
		TestTrue(FString::Printf(TEXT("it stands on the pad (%.2f m above, %.2f m aside)"), Above, Aside), FMath::Abs(Above) < 0.1 && Aside < 0.2);
		TestEqual(TEXT("both tanks' oxygen boils off"), Vessel->GetFx()->GetVentingTankCount(), 2);
		TestFalse(TEXT("the deluge is off"), Vessel->GetFx()->IsDelugeOn());
		for (int32 Index = 0; Index < ASiteActor::DelugeNozzles; ++Index)
		{
			FVector Place, Way;
			Site->GetDelugeNozzle(Index, Place, Way);
			const FVector Local = Site->GetActorTransform().InverseTransformPosition(Place) * 0.01;
			TestTrue(FString::Printf(TEXT("a nozzle stands on the launch table (%.1f %.1f %.1f)"), Local.X, Local.Y, Local.Z),
				FMath::Max(FMath::Abs(Local.X), FMath::Abs(Local.Y)) > 4.0 && Local.Size2D() < 9.5 && FMath::IsWithin(Local.Z - ALaunchPadActor::TopHeight, 1.0, 2.0));
			TestTrue(TEXT("and points at its middle"), FVector::DotProduct(Way, (Site->GetActorLocation() - Place).GetSafeNormal2D()) > 0.99
				|| FVector::DotProduct(Site->GetActorTransform().InverseTransformVectorNoScale(Way), -Local.GetSafeNormal2D()) > 0.99);
		}
		TestTrue(TEXT("held"), Director.IsHeldByPad(*Vessel));
		Vessel->ActivateNextStage();
		Vessel->SetThrottle(1.0f);
		return true;
	}));
	// The arms hold it while the engines come up, then let go.
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const AVessel* Vessel = Director.GetActiveVesselActor();
		const double Full = Vessel->GetModel().AvailableThrust(101325.0, 1.0);
		if (Vessel->GetCurrentThrust() < 0.3 * Full)
		{
			return false;
		}
		double Above = 0.0, Aside = 0.0;
		Director.GetPadClearance(*Vessel, Above, Aside);
		TestTrue(FString::Printf(TEXT("at %.0f%% of its thrust it is held down (%.2f m above)"), 100.0 * Vessel->GetCurrentThrust() / Full, Above),
			Vessel->IsHeldDown() && FMath::Abs(Above) < 0.1 && Director.GetSite()->GetRetraction() == 0.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const AVessel* Vessel = Director.GetActiveVesselActor();
		if (Vessel->IsHeldDown())
		{
			return false;
		}
		TestEqual(TEXT("let go at full thrust"), Vessel->GetEngineStart().liquid, 1.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		using namespace Phase13TestsPrivate;
		const ASiteActor* Site = Director.GetSite();
		AVessel* Vessel = Director.GetActiveVesselActor();
		double Above = 0.0, Aside = 0.0;
		Director.GetPadClearance(*Vessel, Above, Aside);
		TestTrue(FString::Printf(TEXT("it climbed (%.0f m)"), Above), Above > 10.0);
		TestTrue(TEXT("the deluge is on"), Vessel->GetFx()->IsDelugeOn());
		TestEqual(TEXT("the vents have shut"), Vessel->GetFx()->GetVentingTankCount(), 0);
		if (Above < 1.0 || Site->GetRetraction() < 1.0)
		{
			return Site->GetRetraction() >= 1.0;
		}
		for (const TCHAR* Name : {TEXT("UmbilicalEnd"), TEXT("CrewArmEnd"), TEXT("HoldDown")})
		{
			for (const FPiece& Piece : FindPieces(*Site, Name))
			{
				TestTrue(FString::Printf(TEXT("%s is %.2f m from the middle, out of the way"), Name, Piece.FromMiddle), Piece.FromMiddle > 1.9);
			}
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSiteMoundTest, "PlanetSim.Site.MoundIsSolid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSiteMoundTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		Director.GetActiveVesselActor()->PsCraft(TEXT("Lander"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [](AUniverseDirector& Director) {
		Director.GetActiveVesselActor()->PsSite(25.0f, 25.0f, 16.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const AVessel* Vessel = Director.GetActiveVesselActor();
		double Above = 0.0, Aside = 0.0;
		if (TestTrue(TEXT("the pad is here"), Director.GetPadClearance(*Vessel, Above, Aside)))
		{
			TestTrue(FString::Printf(TEXT("it fell on the hardstand, 2 m below the launch table's top (%.2f m), %.0f m from its middle"), Above, Aside),
				FMath::IsWithin(Above, -2.7, -1.3) && FMath::IsWithin(Aside, 30.0, 42.0));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSiteGroundTest, "PlanetSim.Site.GroundIsFlatAndDry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSiteGroundTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		const ASiteActor* Site = Director.GetSite();
		const terrain::TerrainModel* Terrain = Director.GetTerrain(astro::BodyId::Earth);
		if (!Site || !Terrain)
		{
			AddError(TEXT("no site or no terrain"));
			return true;
		}
		for (const FSitePiece& Piece : Site->GetLayout().Pieces)
		{
			// Most of it on the sea-level ground round the pad; the runway's pieces along it, on its own level.
			const astro::Vec3d Place = Piece.bOnRunway
				? PlanetSim::Runway::Place(Piece.Place.X, Piece.Place.Y)
				: Site->GetBodyFixedPosition() + Site->GetBodyFixedAxes() * astro::Vec3d(Piece.Place.X, Piece.Place.Y, 0.0);
			const double Height = Terrain->SurfaceHeight(Place.Normalized(), 0.0) - (Piece.bOnRunway ? PlanetSim::Runway::Height : 0.0);
			if (FMath::Abs(Height) > 0.01 || Terrain->IsWater(Place.Normalized()))
			{
				AddError(FString::Printf(TEXT("%s at %.0f, %.0f: the ground is %.2f m high%s"), *Piece.Model, Piece.Place.X, Piece.Place.Y, Height,
					Terrain->IsWater(Place.Normalized()) ? TEXT(", and water") : TEXT("")));
			}
		}
		int32 Wrong = 0;
		for (const FSitePiece& Plant : Site->GetLayout().Plants)
		{
			const astro::Vec3d Place = Site->GetBodyFixedPosition() + Site->GetBodyFixedAxes() * astro::Vec3d(Plant.Place.X, Plant.Place.Y, 0.0);
			Wrong += FMath::Abs(Terrain->SurfaceHeight(Place.Normalized(), 0.0)) > 0.05 || Terrain->IsWater(Place.Normalized()) ? 1 : 0;
		}
		TestEqual(TEXT("plants in the air or in the water"), Wrong, 0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
