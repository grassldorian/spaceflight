// Phase 9 tests: the physics behind the shock diamonds, the propellant looks, part
// texture coordinates and finishes, and the graphics presets. (Terrain detail
// coordinates are checked in the standalone TerrainCore tests.)
#include "FlightTestUtils.h"

#include "Misc/AutomationTest.h"

#include "Flight/QualitySettings.h"
#include "FX/FxMath.h"
#include "Vessels/PartMeshBuilder.h"
#include "Vessels/VesselData.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShockCellTest, "PlanetSim.Visual.ShockCells",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FShockCellTest::RunTest(const FString& Parameters)
{
	using namespace PlanetSimFx;
	// A kerosene booster engine: Isp 282 s at sea level, 311 s in vacuum.
	const double Exit = ExitPressure(282.0, 311.0);
	TestTrue(FString::Printf(TEXT("a sea-level engine exits near 40 kPa (%.0f)"), Exit), Exit > 30000.0 && Exit < 55000.0);
	TestTrue(TEXT("a vacuum engine exits far lower"), ExitPressure(210.0, 348.0) < 15000.0);

	const double Radius = 0.5;  // 1 m nozzle
	const FPlumeShape SeaLevel = PlumeShape(Radius, 101325.0, 1.0, EPropellantKind::Kerolox, Exit);
	const FPlumeShape TenKm = PlumeShape(Radius, 26500.0, 1.0, EPropellantKind::Kerolox, Exit);
	const FPlumeShape TwentyKm = PlumeShape(Radius, 5500.0, 1.0, EPropellantKind::Kerolox, Exit);
	const FPlumeShape Vacuum = PlumeShape(Radius, 0.0, 1.0, EPropellantKind::Kerolox, Exit);
	AddInfo(FString::Printf(TEXT("cells every %.2f / %.2f / %.2f m at 0 / 10 / 20 km; visibility %.2f / %.2f / %.2f; Mach disk %.2f / %.2f"),
		SeaLevel.CellSpacing, TenKm.CellSpacing, TwentyKm.CellSpacing, SeaLevel.CellVisibility, TenKm.CellVisibility, TwentyKm.CellVisibility,
		SeaLevel.MachDisk, TwentyKm.MachDisk));

	// Pack and Tam: about two to three exit diameters apart at liftoff.
	TestTrue(TEXT("tight cells at sea level"), SeaLevel.CellSpacing > 1.5 && SeaLevel.CellSpacing < 3.5);
	TestTrue(TEXT("several cells at sea level"), SeaLevel.Diamonds >= 3 && SeaLevel.CellVisibility > 0.95);
	TestTrue(TEXT("the jet contracts when overexpanded"), SeaLevel.JetRadius < Radius);
	TestTrue(TEXT("the cells stretch with altitude"), TenKm.CellSpacing > 1.6 * SeaLevel.CellSpacing && TwentyKm.CellSpacing > 3.0 * SeaLevel.CellSpacing);
	TestTrue(TEXT("and fade as the jet balloons"), TwentyKm.CellVisibility < 0.5 && TwentyKm.CellVisibility < TenKm.CellVisibility);
	TestTrue(TEXT("none in vacuum"), Vacuum.Diamonds == 0 && Vacuum.CellSpacing == 0.0 && Vacuum.CellVisibility == 0.0);
	TestTrue(TEXT("Mach disks in the overexpanded jet at liftoff, not high up"), SeaLevel.MachDisk > 0.8 && TwentyKm.MachDisk == 0.0);
	TestTrue(TEXT("throttling down overexpands the jet further"),
		PlumeShape(Radius, 101325.0, 0.5, EPropellantKind::Kerolox, Exit).PressureRatio < SeaLevel.PressureRatio);

	const FPlumeLook Kerosene = PlumeLook(EPropellantKind::Kerolox);
	const FPlumeLook Hydrogen = PlumeLook(EPropellantKind::Hydrolox);
	const FPlumeLook Solid = PlumeLook(EPropellantKind::Solid);
	TestTrue(TEXT("hydrogen's flame is nearly invisible, its shocks bright"),
		Hydrogen.FlameStrength < 0.3 * Kerosene.FlameStrength && Hydrogen.ShockStrength > Kerosene.ShockStrength);
	TestTrue(TEXT("kerosene is sooty, hydrogen is not"), Kerosene.Soot > 0.5 && Hydrogen.Soot == 0.0);
	TestTrue(TEXT("a solid motor is the brightest and hides its cells"), Solid.FlameStrength > Kerosene.FlameStrength && Solid.ShockStrength < 0.3);
	TestTrue(TEXT("hydrogen burns blue"), Hydrogen.Flame.B > Hydrogen.Flame.R);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartSurfaceTest, "PlanetSim.Visual.PartUVsAndFinishes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPartSurfaceTest::RunTest(const FString& Parameters)
{
	vessel::PartCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("catalogue loads"), PlanetSim::LoadPartCatalogFile(FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Parts"), TEXT("core_parts.json")), Catalog, Error)))
	{
		AddError(Error);
		return false;
	}
	// A plain 3.7 m cylinder 10 m tall.
	vessel::PartDefinition Tank;
	Tank.profile = {{-5.0, 1.85}, {5.0, 1.85}};
	const PlanetSim::FPartMesh Mesh = PlanetSim::BuildPartMesh(Tank, astro::Vec3d(), astro::Quatd(), 32);
	TestEqual(TEXT("one UV per vertex"), Mesh.UVs.Num(), Mesh.Vertices.Num());
	TestEqual(TEXT("one tangent per vertex"), Mesh.Tangents.Num(), Mesh.Vertices.Num());
	// The side band comes first: pairs of (bottom, top) vertices around the circle.
	const double Turn = Mesh.UVs[2 * 32].X - Mesh.UVs[0].X;
	TestTrue(FString::Printf(TEXT("u wraps an even number of metres near the circumference (%.1f)"), Turn),
		FMath::IsNearlyEqual(FMath::Fmod(Turn, 2.0), 0.0, 1e-6) && FMath::Abs(Turn - 2.0 * UE_DOUBLE_PI * 1.85) < 2.0);
	TestTrue(TEXT("v runs along the profile in metres"), FMath::IsNearlyEqual(Mesh.UVs[1].Y - Mesh.UVs[0].Y, 10.0, 1e-6));
	double WorstDot = 0.0;
	for (int32 Index = 0; Index < 2 * 33; ++Index)
	{
		WorstDot = FMath::Max(WorstDot, FMath::Abs(FVector::DotProduct(Mesh.Tangents[Index].TangentX, Mesh.Normals[Index])));
	}
	TestTrue(TEXT("tangents lie in the surface"), WorstDot < 1e-6);

	// Finishes: explicit in the catalogue, or picked from the part's modules.
	const vessel::PartDefinition* Shield = Catalog.Find("heatshield_h37");
	const vessel::PartDefinition* Engine = Catalog.Find("engine_kl9");
	const vessel::PartDefinition* Hydrogen = Catalog.Find("tank_proc_hydrolox");
	if (TestNotNull(TEXT("parts exist"), Shield) && TestNotNull(TEXT("engine"), Engine) && TestNotNull(TEXT("tank"), Hydrogen))
	{
		TestEqual(TEXT("heat shields are ablator"), PlanetSim::PartFinish(*Shield), FString(TEXT("ablator")));
		TestEqual(TEXT("engines are metal"), PlanetSim::PartFinish(*Engine), FString(TEXT("metal")));
		TestEqual(TEXT("hydrogen tanks wear foam"), PlanetSim::PartFinish(*Hydrogen), FString(TEXT("foam")));
		vessel::PartDefinition Unset = *Shield;
		Unset.finish.clear();
		TestEqual(TEXT("a shield without a finish still gets ablator"), PlanetSim::PartFinish(Unset), FString(TEXT("ablator")));
		Tank.finish.clear();
		TestEqual(TEXT("anything else is painted"), PlanetSim::PartFinish(Tank), FString(TEXT("paint")));
	}
	for (const vessel::PartDefinition& Definition : Catalog.Parts())
	{
		TestNotNull(*FString::Printf(TEXT("%hs has a material"), Definition.id.c_str()), PlanetSim::PartMaterial(Definition));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQualityPresetTest, "PlanetSim.Visual.QualityPresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FQualityPresetTest::RunTest(const FString& Parameters)
{
	const int32 Saved = PlanetSimQuality::GetLevel();
	PlanetSimQuality::SetLevel(1);
	TestEqual(TEXT("Medium"), FString(PlanetSimQuality::LevelName(PlanetSimQuality::GetLevel())), FString(TEXT("Medium")));
	const int32 MediumSteps = PlanetSimQuality::VolumeSteps();
	TestFalse(TEXT("no heat haze on Medium"), PlanetSimQuality::HeatHaze());
	PlanetSimQuality::SetLevel(3);
	TestTrue(TEXT("Epic marches more steps"), PlanetSimQuality::VolumeSteps() > MediumSteps);
	TestTrue(TEXT("Epic has heat haze"), PlanetSimQuality::HeatHaze());
	PlanetSimQuality::SetLevel(9);
	TestEqual(TEXT("levels clamp"), PlanetSimQuality::GetLevel(), 3);
	PlanetSimQuality::SetLevel(Saved);
	return true;
}

#endif
