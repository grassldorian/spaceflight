#pragma once

#include "CoreMinimal.h"
#include "Sound/SoundWaveProcedural.h"

#include <atomic>

#include "ProceduralSound.generated.h"

// A tiny synthesizer: white/brown noise through a one-pole low-pass filter, plus
// a low sine tone, with an optional decaying envelope for one-shots. Rocket
// sounds are mostly shaped noise, so this covers engines (brown rumble, muffled
// in vacuum by a low cutoff), wind (band of hiss rising with speed), staging
// thumps, explosions and splashes without any sound files. Parameters can
// change while it plays; the audio thread reads them atomically.
UCLASS()
class PLANETSIM_API UPlanetSimSynth : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	UPlanetSimSynth(const FObjectInitializer& ObjectInitializer);

	// Continuous sound: level 0..1, filter cutoff (Hz), brown share of the noise
	// (0 hiss .. 1 rumble), and a tone (Hz, level).
	void SetSound(float InLevel, float InCutoffHz, float InBrown, float InToneHz = 50.0f, float InToneLevel = 0.0f);
	// Starts a one-shot: like SetSound, then decays by DecayPerSecond (1/s, e-folding).
	void Trigger(float InLevel, float InCutoffHz, float InBrown, float InToneHz, float InToneLevel, float DecayPerSecond);

	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

	static constexpr int32 Rate = 44100;

private:
	std::atomic<float> Level{0.0f};
	std::atomic<float> CutoffHz{1000.0f};
	std::atomic<float> Brown{0.5f};
	std::atomic<float> ToneHz{50.0f};
	std::atomic<float> ToneLevel{0.0f};
	std::atomic<float> Decay{0.0f};
	std::atomic<int32> TriggerCount{0};

	// Audio-thread state.
	int32 SeenTriggers = 0;
	float Envelope = 1.0f;
	float SmoothedLevel = 0.0f;
	float LowPass = 0.0f;
	float BrownState = 0.0f;
	float Phase = 0.0f;
	uint32 Seed = 0x2468ACE1u;
};
