#include "FX/ProceduralSound.h"

UPlanetSimSynth::UPlanetSimSynth(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	SetSampleRate(Rate);
	NumChannels = 1;
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = false;
	SoundGroup = SOUNDGROUP_Default;
}

void UPlanetSimSynth::SetSound(float InLevel, float InCutoffHz, float InBrown, float InToneHz, float InToneLevel)
{
	Level = FMath::Clamp(InLevel, 0.0f, 1.0f);
	CutoffHz = FMath::Clamp(InCutoffHz, 20.0f, 16000.0f);
	Brown = FMath::Clamp(InBrown, 0.0f, 1.0f);
	ToneHz = FMath::Clamp(InToneHz, 10.0f, 2000.0f);
	ToneLevel = FMath::Clamp(InToneLevel, 0.0f, 1.0f);
}

void UPlanetSimSynth::Trigger(float InLevel, float InCutoffHz, float InBrown, float InToneHz, float InToneLevel, float DecayPerSecond)
{
	SetSound(InLevel, InCutoffHz, InBrown, InToneHz, InToneLevel);
	Decay = FMath::Max(DecayPerSecond, 0.0f);
	++TriggerCount;
}

int32 UPlanetSimSynth::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	OutAudio.SetNumUninitialized(NumSamples * sizeof(int16));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());

	const int32 Triggers = TriggerCount.load();
	if (Triggers != SeenTriggers)
	{
		SeenTriggers = Triggers;
		Envelope = 1.0f;
		SmoothedLevel = Level.load();  // one-shots start at full level
	}
	const float TargetLevel = Level.load();
	const float Alpha = 1.0f - FMath::Exp(-2.0f * UE_PI * CutoffHz.load() / Rate);
	const float BrownShare = Brown.load();
	const float PhaseStep = 2.0f * UE_PI * ToneHz.load() / Rate;
	const float Tone = ToneLevel.load();
	const float DecayRate = Decay.load();
	const float DecayPerSample = DecayRate > 0.0f ? FMath::Exp(-DecayRate / Rate) : 1.0f;

	for (int32 Index = 0; Index < NumSamples; ++Index)
	{
		Seed = Seed * 1664525u + 1013904223u;
		const float White = static_cast<float>(Seed >> 8) / 8388608.0f - 1.0f;
		BrownState = BrownState * 0.996f + White * 0.06f;
		const float Noise = FMath::Lerp(White, BrownState * 3.5f, BrownShare);
		LowPass += Alpha * (Noise - LowPass);
		Phase += PhaseStep;
		if (Phase > 2.0f * UE_PI)
		{
			Phase -= 2.0f * UE_PI;
		}
		SmoothedLevel += (TargetLevel - SmoothedLevel) * 0.0005f;  // no clicks on level changes
		const float Sample = (LowPass + FMath::Sin(Phase) * Tone) * SmoothedLevel * Envelope;
		Envelope *= DecayPerSample;
		Out[Index] = static_cast<int16>(FMath::Clamp(Sample * 0.7f, -1.0f, 1.0f) * 32767.0f);
	}
	return NumSamples;
}
