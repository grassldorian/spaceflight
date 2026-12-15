#include "Flight/SavedFlights.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include "Astro/Time.h"
#include "Planets/Runway.h"
#include "Universe/AstroConversions.h"
#include "Universe/UniverseDirector.h"
#include "Vessels/Vessel.h"

TArray<FSavedFlight> PlanetSimSaves::List()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *AUniverseDirector::GetSavePath(TEXT("*")), true, false);
	TArray<FSavedFlight> Flights;
	for (const FString& File : Files)
	{
		FSavedFlight Flight;
		if (Read(FPaths::GetBaseFilename(File), Flight))
		{
			Flights.Add(MoveTemp(Flight));
		}
	}
	Flights.StableSort([](const FSavedFlight& A, const FSavedFlight& B) { return A.SavedAt > B.SavedAt; });
	return Flights;
}

bool PlanetSimSaves::Read(const FString& Name, FSavedFlight& Out)
{
	const FString Path = AUniverseDirector::GetSavePath(Name);
	FString Text;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Vessels = nullptr;
	if (Name.IsEmpty() || !FPaths::FileExists(Path) || !FFileHelper::LoadFileToString(Text, *Path) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid() || !Root->TryGetNumberField(TEXT("ut"), Out.Ut) ||
		!Root->TryGetArrayField(TEXT("vessels"), Vessels) || Vessels->Num() == 0)
	{
		return false;
	}
	Out.Name = Name;
	Out.Title = Name == Quicksave ? TEXT("Quicksave") : Name == Autosave ? TEXT("Autosave") : *Name;
	Out.Vessels = Vessels->Num();
	const FDateTime Utc = IFileManager::Get().GetTimeStamp(*Path);
	Out.SavedAt = Utc + (FDateTime::Now() - FDateTime::UtcNow());
	const astro::CalendarDate Date = astro::CalendarFromSecondsSinceJ2000(Out.Ut);
	Out.Date = FString::Printf(TEXT("%04d-%02d-%02d %02d:%02d UTC"), Date.year, Date.month, Date.day, Date.hour, Date.minute);
	Root->TryGetStringField(TEXT("launchCraft"), Out.Craft);
	if (!Root->TryGetStringField(TEXT("situation"), Out.Situation))
	{
		// Saves from before it was written down.
		double Active = 0.0;
		Root->TryGetNumberField(TEXT("active"), Active);
		const int32 Index = FMath::Clamp(static_cast<int32>(Active), 0, Vessels->Num() - 1);
		const TSharedPtr<FJsonObject> Vessel = (*Vessels)[Index]->AsObject();
		FString Body;
		Out.Situation = Vessel.IsValid() && Vessel->TryGetStringField(TEXT("body"), Body) ? TEXT("Near ") + Body : FString();
	}
	return true;
}

bool PlanetSimSaves::Delete(const FString& Name)
{
	if (Name.IsEmpty() || Name != FPaths::GetCleanFilename(Name))
	{
		return false;
	}
	IFileManager::Get().Delete(*PicturePath(Name), false, true, true);
	return IFileManager::Get().Delete(*AUniverseDirector::GetSavePath(Name), false, true);
}

FString PlanetSimSaves::PicturePath(const FString& Name)
{
	return FPaths::ChangeExtension(AUniverseDirector::GetSavePath(Name), TEXT("jpg"));
}

FString PlanetSimSaves::CleanName(const FString& Typed)
{
	FString Name;
	for (const TCHAR Letter : Typed)
	{
		if (FChar::IsAlnum(Letter) || Letter == TEXT('-') || Letter == TEXT('_') || Letter == TEXT(' '))
		{
			Name.AppendChar(Letter);
		}
	}
	Name = Name.TrimStartAndEnd().Left(40).TrimEnd();
	// Names Windows keeps for itself.
	static const TCHAR* Taken[] = {TEXT("con"), TEXT("prn"), TEXT("aux"), TEXT("nul"), TEXT("com"), TEXT("lpt")};
	for (const TCHAR* Word : Taken)
	{
		if (Name.StartsWith(Word, ESearchCase::IgnoreCase) && Name.Len() <= 4)
		{
			return FString();
		}
	}
	return Name;
}

FString PlanetSimSaves::DescribeSituation(const AUniverseDirector& Director)
{
	const AVessel* Vessel = Director.GetActiveVesselActor();
	if (!Vessel)
	{
		return FString();
	}
	if (Director.IsCrashed())
	{
		return TEXT("Wrecked");
	}
	const astro::BodyId Body = Director.GetVesselBody(Vessel);
	const astro::BodyInfo& Info = astro::GetBody(Body);
	const FString Plain = PlanetSim::BodyName(Body);
	const FString Name = Body == astro::BodyId::Sun || Body == astro::BodyId::Moon ? TEXT("the ") + Plain : Plain;
	double Above = 0.0, Aside = 0.0;
	if (Director.GetPadClearance(*Vessel, Above, Aside) && FMath::Abs(Above) < 2.0 && Aside < 40.0)
	{
		return TEXT("On the launch pad");
	}
	if (const FVesselAirplane* Plane = Vessel->GetAirplane(); Plane && Plane->IsOnWheels() && Director.GetActiveVesselSurfaceSpeed() < 0.5)
	{
		const FAtmosphereState Air = Director.GetAtmosphereState(Vessel);
		const FVector Up = (Vessel->GetCenterOfMassWorld() - Air.BodyCentreWorld).GetSafeNormal();
		if (PlanetSim::Runway::IsPaved((Air.LocalToBodyFixed * PlanetSim::DirectionToAstro(Up)).Normalized()))
		{
			return TEXT("On the runway");
		}
	}
	auto Far = [](double Meters) {
		const double Km = Meters / 1000.0;
		return Km < 10.0 ? FString::Printf(TEXT("%.1f"), Km) : Km < 1.0e6 ? FText::AsNumber(FMath::RoundToInt64(Km)).ToString() : FString::Printf(TEXT("%.1f million"), Km / 1.0e6);
	};
	if (Body == Director.GetReferenceBody() && Director.GetActiveVesselSurfaceAltitude() < 60.0 && Director.GetActiveVesselSurfaceSpeed() < 0.5)
	{
		return TEXT("Standing on ") + Name;
	}
	const astro::Orbit Orbit = Director.GetActiveVesselOrbit();
	const double Low = Orbit.PeriapsisRadius() - Info.meanRadius;
	if (Orbit.eccentricity >= 1.0)
	{
		return FString::Printf(TEXT("Passing %s, %s km away"), *Name, *Far(Director.GetActiveVesselAltitude()));
	}
	if (Low > (Info.atmosphereHeight > 0.0 ? Info.atmosphereHeight : 8000.0))
	{
		return FString::Printf(TEXT("In orbit around %s, %s by %s km"), *Name, *Far(Low), *Far(Orbit.ApoapsisRadius() - Info.meanRadius));
	}
	return FString::Printf(TEXT("%s km above %s"), *Far(FMath::Max(Director.GetActiveVesselSurfaceAltitude(), 0.0)), *Name);
}

FString PlanetSimSaves::Ago(const FDateTime& When, const FDateTime& Now)
{
	const double Minutes = (Now - When).GetTotalMinutes();
	auto Count = [](double Value, const TCHAR* Unit) {
		const int32 Whole = FMath::FloorToInt32(Value);
		return FString::Printf(TEXT("%d %s%s ago"), Whole, Unit, Whole == 1 ? TEXT("") : TEXT("s"));
	};
	return Minutes < 1.0 ? FString(TEXT("just now")) : Minutes < 60.0 ? Count(Minutes, TEXT("minute")) : Minutes < 1440.0 ? Count(Minutes / 60.0, TEXT("hour"))
		: Minutes < 2880.0 ? FString(TEXT("yesterday")) : Minutes < 43200.0 ? Count(Minutes / 1440.0, TEXT("day")) : When.ToString(TEXT("%Y-%m-%d"));
}
