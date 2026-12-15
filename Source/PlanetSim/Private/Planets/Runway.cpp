#include "Planets/Runway.h"

#include "Astro/ReferenceFrame.h"
#include "Astro/SolarSystem.h"
#include "Flight/PlanetSimGameMode.h"

namespace PlanetSim::Runway
{
	namespace
	{
		struct FPlace
		{
			astro::Vec3d Middle, Along, Left;
			double Radius = 1.0;

			FPlace()
			{
				const double Latitude = FMath::DegreesToRadians(APlanetSimGameMode::LaunchLatitudeDeg), Longitude = FMath::DegreesToRadians(APlanetSimGameMode::LaunchLongitudeDeg);
				Radius = astro::GetBody(astro::BodyId::Earth).meanRadius;
				const astro::Mat3d Axes = astro::EastNorthUp(Latitude, Longitude);
				Middle = (astro::LatLonAltToBodyFixed(Latitude, Longitude, 0.0, 1.0) + Axes * astro::Vec3d(East, North, 0.0) / Radius).Normalized();
				const astro::Vec3d Way = Axes * astro::Vec3d(1.0, 0.0, 0.0);
				Along = (Way - Middle * astro::Dot(Way, Middle)).Normalized();
				Left = astro::Cross(Middle, Along);
			}
		};

		const FPlace& Get()
		{
			static const FPlace It;
			return It;
		}
	}

	astro::Vec3d Place(double Along, double Left)
	{
		const FPlace& It = Get();
		return (It.Middle + (It.Along * Along + It.Left * Left) / It.Radius).Normalized();
	}

	astro::Vec3d Middle() { return Get().Middle; }
	astro::Vec3d AlongIt() { return Get().Along; }

	void Locate(const astro::Vec3d& Direction, double& OutAlong, double& OutLeft)
	{
		const FPlace& It = Get();
		const astro::Vec3d From = Direction - It.Middle;
		OutAlong = astro::Dot(From, It.Along) * It.Radius;
		OutLeft = astro::Dot(From, It.Left) * It.Radius;
		if (astro::Dot(Direction, It.Middle) < 0.0)
		{
			OutAlong = OutLeft = 1.0e9;
		}
	}

	bool IsPaved(const astro::Vec3d& Direction)
	{
		double Along = 0.0, Left = 0.0;
		Locate(Direction, Along, Left);
		return FMath::Abs(Along) <= 0.5 * Length && FMath::Abs(Left) <= 0.5 * Width;
	}
}
