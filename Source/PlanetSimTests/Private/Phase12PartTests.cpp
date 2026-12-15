// Phase 12 tests: the parts' looks. Every fixed part has a model that fits the profile its physics
// uses, with detail levels; tanks, adapters and noses are built with their structure on; the
// interstage hides the upper engine on the pad and leaves with the lower stage; legs slide and
// parachutes fill. Also the sunlight each place gets and where the aurora can be seen from.
#include "FlightTestUtils.h"

#include "Tests/AutomationEditorCommon.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Planets/AuroraActor.h"
#include "ProceduralMeshComponent.h"
#include "Astro/Constants.h"
#include "Universe/AstroConversions.h"
#include "Vessels/CanopyMesh.h"
#include "Vessels/PartMeshBuilder.h"
#include "Vessels/PartModels.h"
#include "Vessels/VesselData.h"
#include "Weather/Aurora.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace FlightTestUtils;

namespace Phase12TestsPrivate
{
	bool LoadCatalog(vessel::PartCatalog& Catalog, FString& Error)
	{
		return PlanetSim::LoadPartCatalogFile(FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Parts"), TEXT("core_parts.json")), Catalog, Error);
	}

	int32 CountModels(const AVessel& Vessel)
	{
		TInlineComponentArray<UStaticMeshComponent*> Components(&Vessel);
		int32 Count = 0;
		for (const UStaticMeshComponent* Component : Components)
		{
			Count += Component->GetStaticMesh() && Component->GetStaticMesh()->GetName().StartsWith(TEXT("SM_")) ? 1 : 0;
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartModelsTest, "PlanetSim.Parts.ModelsFitTheirProfiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPartModelsTest::RunTest(const FString& Parameters)
{
	vessel::PartCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("catalogue loads"), Phase12TestsPrivate::LoadCatalog(Catalog, Error)))
	{
		AddError(Error);
		return false;
	}
	int32 Models = 0;
	for (const vessel::PartDefinition& Definition : Catalog.Parts())
	{
		const FString Id = UTF8_TO_TCHAR(Definition.id.c_str());
		const UStaticMesh* Model = PlanetSim::FindPartModel(Definition);
		const bool bBuilt = Definition.procedural || (Definition.tank && !Definition.engine && !Definition.heatShield);
		TestEqual(FString::Printf(TEXT("%s: a model or a built surface"), *Id), Model != nullptr, !bBuilt);
		if (!Model)
		{
			continue;
		}
		++Models;
		// Metres, the right way up, about as wide as what collides.
		FBox Box = Model->GetBoundingBox();
		if (Definition.leg)
		{
			const UStaticMesh* Foot = PlanetSim::FindPartModel(Definition, TEXT("_foot"));
			if (TestNotNull(TEXT("a foot that slides"), Foot))
			{
				Box += Foot->GetBoundingBox();
			}
		}
		if (Definition.engine && Definition.engine->gimbalDeg > 0.0)
		{
			const UStaticMesh* Nozzle = PlanetSim::FindPartModel(Definition, TEXT("_gimbal"));
			if (TestNotNull(*FString::Printf(TEXT("%s: nozzles that swing"), *Id), Nozzle))
			{
				for (const astro::Vec3d& Axis : Definition.engine->NozzleAxes())
				{
					Box += Nozzle->GetBoundingBox().ShiftBy(PlanetSim::ToUnreal(Axis));
				}
				const double Pivot = Definition.engine->gimbalZ * 100.0;
				TestTrue(FString::Printf(TEXT("%s: about a point over the bell (%.0f cm; it is %.0f..%.0f)"), *Id, Pivot, Nozzle->GetBoundingBox().Min.Z, Nozzle->GetBoundingBox().Max.Z),
					Pivot > 0.0 && Pivot > 0.5 * (Nozzle->GetBoundingBox().Min.Z + Nozzle->GetBoundingBox().Max.Z) && Pivot < Definition.MaxZ() * 100.0);
			}
		}
		const double Radius = FMath::Max(FMath::Max(FMath::Abs(Box.Min.X), Box.Max.X), FMath::Max(FMath::Abs(Box.Min.Y), Box.Max.Y)) / 100.0;
		TestTrue(FString::Printf(TEXT("%s: %.2f..%.2f m high, the profile %.2f..%.2f"), *Id, Box.Min.Z / 100.0, Box.Max.Z / 100.0, Definition.MinZ(), Definition.MaxZ()),
			FMath::Abs(Box.Min.Z / 100.0 - Definition.MinZ()) < 0.45 && FMath::Abs(Box.Max.Z / 100.0 - Definition.MaxZ()) < 0.45);
		TestTrue(FString::Printf(TEXT("%s: %.2f m wide, the profile %.2f"), *Id, Radius, Definition.MaxRadius()),
			Radius > 0.75 * Definition.MaxRadius() && Radius < 1.15 * Definition.MaxRadius() + 0.35);
		TestTrue(FString::Printf(TEXT("%s: has detail levels"), *Id), Model->GetNumLODs() >= 3);
		for (const FStaticMaterial& Slot : Model->GetStaticMaterials())
		{
			TestNotNull(*FString::Printf(TEXT("%s: slot %s has a material"), *Id, *Slot.MaterialSlotName.ToString()), Slot.MaterialInterface.Get());
		}
	}
	TestEqual(TEXT("all fifteen fixed parts are modelled"), Models, 15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartStructureTest, "PlanetSim.Parts.TanksCarryTheirStructure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPartStructureTest::RunTest(const FString& Parameters)
{
	vessel::PartCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("catalogue loads"), Phase12TestsPrivate::LoadCatalog(Catalog, Error)))
	{
		AddError(Error);
		return false;
	}
	for (const vessel::PartDefinition& Base : Catalog.Parts())
	{
		if (!Base.procedural && !(Base.tank && !Base.engine && !Base.heatShield))
		{
			continue;
		}
		const FString Id = UTF8_TO_TCHAR(Base.id.c_str());
		const vessel::PartDefinition Definition = vessel::EffectiveDefinition(Base, vessel::CraftPart());
		const PlanetSim::FPartMesh Mesh = PlanetSim::BuildPartMesh(Definition, astro::Vec3d(), astro::Quatd());
		TestEqual(FString::Printf(TEXT("%s: a colour per vertex"), *Id), Mesh.Colors.Num(), Mesh.Vertices.Num());
		TestEqual(FString::Printf(TEXT("%s: a UV per vertex"), *Id), Mesh.UVs.Num(), Mesh.Vertices.Num());
		double Widest = 0.0, Lowest = 1e9, Highest = -1e9;
		int32 Backwards = 0;
		bool bFinite = true;
		for (int32 Index = 0; Index < Mesh.Vertices.Num(); ++Index)
		{
			const FVector& V = Mesh.Vertices[Index];
			Widest = FMath::Max(Widest, FVector2D(V).Size() / 100.0);
			Lowest = FMath::Min(Lowest, V.Z / 100.0);
			Highest = FMath::Max(Highest, V.Z / 100.0);
			bFinite &= !V.ContainsNaN() && !Mesh.Normals[Index].ContainsNaN() && FMath::IsNearlyEqual(Mesh.Normals[Index].Size(), 1.0, 1e-3);
		}
		for (int32 Index = 0; Index + 2 < Mesh.Triangles.Num(); Index += 3)
		{
			const FVector &A = Mesh.Vertices[Mesh.Triangles[Index]], &B = Mesh.Vertices[Mesh.Triangles[Index + 1]], &C = Mesh.Vertices[Mesh.Triangles[Index + 2]];
			const FVector Face = (B - C) ^ (A - C);
			Backwards += Face.SizeSquared() > 1e-6 && FVector::DotProduct(Face, Mesh.Normals[Mesh.Triangles[Index]]) < -1e-3 * Face.Size() ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("%s: normals are units"), *Id), bFinite);
		TestEqual(FString::Printf(TEXT("%s: triangles facing away from their normals"), *Id), Backwards, 0);
		TestTrue(FString::Printf(TEXT("%s: stays between its ends (%.2f..%.2f)"), *Id, Lowest, Highest), Lowest > Definition.MinZ() - 1e-3 && Highest < Definition.MaxZ() + 1e-3);
		TestTrue(FString::Printf(TEXT("%s: %.2f m wide on a radius of %.2f"), *Id, Widest, Definition.MaxRadius()),
			Widest >= Definition.MaxRadius() && Widest < 1.2 * Definition.MaxRadius() + 0.1);
		AddInfo(FString::Printf(TEXT("%s: %d triangles"), *Id, Mesh.Triangles.Num() / 3));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInterstageTest, "PlanetSim.Parts.InterstageLeavesWithTheLowerStage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FInterstageTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this](AUniverseDirector& Director) {
		AVessel* Vessel = Director.GetActiveVesselActor();
		TestEqual(TEXT("a section per part and one interstage"), Vessel->GetHull()->GetNumSections(), Vessel->GetModel().PartCount() + 1);
		TestEqual(TEXT("pod, decoupler, both engines and their ten swinging nozzles are models"), Phase12TestsPrivate::CountModels(*Vessel), 14);
		Director.PlaceActiveVesselInOrbit(120e3);
		Vessel->ActivateNextStage();
		Vessel->ActivateNextStage();
		TestEqual(TEXT("three parts left"), Vessel->GetModel().PartCount(), 3);
		TestEqual(TEXT("no interstage on the upper stage"), Vessel->GetHull()->GetNumSections(), 3);
		TestEqual(TEXT("pod, engine and its nozzle"), Phase12TestsPrivate::CountModels(*Vessel), 3);
		bool bFound = false;
		for (TActorIterator<AVessel> It(Vessel->GetWorld()); It; ++It)
		{
			if (*It != Vessel && It->GetModel().PartCount() == 3)
			{
				bFound = true;
				TestEqual(TEXT("the lower stage keeps it"), It->GetHull()->GetNumSections(), 4);
			}
		}
		TestTrue(TEXT("the lower stage exists"), bFound);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCanopyTest, "PlanetSim.Parts.CanopyFillsOnItsLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCanopyTest::RunTest(const FString& Parameters)
{
	constexpr double Radius = 17.5, Lines = 40.0;
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>();
	double LastWidth = 0.0;
	for (const double Inflation : {0.0, 0.5, 1.0})
	{
		PlanetSim::BuildCanopy(*Mesh, Radius, Lines, Inflation);
		TestEqual(TEXT("two cloths and the lines"), Mesh->GetNumSections(), 3);
		double Width = 0.0, Lowest = 1e9, Highest = 0.0;
		int32 Backwards = 0;
		bool bFinite = true;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FProcMeshSection& Section = *Mesh->GetProcMeshSection(Index);
			for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
			{
				bFinite &= !Vertex.Position.ContainsNaN() && !Vertex.Normal.ContainsNaN();
				Width = FMath::Max(Width, FVector2D(Vertex.Position).Size() / 100.0);
				Lowest = FMath::Min(Lowest, Vertex.Position.Z / 100.0);
				Highest = FMath::Max(Highest, Vertex.Position.Z / 100.0);
			}
			for (int32 Corner = 0; Corner + 2 < Section.ProcIndexBuffer.Num(); Corner += 3)
			{
				const FProcMeshVertex& A = Section.ProcVertexBuffer[Section.ProcIndexBuffer[Corner]];
				const FVector B = Section.ProcVertexBuffer[Section.ProcIndexBuffer[Corner + 1]].Position, C = Section.ProcVertexBuffer[Section.ProcIndexBuffer[Corner + 2]].Position;
				const FVector Face = (B - C) ^ (A.Position - C);
				Backwards += FVector::DotProduct(Face, A.Normal) < -1e-3 * Face.Size() ? 1 : 0;
			}
		}
		TestTrue(TEXT("finite"), bFinite);
		TestEqual(TEXT("triangles facing away from their normals"), Backwards, 0);
		TestTrue(FString::Printf(TEXT("wider as it fills: %.1f m after %.1f m"), Width, LastWidth), Width > LastWidth);
		TestTrue(FString::Printf(TEXT("hangs above where its lines meet (%.1f..%.1f m)"), Lowest, Highest), Lowest > 0.7 * Lines && Highest < Lines + 1.6 * Radius);
		LastWidth = Width;
	}
	TestTrue(FString::Printf(TEXT("open it is %.1f m in radius"), LastWidth), FMath::IsNearlyEqual(LastWidth, Radius, 0.1 * Radius));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLegsTest, "PlanetSim.Parts.LegsSlideOutNearTheGround",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLegsTest::RunTest(const FString& Parameters)
{
	StartFlight();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	TSharedRef<int32> Phase = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorStep(this, [this, Phase](AUniverseDirector& Director) {
		if (*Phase == 0)
		{
			AVessel* Old = Director.GetActiveVesselActor();
			TestFalse(TEXT("the orbiter has no legs"), Old->HasLegs());
			Old->PsCraft(TEXT("Lander"));
			*Phase = 1;
			return false;
		}
		AVessel* Vessel = Director.GetActiveVesselActor();
		if (!Vessel || !Vessel->HasLegs())
		{
			return false;
		}
		const double Deploy = [Vessel]() {
			for (int32 Index = 0; Index < Vessel->GetModel().PartCount(); ++Index)
			{
				if (Vessel->GetModel().Definition(Index).leg)
				{
					return Vessel->GetModel().GetCraft().parts[Index].legDeploy;
				}
			}
			return -1.0;
		}();
		if (*Phase == 1)
		{
			TestEqual(TEXT("it stands on its legs on the pad"), Deploy, 1.0);
			Director.PlaceActiveVesselInOrbit(120e3);
			Vessel->SetLegs(false);
			*Phase = 2;
			return false;
		}
		if (*Phase == 2 && Deploy <= 0.0)
		{
			TestFalse(TEXT("drawn in"), Vessel->AreLegsDown());
			Vessel->PsLandOn(TEXT("Moon"), 0.0f, 10.0f, 300.0f);
			*Phase = 3;
			return false;
		}
		return *Phase == 3 && Vessel->AreLegsDown() && Deploy >= 1.0;
	}, 90.0));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSunlightTest, "PlanetSim.Visual.SunlightIsWhiteInSpace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSunlightTest::RunTest(const FString& Parameters)
{
	// The engine's shortcut dims and reddens all sunlight as at the top of the planet (world Z up).
	const AUniverseDirector* Defaults = GetDefault<AUniverseDirector>();
	const UDirectionalLightComponent* Sun = Defaults->FindComponentByClass<UDirectionalLightComponent>();
	const USkyAtmosphereComponent* Sky = Defaults->FindComponentByClass<USkyAtmosphereComponent>();
	if (!TestNotNull(TEXT("a sun"), Sun) || !TestNotNull(TEXT("a sky"), Sky))
	{
		return false;
	}
	TestTrue(TEXT("each place has its own sunlight"), Sun->bPerPixelAtmosphereTransmittance);
	// What is under the sky's sphere is in shadow: it has to be lower than any land.
	TestTrue(TEXT("the sky's sphere lies under the Dead Sea's shore"), Sky->BottomRadius < astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0 - 0.43);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAuroraVisibilityTest, "PlanetSim.Visual.AuroraOnlyWhereItCouldBeSeen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FAuroraVisibilityTest::RunTest(const FString& Parameters)
{
	auto At = [](double Latitude, double Longitude, double AltitudeKm) {
		const double B = FMath::DegreesToRadians(Latitude), L = FMath::DegreesToRadians(Longitude);
		return (astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0 + AltitudeKm) / astro::kAirScale * FVector(FMath::Cos(B) * FMath::Cos(L), FMath::Cos(B) * FMath::Sin(L), FMath::Sin(B));
	};
	const FVector Midnight = -At(0.0, 105.0, 0.0).GetSafeNormal();  // the Sun over the other side
	TestTrue(TEXT("northern Siberia at midnight"), AAuroraActor::CouldBeSeen(At(72.0, 105.0, 0.1), Midnight, 0.5));
	TestFalse(TEXT("not at noon there"), AAuroraActor::CouldBeSeen(At(72.0, 105.0, 0.1), -Midnight, 0.5));
	TestFalse(TEXT("not at the equator at midnight"), AAuroraActor::CouldBeSeen(At(0.0, 105.0, 0.1), Midnight, 0.5));
	TestTrue(TEXT("in the south too"), AAuroraActor::CouldBeSeen(At(-66.0, 105.0, 0.1), Midnight, 0.5));
	TestTrue(TEXT("from any low orbit"), AAuroraActor::CouldBeSeen(At(0.0, 105.0, 400.0), Midnight, 0.5));
	TestFalse(TEXT("not from the Moon's distance"), AAuroraActor::CouldBeSeen(At(0.0, 105.0, 380000.0), Midnight, 0.5));
	// A great storm brings it to where a quiet night has none. On a planet a fifth of Earth's size the
	// curtains' tops clear the horizon from 31 degrees away (18 on Earth), so that is further south.
	const FVector Between = At(38.0, 105.0, 0.1);
	TestTrue(TEXT("storms reach further from the pole"), weather::AuroraColatitudeDeg(1.0, 1.0) > weather::AuroraColatitudeDeg(0.2, 1.0) + 5.0);
	TestFalse(TEXT("quiet: not at 38 degrees on this side"), AAuroraActor::CouldBeSeen(Between, Midnight, 0.1));
	TestTrue(TEXT("a great storm: low in the north there"), AAuroraActor::CouldBeSeen(Between, Midnight, 1.0));
	return true;
}

#endif
