#include "Flight/QualitySettings.h"

#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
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

	TAutoConsoleVariable<int32> CVarHeatHaze(TEXT("ps.HeatHaze"), -1,
		TEXT("Air bending light behind engines and at shock waves: 1 on, 0 off, -1 the preset's (High and Epic). Needs r.RefractionQuality 2."), ECVF_Default);

	template <typename T>
	void SetConsole(const TCHAR* Name, T Value, EConsoleVariableFlags Priority = ECVF_SetByGameSetting)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Value, Priority);
		}
	}

	void Apply(int32 Level)
	{
		Level = FMath::Clamp(Level, 0, 3);
		FString ShotPath;
		if (GConfig && !FParse::Value(FCommandLine::Get(), TEXT("PsScreenshot="), ShotPath))  // a screenshot run's preset is its own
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
		// Low and Medium hold 60 fps: a frame that would miss it is drawn at a lower resolution
		// (and upsampled; the clouds keep their history). High and Epic draw what they are asked to.
		SetConsole(TEXT("r.DynamicRes.FrameTimeBudget"), 16.4f);
		SetConsole(TEXT("r.DynamicRes.TargetedGPUHeadRoomPercentage"), 5.0f);
		SetConsole(TEXT("r.DynamicRes.MinScreenPercentage"), Level >= 1 ? 65.0f : 50.0f);
		SetConsole(TEXT("r.DynamicRes.MaxScreenPercentage"), FMath::Clamp(Levels.ResolutionQuality, 50.0f, 100.0f));
		SetConsole(TEXT("r.DynamicRes.OperationMode"), Level <= 1 ? 2 : 0);
		SetConsole(TEXT("r.Shadow.MaxResolution"), Level >= 3 ? 4096 : 2048);
		SetConsole(TEXT("r.Shadow.CSM.MaxCascades"), Level >= 2 ? 4 : 3);
		SetConsole(TEXT("r.ContactShadows"), Level >= 1 ? 1 : 0);
		SetConsole(TEXT("r.LensFlareQuality"), Level >= 1 ? 2 : 0);
		// Volumetric clouds: the render target mode follows the camera (CloudRenderTargetMode).
		SetConsole(TEXT("r.VolumetricRenderTarget.Mode"), PlanetSimQuality::CloudRenderTargetMode(0.0));
		// Composite the low-resolution clouds with a jittered bilinear upsample (keeping the
		// closest depth at edges). The default bilateral upsample hands TAA blocks of equal
		// pixels, which its neighbourhood clamp can't blend, so each ray's noise stayed.
		SetConsole(TEXT("r.VolumetricRenderTarget.UpsamplingMode"), 3);
		SetConsole(TEXT("r.VolumetricCloud.SkyAO"), Level >= 2 ? 1 : 0);
		// Stride over clear air (where the material's conservative density is zero) in steps
		// this many samples long. The stride must stay shorter than the smallest clouds: with
		// longer ones each ray hits or misses them by chance, which is grain again.
		static const int32 ClearAirStride[] = {3, 2, 2, 1};
		SetConsole(TEXT("r.VolumetricCloud.StepSizeOnZeroConservativeDensity"), ClearAirStride[Level]);
		// Ceilings for the component's sample scale (CloudSampleScale x 96 samples a ray),
		// with room for the ps.CloudViewSamples override.
		static const int32 ViewSamples[] = {256, 512, 768, 1024};
		// Rays shorter than this get proportionally fewer samples (the same step length).
		SetConsole(TEXT("r.VolumetricCloud.DistanceToSampleMaxCount"), Level >= 2 ? 25 : 20);
		// (Its temporal filter would be cheaper, but in UE 5.8 the game thread resets that filter's
		// history while the render thread uses it: no history, and now and then an assertion.)
		static const int32 ShadowMapResolution[] = {320, 576, 1024, 1536};
		static const int32 ShadowMapSamples[] = {6, 10, 24, 32};
		SetConsole(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"), ViewSamples[Level]);
		SetConsole(TEXT("r.VolumetricCloud.ReflectionRaySampleMaxCount"), Level >= 2 ? 24 : 10);
		SetConsole(TEXT("r.VolumetricCloud.ShadowMap.MaxResolution"), ShadowMapResolution[Level]);
		SetConsole(TEXT("r.VolumetricCloud.ShadowMap.RaySampleMaxCount"), ShadowMapSamples[Level]);
		// Seen from space the atmosphere is ray-marched for every pixel (5 ms at the engine's
		// own count for Medium).
		static const int32 SkySamples[] = {10, 12, 48, 96};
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

float PlanetSimQuality::AuroraResolution()
{
	static const float Share[] = {0.3f, 0.4f, 0.5f, 0.75f};
	return Share[GetLevel()];
}

int32 PlanetSimQuality::AuroraSteps()
{
	static const int32 Steps[] = {12, 16, 24, 40};
	return Steps[GetLevel()];
}

bool PlanetSimQuality::HeatHaze()
{
	const int32 Wanted = QualityPrivate::CVarHeatHaze.GetValueOnGameThread();
	return Wanted >= 0 ? Wanted > 0 : GetLevel() >= 2;
}

namespace QualityPrivate
{
	// Tuning overrides (0 = the preset's value): absolute samples per view ray / shadow ray.
	TAutoConsoleVariable<int32> CVarCloudViewSamples(TEXT("ps.CloudViewSamples"), 0,
		TEXT("Volumetric cloud samples along view rays (0: the preset's)."), ECVF_Default);
	TAutoConsoleVariable<float> CVarCloudTraceKm(TEXT("ps.CloudTraceKm"), 0.0f,
		TEXT("How far volumetric clouds are traced inside their layer, km (0: the preset's)."), ECVF_Default);
	TAutoConsoleVariable<int32> CVarCloudShadowSamples(TEXT("ps.CloudShadowSamples"), 0,
		TEXT("Volumetric cloud samples along rays towards the Sun (0: the preset's)."), ECVF_Default);
}

float PlanetSimQuality::CloudSampleScale(double UnderDeck)
{
	if (const int32 Samples = QualityPrivate::CVarCloudViewSamples.GetValueOnGameThread(); Samples > 0)
	{
		return Samples / 96.0f;
	}
	// The engine takes 96 x this samples along a view ray, spread over the traced distance
	// (up to 50-220 km). Too few and each ray lands in a cloud or skips it by chance: a
	// field of dots that frame blending can't smooth (each ray fills a block of pixels).
	static const float Samples[] = {128.0f, 192.0f, 384.0f, 768.0f};
	static const float DeckSamples[] = {256.0f, 480.0f, 720.0f, 1024.0f};  // steps of 0.1 km: longer ones are grain, or a smear
	return FMath::Lerp(Samples[GetLevel()], DeckSamples[GetLevel()], static_cast<float>(UnderDeck)) / 96.0f;
}

float PlanetSimQuality::CloudShadowSampleScale()
{
	if (const int32 Samples = QualityPrivate::CVarCloudShadowSamples.GetValueOnGameThread(); Samples > 0)
	{
		return Samples / 10.0f;
	}
	static const float Samples[] = {4.0f, 5.0f, 10.0f, 16.0f};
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

float PlanetSimQuality::CloudTraceDistanceKm(double UnderDeck)
{
	if (const float Km = QualityPrivate::CVarCloudTraceKm.GetValueOnGameThread(); Km > 0.0f)
	{
		return Km;
	}
	// A cloud at 2 km is on the horizon 160 km away; towers stand out further.
	static const float Distance[] = {50.0f, 100.0f, 150.0f, 220.0f};
	static const float DeckDistance[] = {40.0f, 45.0f, 60.0f, 90.0f};  // haze hides most of the rest
	return FMath::Lerp(Distance[GetLevel()], DeckDistance[GetLevel()], static_cast<float>(UnderDeck));
}

namespace
{
	constexpr double CloudsBelowKm = 30.0;   // a camera this high looks down on all clouds
	constexpr double FarCloudsKm = 3000.0;
}

int32 PlanetSimQuality::CloudRenderTargetMode(double AltitudeKm)
{
	// 0 traces at quarter resolution and rebuilds at half over 4 frames. 2 rebuilds at full over 16:
	// from orbit every small cloud stands out, for nothing. But it only tests whether a cloud is in
	// front of the scene or behind, with a depth in 16 bits (8 km steps at 12,000 km): no good inside
	// clouds and far out. 1 traces at half resolution every frame, 2-4 ms dearer on a GTX 1060: for
	// High and Epic.
	if (AltitudeKm > FarCloudsKm)
	{
		return 0;
	}
	if (GetLevel() >= 3)
	{
		return 1;
	}
	if (AltitudeKm > CloudsBelowKm)
	{
		return 2;
	}
	return GetLevel() == 2 ? 1 : 0;
}

void PlanetSimQuality::UpdateCloudView(double AltitudeKm)
{
	if (GIsEditor || !FApp::CanEverRender())
	{
		return;
	}
	const bool bFromAbove = AltitudeKm > CloudsBelowKm;
	static IConsoleVariable* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget.Mode"));
	const int32 Wanted = CloudRenderTargetMode(AltitudeKm);
	if (Mode && Mode->GetInt() != Wanted)
	{
		Mode->Set(Wanted, ECVF_SetByGameSetting);
	}
	// How the clouds are laid over the picture: jittered (3) lets TAA blend their grain; far out
	// that frayed the limb, where the bilateral one (4) is sharp.
	static IConsoleVariable* Upsampling = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget.UpsamplingMode"));
	const int32 WantedUpsampling = AltitudeKm > FarCloudsKm ? 4 : 3;
	if (Upsampling && Upsampling->GetInt() != WantedUpsampling)
	{
		Upsampling->Set(WantedUpsampling, ECVF_SetByGameSetting);
	}
	// The air in front of the clouds comes from a volume that reaches 96 km from the camera: from
	// orbit there was none, and low clouds were yellow (the sunlight down there is). Traced for
	// each pixel instead it costs 0.1 ms up there (0.6 near the ground, where it changes nothing).
	static IConsoleVariable* Haze = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricCloud.HighQualityAerialPerspective"));
	if (Haze && Haze->GetInt() != (bFromAbove ? 1 : 0))
	{
		Haze->Set(bFromAbove ? 1 : 0, ECVF_SetByGameSetting);
	}
}

float PlanetSimQuality::RockDensity()
{
	static const float Density[] = {0.3f, 0.6f, 1.0f, 1.5f};
	return Density[GetLevel()];
}
