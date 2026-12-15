#include "EngineLab/EngineLabPawn.h"

#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"

#include "EngineLab/EngineLabDirector.h"
#include "PlanetSim.h"
#include "UI/GameUiSubsystem.h"
#include "Universe/AstroConversions.h"

AEngineLabPawn::AEngineLabPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	Camera->SetFieldOfView(60.0f);
	PlanetSim::ApplyCameraLook(Camera->PostProcessSettings);
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
}

void AEngineLabPawn::PsLab(const FString& Id)
{
	if (Director && !Director->OpenById(Id.StartsWith(TEXT("custom_")) ? Id : TEXT("custom_") + Id))
	{
		UE_LOG(LogPlanetSim, Warning, TEXT("PsLab: no engine %s"), *Id);
	}
}

void AEngineLabPawn::PsLabLook(float Yaw, float Pitch, float Distance, float LookHeight)
{
	YawDeg = Yaw;
	PitchDeg = Pitch;
	Zoom = Distance;
	Height = LookHeight;
}

void AEngineLabPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (APlayerController* Controller_ = Cast<APlayerController>(GetController()))
	{
		HandleInput(Controller_);
	}
	if (!Director)
	{
		return;
	}
	// The engine's size changes as it is designed: the camera follows without a jump.
	const double Follow = Size > 0.0 ? 1.0 - FMath::Exp(-4.0 * DeltaSeconds) : 1.0;
	Size = FMath::Lerp(Size, Director->GetEngineSize(), Follow);
	Middle = FMath::Lerp(Middle, Director->GetEngineMiddle(), Follow);
	const double Distance = FMath::Max(2.1 * Size * Zoom, 0.6);
	const FVector Pivot = Director->GetActorLocation() + FVector(0.0, 0.0, FMath::Max(Middle + Height * Size, 0.1)) * 100.0;
	const FVector Away = FRotator(PitchDeg, YawDeg, 0.0).Vector();
	// Inside the hall, if it can.
	FVector Location = Pivot + Away * Distance * 100.0;
	Location.Z = FMath::Clamp(Location.Z, Director->GetActorLocation().Z + 25.0, Director->GetActorLocation().Z + 1300.0);
	Camera->SetWorldLocationAndRotation(Location, (Pivot - Location).Rotation());
}

void AEngineLabPawn::HandleInput(APlayerController* PC)
{
	if (UGameUiSubsystem* Ui = UGameUiSubsystem::WantsMenu(PC) ? UGameUiSubsystem::Get(this) : nullptr)
	{
		Ui->OpenPause();
		return;
	}
	float MouseX = 0.0f, MouseY = 0.0f;
	PC->GetInputMouseDelta(MouseX, MouseY);
	if (PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		YawDeg += MouseX * 3.0f;
		PitchDeg = FMath::Clamp(PitchDeg - MouseY * 3.0f, -60.0f, 80.0f);
	}
	if (PC->IsInputKeyDown(EKeys::MiddleMouseButton))
	{
		Height = FMath::Clamp(Height + MouseY * Zoom * 0.02f, -0.7f, 0.7f);
	}
	const float Wheel = (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp) ? 1.0f : 0.0f) - (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown) ? 1.0f : 0.0f);
	if (Wheel != 0.0f)
	{
		Zoom = FMath::Clamp(Zoom * (Wheel > 0.0f ? 0.88f : 1.0f / 0.88f), 0.1f, 2.8f);
	}
	if (PC->WasInputKeyJustPressed(EKeys::F))
	{
		Zoom = 1.0f;
		Height = 0.0f;
	}
}
