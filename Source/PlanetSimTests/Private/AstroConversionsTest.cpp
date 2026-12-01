#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "Astro/Vec3d.h"
#include "Universe/AstroConversions.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAstroConversionsTest, "PlanetSim.Universe.AstroConversions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FAstroConversionsTest::RunTest(const FString& Parameters)
{
	const astro::Vec3d A(1.5, -2.25, 3.0);
	const FVector U = PlanetSim::ToUnreal(A);
	TestTrue(TEXT("metres become centimetres with Y mirrored"), U.Equals(FVector(150.0, 225.0, 300.0), 1e-12));
	TestTrue(TEXT("vector round trip"), (PlanetSim::ToAstro(U) - A).Length() < 1e-12);

	// Rotating in AstroCore and converting must equal converting and rotating in Unreal.
	const astro::Quatd Q = astro::Quatd::FromAxisAngle(astro::Vec3d(0.3, -0.5, 0.8), 1.1);
	const FQuat UQ = PlanetSim::ToUnreal(Q);
	const FVector Expected = PlanetSim::ToUnreal(Q.Rotate(A));
	const FVector Actual = UQ.RotateVector(U);
	TestTrue(FString::Printf(TEXT("rotation commutes with conversion (%s vs %s)"), *Actual.ToString(), *Expected.ToString()),
		Actual.Equals(Expected, 1e-9));
	TestTrue(TEXT("quaternion is unit length"), FMath::IsNearlyEqual(UQ.Size(), 1.0, 1e-12));

	const astro::Quatd QBack = PlanetSim::ToAstro(UQ);
	TestTrue(TEXT("quaternion round trip"),
		FMath::IsNearlyEqual(QBack.w, Q.w, 1e-12) && FMath::IsNearlyEqual(QBack.x, Q.x, 1e-12) &&
		FMath::IsNearlyEqual(QBack.y, Q.y, 1e-12) && FMath::IsNearlyEqual(QBack.z, Q.z, 1e-12));

	// A counter-clockwise orbit (seen from +Z) must still look counter-clockwise from
	// above in Unreal: +X then +Y in AstroCore becomes +X then -Y (to the left) in Unreal.
	const FVector Start = PlanetSim::ToUnreal(astro::Vec3d(1.0, 0.0, 0.0));
	const FVector QuarterLater = PlanetSim::ToUnreal(astro::Vec3d(0.0, 1.0, 0.0));
	TestTrue(TEXT("prograde motion goes from +X towards -Y in Unreal"), Start.X > 0.0 && QuarterLater.Y < 0.0);

	// Angular velocity is a pseudovector: v' = v + (w x v) dt must agree in both spaces.
	const astro::Vec3d Omega(0.2, -0.7, 0.4);
	const double Dt = 1e-3;
	const FVector ExpectedSpin = PlanetSim::ToUnreal(A + astro::Cross(Omega, A) * Dt);
	const FVector OmegaUnreal = PlanetSim::AngularVelocityToUnreal(Omega);
	const FVector ActualSpin = U + FVector::CrossProduct(OmegaUnreal, U) * Dt;
	TestTrue(TEXT("angular velocity converts as a pseudovector"), ActualSpin.Equals(ExpectedSpin, 1e-9));
	TestTrue(TEXT("angular velocity round trip"),
		(PlanetSim::AngularVelocityToAstro(OmegaUnreal) - Omega).Length() < 1e-15);
	return true;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
