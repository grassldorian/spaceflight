#include "Universe/UniverseSubsystem.h"

#include "Astro/Time.h"

void UUniverseSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Time.Set(DefaultStartTime());
	WarpIndex = 0;
}

double UUniverseSubsystem::DefaultStartTime()
{
	return astro::SecondsSinceJ2000FromCalendar({2026, 12, 1, 15, 0, 0.0});
}

FString UUniverseSubsystem::GetDateTimeString() const
{
	const astro::CalendarDate Date = astro::CalendarFromSecondsSinceJ2000(GetUniversalTime());
	return FString::Printf(TEXT("%04d-%02d-%02d %02d:%02d:%02d"), Date.year, Date.month, Date.day, Date.hour, Date.minute,
		FMath::FloorToInt(Date.second));
}

TConstArrayView<double> UUniverseSubsystem::GetWarpRates()
{
	static const double Rates[] = {1.0, 2.0, 3.0, 4.0, 10.0, 50.0, 100.0, 1000.0, 10000.0, 100000.0, 1000000.0, 10000000.0};
	return MakeArrayView(Rates);
}

void UUniverseSubsystem::SetWarpIndex(int32 Index)
{
	WarpIndex = FMath::Clamp(Index, 0, GetWarpRates().Num() - 1);
}
