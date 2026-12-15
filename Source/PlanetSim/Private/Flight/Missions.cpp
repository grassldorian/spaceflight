#include "Flight/Missions.h"

#include "Engine/GameInstance.h"

#include "Flight/KeyBindings.h"
#include "Flight/OrbitCameraComponent.h"
#include "Planets/PlanetWeather.h"
#include "Universe/UniverseDirector.h"
#include "Universe/UniverseSubsystem.h"
#include "Vessels/Vessel.h"

TConstArrayView<FMission> PlanetSimMissions::All()
{
	static const FMission List[] = {
		{TEXT("orbit"), TEXT("First orbit"), TEXT("The Cape"), TEXT("Two stages, nine engines and a clear morning. Get the capsule to 110 km and stay there."),
			TEXT("Full throttle, then the first stage.\nLean east from 1 km up, a little at a time: 45 degrees at about 9 km.\nAt the top, burn along your orbit until its lowest point is above 95 km.\nThe ascent autopilot can show you how."),
			TEXT("Orbiter2"), TEXT("orbit.jpg")},
		{TEXT("reentry"), TEXT("Home from orbit"), TEXT("78 km over Earth"), TEXT("The capsule comes in at 3.4 km/s. The shield takes the heat, the air does the braking."),
			TEXT("Keep the shield forwards: SAS stays on retrograde.\nArm the parachute with the next stage; it opens by itself below 3 km."), TEXT("Capsule"), TEXT("reentry.jpg")},
		{TEXT("lunarreturn"), TEXT("Back from the Moon"), TEXT("78 km over Earth"), TEXT("4.8 km/s: nearly twice the energy of a return from low orbit, and a steeper way down."),
			TEXT("Shield forwards, from the first moment.\nWatch the shield's ablator and the g-load.\nArm the parachute with the next stage."), TEXT("Capsule"), TEXT("lunarreturn.jpg")},
		{TEXT("moon"), TEXT("Land on the Moon"), TEXT("Ocean of Storms"), TEXT("1,500 m above where Apollo 12 came down, at rest and falling."),
			TEXT("The next stage lights the engine.\nPoint up, and burn so that you come down slower the lower you are: 30 m/s at 500 m, 5 m/s at 50 m.\nThe legs come out by themselves; cut the throttle as you touch."), TEXT("Lander"), TEXT("moon.jpg")},
		{TEXT("mars"), TEXT("Fly to Mars"), TEXT("110 km over Earth"), TEXT("The December 2026 window is open. 260 days to another world, and a landing at the end."),
			TEXT("Open the map and plan the transfer to Mars; the node autopilot can fly it.\nCorrect the course on the way, and aim for 15 km over Mars.\nBefore the air: drop the transfer stage and turn the shield forwards."), TEXT("MarsLander"), TEXT("mars.jpg")},
		{TEXT("marsentry"), TEXT("Seven minutes"), TEXT("Two days from Mars"), TEXT("The journey is done. What is left is the air, a parachute that opens faster than sound, and an engine."),
			TEXT("Warp on: time stops warping at the top of the air.\nShield forwards until the parachute, which the next stage arms.\nThen the last stage: the descent engine, for the final two kilometres."), TEXT("MarsLander"), TEXT("marsentry.jpg")},
		{TEXT("flight"), TEXT("First flight"), TEXT("Runway 09"), TEXT("Three kilometres of runway, the FC-1 with its tanks full, and a clear morning. With a flight stick or the keys."),
			TEXT("Throttle up: the brakes let go by themselves, and the last tenth lights the afterburner.\nEase the nose up at 70 m/s and let the plane lift off.\nWheels up once you climb, then flaps up above 100 m/s.\nThe way back to the runway is in the panel at the top left."),
			TEXT("FC-1"), TEXT("flight.jpg")},
		{TEXT("landing"), TEXT("Come in to land"), TEXT("5 km from runway 09"), TEXT("Wheels and flaps are down, the runway is straight ahead. The last three minutes of a flight."),
			TEXT("Hold 75 to 80 m/s with the throttle and sink at 4 m/s.\nAim at the two broad marks behind the runway's near end.\nJust above the ground throttle back and ease the nose up, until the wheels touch.\nThen brake: the stick's trigger, or the key for the next stage."),
			TEXT("FC-1"), TEXT("landing.jpg")},
	};
	return List;
}

const FMission* PlanetSimMissions::Find(const FString& Id)
{
	return All().FindByPredicate([&Id](const FMission& Mission) { return Id.Equals(Mission.Id, ESearchCase::IgnoreCase); });
}

bool PlanetSimMissions::Start(const FMission& Mission, AUniverseDirector& Director)
{
	UUniverseSubsystem* Universe = Director.GetGameInstance() ? Director.GetGameInstance()->GetSubsystem<UUniverseSubsystem>() : nullptr;
	if (!Universe)
	{
		return false;
	}
	// Always the same moment: the sky, the weather and the planets belong to the mission.
	Universe->SetUniversalTime(UUniverseSubsystem::DefaultStartTime());
	const FString Id = Mission.Id;
	if (Id == TEXT("orbit") || Id == TEXT("flight"))
	{
		Director.AdvanceToSun(20.0, true, 0.5);
	}
	else if (Id == TEXT("landing"))
	{
		Director.AdvanceToSun(14.0, false, 0.5);
	}
	if (Director.GetWeather())
	{
		Director.GetWeather()->Rebuild(Universe->GetUniversalTime());
	}
	Director.LaunchCraftName = Mission.Craft;
	Director.RelaunchCraft();
	AVessel* Vessel = Director.GetActiveVesselActor();
	if (!Vessel)
	{
		return false;
	}
	const FString Stage = PlanetSimKeys::Label(EPlanetSimKey::Stage);
	FString First;
	// Where the camera starts: distance (m), pitch and yaw (degrees).
	auto LookFrom = [Vessel](float Distance, float Pitch, float Yaw) {
		Vessel->GetCamera()->DistanceMeters = Distance;
		Vessel->GetCamera()->PitchDeg = Pitch;
		Vessel->GetCamera()->YawDeg = Yaw;
	};
	if (Id == TEXT("orbit"))
	{
		First = FString::Printf(TEXT("%s for full throttle, %s for liftoff. %s hands over to the autopilot."), *PlanetSimKeys::Label(EPlanetSimKey::ThrottleFull), *Stage,
			*PlanetSimKeys::Label(EPlanetSimKey::AscentPilot));
	}
	else if (Id == TEXT("reentry"))
	{
		Director.PlaceActiveVesselOnReentry(3415.0, -2.2, 78e3);
		LookFrom(18.0f, 6.0f, 115.0f);  // from the side: shield ahead, fire behind
		First = FString::Printf(TEXT("Shield forwards. %s arms the parachute."), *Stage);
	}
	else if (Id == TEXT("lunarreturn"))
	{
		Director.PlaceActiveVesselOnReentry(4840.0, -10.5, 78e3);
		LookFrom(18.0f, 10.0f, 55.0f);
		First = FString::Printf(TEXT("Shield forwards. %s arms the parachute."), *Stage);
	}
	else if (Id == TEXT("moon"))
	{
		Director.PlaceActiveVesselAboveSurface(astro::BodyId::Moon, -3.0128, -23.4219, 1500.0);
		First = FString::Printf(TEXT("You are falling. %s lights the engine, %s opens the throttle."), *Stage, *PlanetSimKeys::Label(EPlanetSimKey::ThrottleUp));
	}
	else if (Id == TEXT("mars"))
	{
		if (!Director.PlaceActiveVesselInParkingOrbitFor(astro::BodyId::Mars, 110e3))
		{
			return false;
		}
		First = FString::Printf(TEXT("%s opens the map: plan the transfer to Mars there."), *PlanetSimKeys::Label(EPlanetSimKey::Map));
	}
	else if (Id == TEXT("marsentry"))
	{
		Vessel->ActivateNextStage();  // the transfer engine...
		Vessel->ActivateNextStage();  // ...and its whole stage goes
		Director.PlaceActiveVesselOnApproach(astro::BodyId::Mars, 1319.0, 15e3, 30e6);
		Vessel = Director.GetActiveVesselActor();
		Vessel->SetSasEnabled(true);
		Vessel->SetSasMode(ESasMode::Retrograde);
		First = FString::Printf(TEXT("%s speeds time up; it slows down again where the air begins."), *PlanetSimKeys::Label(EPlanetSimKey::WarpFaster));
	}
	else if (Id == TEXT("flight"))
	{
		First = Director.GetStatusMessage();  // the runway has said it
	}
	else if (Id == TEXT("landing"))
	{
		Director.PlaceActivePlaneOnApproach();
		Vessel->SetThrottle(0.4f);
		First = TEXT("5 km to the runway. Keep 75 to 80 m/s, sink 4 m/s, and raise the nose just above the ground.");
	}
	Director.SetStatusMessage(First);
	return true;
}
