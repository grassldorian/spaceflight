// Runs the shared AstroCore test cases (Private/AstroCore/Test*.cpp) as Unreal
// automation tests: one test per case under "PlanetSim.AstroCore.<Category>.<Name>".
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#include "TestFramework.h"

namespace astrotest
{
	namespace
	{
		FAutomationTestBase* GCurrentTest = nullptr;
	}

	std::vector<TestCase>& Registry()
	{
		static std::vector<TestCase> Tests;
		return Tests;
	}

	void RecordCheck(bool passed, const char* file, int line, const std::string& message)
	{
		if (!passed && GCurrentTest)
		{
			GCurrentTest->AddError(FString::Printf(TEXT("%s:%d  %s"), *FPaths::GetCleanFilename(UTF8_TO_TCHAR(file)), line,
				UTF8_TO_TCHAR(message.c_str())));
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// "Kepler/solver for e in [0, 0.99]" -> "Kepler.solver for e in [0, 0_99]".
	// Dots separate levels in automation test names, so other dots become underscores.
	FString AutomationName(const char* CaseName)
	{
		FString Name = UTF8_TO_TCHAR(CaseName);
		FString Category, Rest;
		if (!Name.Split(TEXT("/"), &Category, &Rest))
		{
			Category = TEXT("General");
			Rest = Name;
		}
		return Category.Replace(TEXT("."), TEXT("_")) + TEXT(".") + Rest.Replace(TEXT("."), TEXT("_"));
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAstroCoreAutomationTest, "PlanetSim.AstroCore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

void FAstroCoreAutomationTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const astrotest::TestCase& Case : astrotest::Registry())
	{
		OutBeautifiedNames.Add(AutomationName(Case.name));
		OutTestCommands.Add(UTF8_TO_TCHAR(Case.name));
	}
}

bool FAstroCoreAutomationTest::RunTest(const FString& Parameters)
{
	for (const astrotest::TestCase& Case : astrotest::Registry())
	{
		if (Parameters == UTF8_TO_TCHAR(Case.name))
		{
			astrotest::GCurrentTest = this;
			Case.function();
			astrotest::GCurrentTest = nullptr;
			return !HasAnyErrors();
		}
	}
	AddError(FString::Printf(TEXT("Unknown AstroCore test case '%s'"), *Parameters));
	return false;
}

#endif  // WITH_DEV_AUTOMATION_TESTS
