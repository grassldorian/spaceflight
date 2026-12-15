#include "Hangar/HangarPawn.h"

#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"

#include "Hangar/HangarDirector.h"
#include "UI/GameUiSubsystem.h"
#include "Universe/AstroConversions.h"

AHangarPawn::AHangarPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	PlanetSim::ApplyCameraLook(Camera->PostProcessSettings);
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
}

void AHangarPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		HandleInput(PlayerController);
	}
	PlaceCamera();
}

void AHangarPawn::PsHangarLook(float Yaw, float Pitch, float Distance, float Up)
{
	YawDeg = Yaw;
	PitchDeg = Pitch;
	DistanceMeters = Distance;
	PivotOffsetMeters = Up;
}

void AHangarPawn::PlaceCamera()
{
	const FVector Pivot = (Director ? Director->GetCameraPivot() : FVector(0.0, 0.0, 2000.0)) + FVector(0.0, 0.0, PivotOffsetMeters * 100.0);
	const double Yaw = FMath::DegreesToRadians(YawDeg);
	const double Pitch = FMath::DegreesToRadians(PitchDeg);
	const FVector Offset = FVector(FMath::Cos(Pitch) * FMath::Cos(Yaw), FMath::Cos(Pitch) * FMath::Sin(Yaw), FMath::Sin(Pitch)) * DistanceMeters * 100.0;
	FVector Location = Pivot + Offset;
	Location.Z = FMath::Max(Location.Z, 150.0);  // stay above the ground
	Camera->SetWorldLocationAndRotation(Location, (Pivot - Location).Rotation());
}

void AHangarPawn::HandleInput(APlayerController* PC)
{
	if (!Director)
	{
		return;
	}
	auto Pressed = [PC](const FKey& Key) { return PC->WasInputKeyJustPressed(Key); };
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl);

	float MouseX = 0.0f, MouseY = 0.0f;
	PC->GetInputMouseDelta(MouseX, MouseY);
	if (PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		YawDeg += MouseX * 3.0f;
		PitchDeg = FMath::Clamp(PitchDeg - MouseY * 3.0f, -10.0f, 85.0f);
		RightDragPixels += FMath::Abs(MouseX) + FMath::Abs(MouseY);
	}
	if (Pressed(EKeys::RightMouseButton))
	{
		RightDragPixels = 0.0f;
	}
	if (PC->WasInputKeyJustReleased(EKeys::RightMouseButton) && RightDragPixels < 2.0f)
	{
		// A right click without dragging: drop the held part, or select what's under the cursor.
		if (Director->IsHolding())
		{
			Director->CancelHeld();
		}
		else
		{
			Director->SelectUnderCursor();
		}
	}
	if (PC->IsInputKeyDown(EKeys::MiddleMouseButton))
	{
		PivotOffsetMeters += MouseY * DistanceMeters * 0.01f;
	}
	const float Wheel = (Pressed(EKeys::MouseScrollUp) ? 1.0f : 0.0f) - (Pressed(EKeys::MouseScrollDown) ? 1.0f : 0.0f);
	if (Wheel != 0.0f)
	{
		if (bShift)
		{
			PivotOffsetMeters += Wheel * DistanceMeters * 0.05f;
		}
		else
		{
			DistanceMeters = FMath::Clamp(DistanceMeters * (Wheel > 0.0f ? 0.88f : 1.0f / 0.88f), 5.0f, 600.0f);
		}
	}

	// Mouse ray for hovering, snapping and picking.
	float ScreenX = 0.0f, ScreenY = 0.0f;
	FVector RayOrigin, RayDirection;
	if (PC->GetMousePosition(ScreenX, ScreenY) && PC->DeprojectScreenPositionToWorld(ScreenX, ScreenY, RayOrigin, RayDirection))
	{
		Director->UpdateHover(RayOrigin, RayDirection, FVector2D(ScreenX, ScreenY), PC);
		if (Pressed(EKeys::LeftMouseButton))
		{
			Director->Click();
		}
	}

	if (UGameUiSubsystem::WantsMenu(PC))
	{
		// First drop what is held, then the menu.
		if (Director->IsHolding())
		{
			Director->CancelHeld();
		}
		else if (UGameUiSubsystem* Ui = UGameUiSubsystem::Get(this))
		{
			Ui->OpenPause();
			return;
		}
	}
	if (Pressed(EKeys::X) && !bCtrl)
	{
		Director->CycleSymmetry(bShift ? -1 : 1);
	}
	if (Pressed(EKeys::R))
	{
		Director->RotateHeld(bShift ? -15.0 : 15.0);
	}
	if (Pressed(EKeys::Delete))
	{
		Director->DeleteSelected();
	}
	if (bCtrl && Pressed(EKeys::Z))
	{
		Director->Undo();
	}
	if (bCtrl && Pressed(EKeys::Y))
	{
		Director->Redo();
	}
}
