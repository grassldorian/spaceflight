#include "Flight/QualitySettings.h"

#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Scalability.h"

#include "PlanetSim.h"

namespace QualityPrivate
{
	constexpr int32 DefaultLevel = 1;
	const TCHAR* Section = TEXT("PlanetSim");

	void Apply(int32 Level);

	TAutoConsoleVariable<int32> CVarQuality(TEXT("ps.Quality"), DefaultLevel,
		TEXT("PlanetSim graphics preset: 0 Low, 1 Medium (default), 2 High, 3 Epic."),
		FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* Variable) { Apply(Variable->GetInt()); }), ECVF_Default);

	void SetConsole(const TCHAR* Name, int32 Value, EConsoleVariableFlags Priority = ECVF_SetByGameSetting)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Value, Priority);
		}
	}

	void Apply(int32 Level)
	{
		Level = FMath::Clamp(Level, 0, 3);
		if (GConfig)
		{
			GConfig->SetInt(Section, TEXT("Quality"), Level, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
		// The editor keeps its own scalability; automation and dedicated runs have nothing to draw.
		if (GIsEditor || !FApp::CanEverRender())
		{
			return;
		}
		Scalability::FQualityLevels Levels;
		Levels.SetFromSingleQualityLevel(FMath::Min(Level + 1, 3));
		Scalability::SetQualityLevels(Levels);
		SetConsole(TEXT("r.Shadow.MaxResolution"), Level >= 3 ? 4096 : 2048);
		SetConsole(TEXT("r.Shadow.CSM.MaxCascades"), Level >= 2 ? 4 : 3);
		SetConsole(TEXT("r.ContactShadows"), Level >= 1 ? 1 : 0);
		SetConsole(TEXT("r.LensFlareQuality"), Level >= 1 ? 2 : 0);
		// Volumetric clouds: the render target mode follows the camera (CloudRenderTargetMode).
		SetConsole(TEXT("r.VolumetricRenderTarget.Mode"), PlanetSimQuality::CloudRenderTargetMode(false));
		// Composite the low-resolution clouds with a jittered bilinear upsample (keeping the
		// closest depth at edges). The default bilateral upsample hands TAA blocks of equal
		// pixels, which its neighbourhood clamp can't blend, so each ray's noise stayed.
		SetConsole(TEXT("r.VolumetricRenderTarget.UpsamplingMode"), 3);
		SetConsole(TEXT("r.VolumetricCloud.SkyAO"), Level >= 2 ? 1 : 0);
		// Skip the empty parts of the 17 km layer using the material's conservative density.
		SetConsole(TEXT("r.VolumetricCloud.EmptySpaceSkipping"), 1);
		// Ceilings for the component's sample scale (CloudSampleScale x 96 samples a ray),
		// with room for the ps.CloudViewSamples override.
		static const int32 ViewSamples[] = {256, 512, 768, 1024};
		// Rays shorter than this get proportionally fewer samples (the same step length).
		SetConsole(TEXT("r.VolumetricCloud.DistanceToSampleMaxCount"), Level >= 2 ? 25 : 20);
		static const int32 ShadowMapResolution[] = {256, 384, 1024, 2048};
		static const int32 ShadowMapSamples[] = {6, 10, 32, 64};
		SetConsole(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), ViewSamples[Level]);
		SetConsole(TEXT("r.VolumetricCloud.ReflectionRaySampleMaxCount"), Level >= 2 ? 24 : 10);
		SetConsole(TEXT("r.VolumetricCloud.ShadowMap.MaxResolution"), ShadowMapResolution[Level]);
		SetConsole(TEXT("r.VolumetricCloud.ShadowMap.RaySampleMaxCount"), ShadowMapSamples[Level]);
		// Seen from space the atmosphere is ray-marched for every pixel (5 ms at the engine's
		// own count for Medium).
		static const int32 SkySamples[] = {16, 24, 64, 128};
		SetConsole(TEXT("r.SkyAtmosphere.SampleCountMax"), SkySamples[Level]);
		// The sky light captures the clouds too: spread that over frames, at lower resolution.
		SetConsole(TEXT("r.SkyLight.RealTimeReflectionCapture.TimeSlice"), Level >= 3 ? 0 : 1);
		SetConsole(TEXT("r.SkyLight.RealTimeReflectionCapture.VolumetricCloudResolutionDivider"), Level >= 2 ? 2 : 4);
		// Anti-aliasing: TSR on High and Epic. On a GTX 1060 it costs over 5 ms a frame
		// (no fast 16-bit maths), so Low and Medium use TAA (0.5 ms), upsampling to the
		// output resolution the same way.
		// (The project settings set the method too, which outranks a game setting.)
		SetConsole(TEXT("r.AntiAliasingMethod"), Level >= 2 ? 4 : 2, ECVF_SetByCode);
		SetConsole(TEXT("r.TemporalAA.Upsampling"), 1);
		UE_LOG(LogPlanetSim, Log, TEXT("Graphics preset: %s"), PlanetSimQuality::LevelName(Level));
	}
}

int32 PlanetSimQuality::GetLevel()
{
	return FMath::Clamp(QualityPrivate::CVarQuality.GetValueOnGameThread(), 0, 3);
}

void PlanetSimQuality::SetLevel(int32 Level)
{
	// Setting the variable runs Apply through its delegate.
	QualityPrivate::CVarQuality->Set(FMath::Clamp(Level, 0, 3), ECVF_SetByGameSetting);
}

const TCHAR* PlanetSimQuality::LevelName(int32 Level)
{
	static const TCHAR* Names[] = {TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic")};
	return Names[FMath::Clamp(Level, 0, 3)];
}

void PlanetSimQuality::ApplySaved()
{
	int32 Level = QualityPrivate::DefaultLevel;
	if (GConfig)
	{
		GConfig->GetInt(QualityPrivate::Section, TEXT("Quality"), Level, GGameUserSettingsIni);
	}
	SetLevel(Level);
	QualityPrivate::Apply(GetLevel());  // the delegate doesn't run when the value is unchanged
}

int32 PlanetSimQuality::VolumeSteps()
{
	static const int32 Steps[] = {6, 8, 16, 24};
	return Steps[GetLevel()];
}

bool PlanetSimQuality::HeatHaze()
{
	return GetLevel() >= 2;
}

namespace QualityPrivate
{
	// Tuning overrides (0 = the preset's value): absolute samples per view ray / shadow ray.
	TAutoConsoleVariable<int32> CVarCloudViewSamples(TEXT("ps.CloudViewSamples"), 0,
		TEXT("Volumetric cloud samples along view rays (0: the preset's)."), ECVF_Default);
	TAutoConsoleVariable<int32> CVarCloudShadowSamples(TEXT("ps.CloudShadowSamples"), 0,
		TEXT("Volumetric cloud samples along rays towards the Sun (0: the preset's)."), ECVF_Default);
}

float PlanetSimQuality::CloudSampleScale()
{
	if (const int32 Samples = QualityPrivate::CVarCloudViewSamples.GetValueOnGameThread(); Samples > 0)
	{
		return Samples / 96.0f;
	}
	// The engine takes 96 x this samples along a view ray, spread over the traced distance
	// (up to 50-220 km). Too few and each ray lands in a cloud or skips it by chance: a
	// field of dots that frame blending can't smooth (each ray fills a block of pixels).
	static const float Samples[] = {80.0f, 128.0f, 256.0f, 512.0f};
	return Samples[GetLevel()] / 96.0f;
}

float PlanetSimQuality::CloudShadowSampleScale()
{
	if (const int32 Samples = QualityPrivate::CVarCloudShadowSamples.GetValueOnGameThread(); Samples > 0)
	{
		return Samples / 10.0f;
	}
	static const float Samples[] = {4.0f, 6.0f, 10.0f, 16.0f};
	return Samples[GetLevel()] / 10.0f;
}

float PlanetSimQuality::CloudShadowTraceKm()
{
	// The engine doesn't jitter rays towards the Sun, so a few samples over a long ray
	// slice the clouds into contour rings; shorter rays slice finer.
	static const float Distance[] = {3.0f, 5.0f, 8.0f, 12.0f};
	return Distance[GetLevel()];
}

float PlanetSimQuality::CloudStopTransmittance()
{
	// A ray stops once this little light gets through (dense clouds end rays early).
	static const float Threshold[] = {0.02f, 0.01f, 0.005f, 0.005f};
	return Threshold[GetLevel()];
}

float PlanetSimQuality::CloudTraceDistanceKm()
{
	// A cloud at 2 km is on the horizon 160 km away; towers stand out further.
	static const float Distance[] = {50.0f, 100.0f, 150.0f, 220.0f};
	return Distance[GetLevel()];
}

int32 PlanetSimQuality::CloudRenderTargetMode(bool bFromAbove)
{
	// 0 traces at quarter resolution and reconstructs at half over frames; 1 traces at half
	// resolution every frame, crisper and about 4 ms dearer from orbit on a GTX 1060. High
	// uses 1 from above, Epic always.
	return GetLevel() >= 3 || (GetLevel() == 2 && bFromAbove) ? 1 : 0;
}

void PlanetSimQuality::UpdateCloudView(bool bFromAbove)
{
	if (GIsEditor || !FApp::CanEverRender())
	{
		return;
	}
	static IConsoleVariable* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget.Mode"));
	const int32 Wanted = CloudRenderTargetMode(bFromAbove);
	if (Mode && Mode->GetInt() != Wanted)
	{
		Mode->Set(Wanted, ECVF_SetByGameSetting);
	}
}

float PlanetSimQuality::RockDensity()
{
	static const float Density[] = {0.3f, 0.6f, 1.0f, 1.5f};
	return Density[GetLevel()];
}
