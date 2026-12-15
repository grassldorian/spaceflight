#include "Planets/PlanetWeather.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"

#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Astro/Time.h"
#include "PlanetSim.h"
#include "Vessels/VesselData.h"
#include "Weather/Aurora.h"

void UPlanetWeather::Initialize(double Ut)
{
	auto Climate = std::make_shared<weather::ClimateGrid>();
	const FString Path = FPaths::Combine(PlanetSim::GetDataDirectory(), TEXT("Weather"), TEXT("earth_climate.bin"));
	std::string Error;
	bHasClimate = Climate->Load(TCHAR_TO_UTF8(*Path), &Error);
	if (!bHasClimate)
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("Weather: %hs; the weather has no land"), Error.c_str());
	}
	Model = MakeShared<weather::WeatherModel>(bHasClimate ? std::shared_ptr<const weather::ClimateGrid>(Climate) : weather::ClimateGrid::Ocean());
	MapA = MakeTexture(TEXT("WeatherA"));
	MapB = MakeTexture(TEXT("WeatherB"));
	Rebuild(Ut);
}

UTexture2D* UPlanetWeather::MakeTexture(const TCHAR* Name)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_R8G8B8A8, Name);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = false;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Wrap;   // longitude wraps
	Texture->AddressY = TA_Clamp;
	Texture->CompressionSettings = TC_VectorDisplacementmap;
	Texture->NeverStream = true;
	Texture->UpdateResource();
	return Texture;
}

void UPlanetWeather::Build(double Ut, TArray<uint8>& OutA, TArray<uint8>& OutB, weather::WeatherContext& OutContext) const
{
	const double When = astro::ClockSeconds(Ut) + DayOffset * astro::kRealSecondsPerDay;
	OutContext = Model->MakeContext(When);
	OutA.SetNumUninitialized(Width * Height * 4);
	OutB.SetNumUninitialized(Width * Height * 4);
	constexpr int32 RowsPerTask = 16;
	const weather::WeatherModel* M = Model.Get();
	const weather::WeatherContext* C = &OutContext;
	uint8* A = OutA.GetData();
	uint8* B = OutB.GetData();
	ParallelFor(Height / RowsPerTask, [M, C, A, B](int32 Chunk) {
		M->BuildMapRows(*C, Width, Height, Chunk * RowsPerTask, (Chunk + 1) * RowsPerTask, A, B);
	}, EParallelForFlags::BackgroundPriority);
	std::vector<uint8_t> Scratch;
	weather::WeatherModel::SmoothMaps(Width, Height, Scratch, A, B);
}

void UPlanetWeather::Rebuild(double Ut)
{
	if (!Model)
	{
		return;
	}
	if (bJobRunning)
	{
		Job.Wait();
		bJobRunning = false;
	}
	Build(Ut, PixelsA, PixelsB, Context);
	MapUt = Ut;
	Upload();
}

void UPlanetWeather::Update(double Ut)
{
	if (!Model)
	{
		return;
	}
	if (bJobRunning && Job.IsCompleted())
	{
		bJobRunning = false;
		PixelsA = MoveTemp(*JobA);
		PixelsB = MoveTemp(*JobB);
		Context = MoveTemp(*JobContext);
		MapUt = JobUt;
		Upload();
	}
	// A jump of more than a few hours (a loaded save, a long warp): rebuild at once.
	if (FMath::Abs(Ut - MapUt) > 0.25 * astro::kSecondsPerDay && !bJobRunning)
	{
		Rebuild(Ut);
		return;
	}
	if (!bJobRunning && FMath::Abs(Ut - MapUt) >= UpdateInterval)
	{
		JobUt = Ut;
		JobA = MakeShared<TArray<uint8>>();
		JobB = MakeShared<TArray<uint8>>();
		JobContext = MakeShared<weather::WeatherContext>();
		TSharedPtr<TArray<uint8>> A = JobA, B = JobB;
		TSharedPtr<weather::WeatherContext> C = JobContext;
		const UPlanetWeather* Owner = this;
		// Background priority: the rebuild must never hold up the game thread's frame.
		Job = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Owner, Ut, A, B, C]() { Owner->Build(Ut, *A, *B, *C); }, LowLevelTasks::ETaskPriority::BackgroundNormal);
		bJobRunning = true;
	}
}

void UPlanetWeather::Upload()
{
	for (int32 Index = 0; Index < 2; ++Index)
	{
		UTexture2D* Texture = Index == 0 ? MapA.Get() : MapB.Get();
		const TArray<uint8>& Pixels = Index == 0 ? PixelsA : PixelsB;
		if (!Texture || Pixels.Num() != Width * Height * 4)
		{
			continue;
		}
		// The render thread copies from its own buffer, freed when done.
		uint8* Copy = static_cast<uint8*>(FMemory::Malloc(Pixels.Num()));
		FMemory::Memcpy(Copy, Pixels.GetData(), Pixels.Num());
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Width, Height);
		Texture->UpdateTextureRegions(0, 1, Region, Width * 4, 4, Copy, [](uint8* Data, const FUpdateTextureRegion2D* Regions) {
			FMemory::Free(Data);
			delete Regions;
		});
	}
	++BuildCount;
}

FVector4 UPlanetWeather::NearestCyclone(const FVector& Here, uint64& Id) const
{
	FVector4 Nearest(0.0, 0.0, 0.0, 0.0);
	double Best = 1e9;
	uint64 BestId = 0;
	for (const weather::Storm& Storm : Context.storms)
	{
		const weather::CycloneCore Core = weather::CoreOf(Storm);
		if (Core.reach < 1.0)
		{
			continue;
		}
		const double Lat = FMath::DegreesToRadians(Storm.latitude), Lon = FMath::DegreesToRadians(Storm.longitude);
		const FVector Centre(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
		const double Distance = (Centre - Here).Size() * (Storm.id == Id ? 0.75 : 1.0);
		if (Distance < Best)
		{
			Best = Distance;
			BestId = Storm.id;
			// Its size is an Earth's: the same share of this globe.
			Nearest = FVector4(Centre * (Core.reach * astro::kUniverseScale), Core.eye * astro::kUniverseScale);
		}
	}
	Id = BestId;
	return Nearest;
}

bool UPlanetWeather::FindWeather(const FString& Kind, double& OutLatitudeDeg, double& OutLongitudeDeg) const
{
	if (!Model)
	{
		return false;
	}
	const double SunLat = FMath::DegreesToRadians(Context.subsolarLatitude), SunLon = FMath::DegreesToRadians(Context.subsolarLongitude);
	const FVector Sun(FMath::Cos(SunLat) * FMath::Cos(SunLon), FMath::Cos(SunLat) * FMath::Sin(SunLon), FMath::Sin(SunLat));
	if (Kind.Equals(TEXT("hurricane"), ESearchCase::IgnoreCase))
	{
		// The strongest tropical cyclone, sunlit or not.
		double Best = 0.0;
		for (const weather::Storm& Storm : Context.storms)
		{
			if (Storm.kind == weather::StormKind::Tropical && Storm.intensity > Best)
			{
				Best = Storm.intensity;
				OutLatitudeDeg = Storm.latitude;
				OutLongitudeDeg = Storm.longitude;
			}
		}
		return Best > 0.0;
	}
	double Best = -1.0;
	for (double Lat = -60.0; Lat <= 60.0; Lat += 1.5)
	{
		for (double Lon = -180.0; Lon < 180.0; Lon += 1.5)
		{
			const double La = FMath::DegreesToRadians(Lat), Lo = FMath::DegreesToRadians(Lon);
			const FVector Here(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
			const double SunElevation = 90.0 - FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Here, Sun), -1.0, 1.0)));
			if (SunElevation < 20.0 || SunElevation > 70.0)
			{
				continue;  // daylight, but not overhead (shadows and relief show)
			}
			const weather::WeatherSample S = Model->Sample(Lat, Lon, Context);
			double Score = -1.0;
			if (Kind.Equals(TEXT("storm"), ESearchCase::IgnoreCase))
			{
				Score = S.convective > 0.85 ? S.low * (1.0 - 0.5 * S.mid) : -1.0;
			}
			else if (Kind.Equals(TEXT("deck"), ESearchCase::IgnoreCase))
			{
				Score = S.convective < 0.15 ? S.low - S.high - S.mid : -1.0;
			}
			else if (Kind.Equals(TEXT("front"), ESearchCase::IgnoreCase))
			{
				Score = S.mid + S.high + 0.5 * S.low;
			}
			else  // fair-weather cumulus: broken cover, nothing above
			{
				Score = S.convective > 0.2 && S.convective < 0.35 ? 1.0 - FMath::Abs(S.low - 0.45) - S.mid - S.high : -1.0;
			}
			if (Score > Best)
			{
				Best = Score;
				OutLatitudeDeg = Lat;
				OutLongitudeDeg = Lon;
			}
		}
	}
	return Best > 0.0;
}

bool UPlanetWeather::FindAuroraVantage(double Activity, double& OutLatitudeDeg, double& OutLongitudeDeg, double& OutBearingDeg) const
{
	if (!Model)
	{
		return false;
	}
	auto Direction = [](double LatitudeDeg, double LongitudeDeg) {
		const double La = FMath::DegreesToRadians(LatitudeDeg), Lo = FMath::DegreesToRadians(LongitudeDeg);
		return FVector(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
	};
	const FVector Sun = Direction(Context.subsolarLatitude, Context.subsolarLongitude);
	double Best = 0.35;  // at least about this clear
	for (const double Side : {1.0, -1.0})
	{
		const FVector Pole = Side * Direction(weather::kGeomagneticPoleLatitudeDeg, weather::kGeomagneticPoleLongitudeDeg);
		const FVector Away = -(Sun - Pole * FVector::DotProduct(Sun, Pole)).GetSafeNormal();  // towards midnight
		const FVector Across = FVector::CrossProduct(Pole, Away);
		for (double Angle = -100.0; Angle <= 100.0; Angle += 2.0)
		{
			const double Around = FMath::DegreesToRadians(Angle);
			const FVector Out = Away * FMath::Cos(Around) + Across * FMath::Sin(Around);
			for (double Back = 1.5; Back <= 4.0; Back += 0.5)  // degrees from the middle of the oval
			{
				const double Colatitude = weather::AuroraColatitudeDeg(Activity, FMath::Cos(Around)) + Back;
				double Cover = 0.0, Elevation = 0.0;
				FVector Here = FVector::ZeroVector;
				for (int32 Ahead = 0; Ahead < 3; ++Ahead)  // overhead, and on the way to the curtains
				{
					const double C = FMath::DegreesToRadians(Colatitude - 0.7 * Ahead);
					const FVector At = Pole * FMath::Cos(C) + Out * FMath::Sin(C);
					if (Ahead == 0)
					{
						Here = At;
						Elevation = FMath::RadiansToDegrees(FMath::Asin(FVector::DotProduct(At, Sun)));
					}
					Cover = FMath::Max(Cover, Model->Sample(FMath::RadiansToDegrees(FMath::Asin(At.Z)), FMath::RadiansToDegrees(FMath::Atan2(At.Y, At.X)), Context).TotalCover());
				}
				if (Elevation > -14.0)
				{
					continue;  // not dark
				}
				const double Score = 1.0 - Cover + 0.15 * FMath::Cos(Around) - 0.05 * FMath::Abs(Back - 2.5);
				if (Score > Best)
				{
					Best = Score;
					OutLatitudeDeg = FMath::RadiansToDegrees(FMath::Asin(Here.Z));
					OutLongitudeDeg = FMath::RadiansToDegrees(FMath::Atan2(Here.Y, Here.X));
					const FVector East = FVector::CrossProduct(FVector::ZAxisVector, Here).GetSafeNormal();
					const FVector North = FVector::CrossProduct(Here, East);
					OutBearingDeg = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Pole, East), FVector::DotProduct(Pole, North)));
				}
			}
		}
	}
	return Best > 0.35;
}

bool UPlanetWeather::FindStormVantage(double& OutLatitudeDeg, double& OutLongitudeDeg, double& OutBearingDeg) const
{
	if (!Model)
	{
		return false;
	}
	const double SunLat = FMath::DegreesToRadians(Context.subsolarLatitude), SunLon = FMath::DegreesToRadians(Context.subsolarLongitude);
	const FVector Sun(FMath::Cos(SunLat) * FMath::Cos(SunLon), FMath::Cos(SunLat) * FMath::Sin(SunLon), FMath::Sin(SunLat));
	// Great-circle step from a point along a bearing (all in radians).
	auto Destination = [](double Lat, double Lon, double Bearing, double Angle, double& OutLat, double& OutLon) {
		OutLat = FMath::Asin(FMath::Sin(Lat) * FMath::Cos(Angle) + FMath::Cos(Lat) * FMath::Sin(Angle) * FMath::Cos(Bearing));
		OutLon = Lon + FMath::Atan2(FMath::Sin(Bearing) * FMath::Sin(Angle) * FMath::Cos(Lat), FMath::Cos(Angle) - FMath::Sin(Lat) * FMath::Sin(OutLat));
	};
	const double RadiusKm = astro::GetBody(astro::BodyId::Earth).meanRadius / 1000.0;
	double Best = -1.0;
	for (double Lat = -45.0; Lat <= 45.0; Lat += 1.0)
	{
		for (double Lon = -180.0; Lon < 180.0; Lon += 1.0)
		{
			const double La = FMath::DegreesToRadians(Lat), Lo = FMath::DegreesToRadians(Lon);
			const FVector Here(FMath::Cos(La) * FMath::Cos(Lo), FMath::Cos(La) * FMath::Sin(Lo), FMath::Sin(La));
			const double SunElevation = 90.0 - FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Here, Sun), -1.0, 1.0)));
			if (SunElevation < 15.0 || SunElevation > 60.0)
			{
				continue;  // towers stand out best with the Sun part way up
			}
			const weather::WeatherSample Storm = Model->Sample(Lat, Lon, Context);
			if (Storm.convective < 0.85 || Storm.low < 0.5)
			{
				continue;
			}
			// The Sun's direction on the ground here: the viewer stands that way from the storm.
			const FVector East(-FMath::Sin(Lo), FMath::Cos(Lo), 0.0);
			const FVector North(-FMath::Sin(La) * FMath::Cos(Lo), -FMath::Sin(La) * FMath::Sin(Lo), FMath::Cos(La));
			const double SunAzimuth = FMath::Atan2(FVector::DotProduct(Sun, East), FVector::DotProduct(Sun, North));
			for (int32 Step = -4; Step <= 4; ++Step)
			{
				const double Bearing = SunAzimuth + FMath::DegreesToRadians(20.0 * Step);
				for (double DistanceKm = 25.0; DistanceKm <= 65.0; DistanceKm += 10.0)
				{
					// No storm or thick cloud in the near half of the view.
					bool bOpen = true;
					for (double Part = 0.5; Part < 1.0 && bOpen; Part += 0.25)
					{
						double NearLat = 0.0, NearLon = 0.0;
						Destination(La, Lo, Bearing, Part * DistanceKm / RadiusKm, NearLat, NearLon);
						const weather::WeatherSample Near = Model->Sample(FMath::RadiansToDegrees(NearLat), FMath::RadiansToDegrees(NearLon), Context);
						bOpen = Near.low < 0.5;
					}
					if (!bOpen)
					{
						continue;
					}
					double ViewLat = 0.0, ViewLon = 0.0;
					Destination(La, Lo, Bearing, DistanceKm / RadiusKm, ViewLat, ViewLon);
					const weather::WeatherSample View = Model->Sample(FMath::RadiansToDegrees(ViewLat), FMath::RadiansToDegrees(ViewLon), Context);
					const double Clear = 1.0 - FMath::Max3(View.low, View.mid, View.high);
					if (Clear < 0.6)
					{
						continue;
					}
					const double Score = Storm.low + Clear + 0.3 * FMath::Cos(FMath::DegreesToRadians(20.0 * Step)) - DistanceKm / 300.0;
					if (Score > Best)
					{
						Best = Score;
						OutLatitudeDeg = FMath::RadiansToDegrees(ViewLat);
						OutLongitudeDeg = FMath::RadiansToDegrees(ViewLon);
						// Looking back at the storm: the bearing from the vantage point to it.
						const double DLon = Lo - ViewLon;
						OutBearingDeg = FMath::RadiansToDegrees(FMath::Atan2(FMath::Sin(DLon) * FMath::Cos(La),
							FMath::Cos(ViewLat) * FMath::Sin(La) - FMath::Sin(ViewLat) * FMath::Cos(La) * FMath::Cos(DLon)));
					}
				}
			}
		}
	}
	return Best > 0.0;
}

weather::WeatherSample UPlanetWeather::Sample(double LatitudeDeg, double LongitudeDeg) const
{
	return Model ? Model->Sample(LatitudeDeg, LongitudeDeg, Context) : weather::WeatherSample();
}

void UPlanetWeather::BeginDestroy()
{
	if (bJobRunning)
	{
		Job.Wait();
		bJobRunning = false;
	}
	Super::BeginDestroy();
}
