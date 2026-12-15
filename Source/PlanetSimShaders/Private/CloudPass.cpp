#include "CloudPass.h"
#include "CloudGridParameters.h"
#include "CloudMaps.h"

#include "Engine/Texture.h"
#include "EngineModule.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RendererInterface.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"
#include "TextureResource.h"

#include <atomic>

DECLARE_GPU_STAT_NAMED(PlanetSimClouds, TEXT("PlanetSim clouds"));

class FCloudMakeShader : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudGridParameters, Grid)
		SHADER_PARAMETER(int32, PcLevel)
		SHADER_PARAMETER(FIntVector, PcPieceStart)
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float>, PcBefore)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float2>, OutGrid)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float>, OutNear)
		SHADER_PARAMETER(int32, PcShadeCells)
		SHADER_PARAMETER_ARRAY(FVector4f, PcShadeShown, [4])
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutShade)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutFrames)
	END_SHADER_PARAMETER_STRUCT()

	FCloudMakeShader() = default;
	FCloudMakeShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer) : FGlobalShader(Initializer) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

#define PLANETSIM_CLOUD_SHADER(Name) \
class Name : public FCloudMakeShader \
{ \
	DECLARE_GLOBAL_SHADER(Name); \
	SHADER_USE_PARAMETER_STRUCT(Name, FCloudMakeShader); \
};
PLANETSIM_CLOUD_SHADER(FCloudFillCS)
PLANETSIM_CLOUD_SHADER(FCloudNearStartCS)
PLANETSIM_CLOUD_SHADER(FCloudNearXCS)
PLANETSIM_CLOUD_SHADER(FCloudNearYCS)
PLANETSIM_CLOUD_SHADER(FCloudNearZCS)
PLANETSIM_CLOUD_SHADER(FCloudLightCS)
PLANETSIM_CLOUD_SHADER(FCloudShadeCS)
PLANETSIM_CLOUD_SHADER(FCloudShadeShownCS)
#undef PLANETSIM_CLOUD_SHADER

BEGIN_SHADER_PARAMETER_STRUCT(FCloudViewParameters, )
	SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneDepth)
	SHADER_PARAMETER(FVector4f, PcForward)
	SHADER_PARAMETER(FVector4f, PcRight)
	SHADER_PARAMETER(FVector4f, PcUp)
	SHADER_PARAMETER(FVector4f, PcViewRect)
	SHADER_PARAMETER(FVector4f, PcRayGrid)
	SHADER_PARAMETER(FVector4f, PcJitter)
	SHADER_PARAMETER(FVector4f, PcShow)
	SHADER_PARAMETER(float, PcMoonlight)
	SHADER_PARAMETER_ARRAY(FVector4f, PcFlashes, [2])
END_SHADER_PARAMETER_STRUCT()

class FCloudRaysCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCloudRaysCS);
	SHADER_USE_PARAMETER_STRUCT(FCloudRaysCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudGridParameters, Grid)
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudViewParameters, Scene)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutColor)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float2>, OutDistance)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Environment);
		Environment.SetDefine(TEXT("RAYS"), 1);
	}
};

// From high up, over the maps: where the rays meet the clouds,
class FCloudFindTopsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCloudFindTopsCS);
	SHADER_USE_PARAMETER_STRUCT(FCloudFindTopsCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudGridParameters, Grid)
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudMapParameters, Maps)
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudViewParameters, Scene)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutTops)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Environment);
		Environment.SetDefine(TEXT("RAYS"), 1);
		Environment.SetDefine(TEXT("PC_MAPS"), 1);
	}
};

// and what light comes from there.
class FCloudMapRaysCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCloudMapRaysCS);
	SHADER_USE_PARAMETER_STRUCT(FCloudMapRaysCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudGridParameters, Grid)
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudMapParameters, Maps)
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudViewParameters, Scene)
		SHADER_PARAMETER(FVector4f, PcMoon)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PcTops)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PcColorBefore)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, PcDistanceBefore)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutColor)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float2>, OutDistance)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, Environment);
		Environment.SetDefine(TEXT("RAYS"), 1);
		Environment.SetDefine(TEXT("PC_MAPS"), 1);
	}
};

class FCloudCoverCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCloudCoverCS);
	SHADER_USE_PARAMETER_STRUCT(FCloudCoverCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudViewParameters, Scene)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, PcColor)
		SHADER_PARAMETER_SAMPLER(SamplerState, PcSmooth)
		SHADER_PARAMETER(FVector2f, PcCoverSize)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, OutCover)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

class FCloudComposePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCloudComposePS);
	SHADER_USE_PARAMETER_STRUCT(FCloudComposePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudViewParameters, Scene)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, PcColor)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, PcDistance)
		SHADER_PARAMETER_SAMPLER(SamplerState, PcSmooth)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FCloudFillCS, "/PlanetSim/Private/CloudGrid.usf", "FillCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudNearStartCS, "/PlanetSim/Private/CloudGrid.usf", "NearStartCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudNearXCS, "/PlanetSim/Private/CloudGrid.usf", "NearXCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudNearYCS, "/PlanetSim/Private/CloudGrid.usf", "NearYCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudNearZCS, "/PlanetSim/Private/CloudGrid.usf", "NearZCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudLightCS, "/PlanetSim/Private/CloudGrid.usf", "LightCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudShadeCS, "/PlanetSim/Private/CloudGrid.usf", "ShadeCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudShadeShownCS, "/PlanetSim/Private/CloudGrid.usf", "ShadeShownCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudRaysCS, "/PlanetSim/Private/CloudGrid.usf", "RaysCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudFindTopsCS, "/PlanetSim/Private/CloudGrid.usf", "FindTopsCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudMapRaysCS, "/PlanetSim/Private/CloudGrid.usf", "RaysCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudComposePS, "/PlanetSim/Private/CloudGrid.usf", "ComposePS", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FCloudCoverCS, "/PlanetSim/Private/CloudGrid.usf", "CoverCS", SF_Compute);

namespace PlanetSimClouds
{
	namespace
	{
		constexpr int32 Levels = 5;          // the widest 1000 km across: to the horizon from 60 km up
		constexpr int32 ShadeLevels = 4;     // those that have shadows (CloudShade.ush)
		constexpr int32 Slots = Levels + 1;  // one to make a box anew in, while the others are shown
		constexpr int32 Cells = 256;         // across a box
		constexpr int32 Heights = 96;        // and up
		constexpr double FinestKm = 0.1;
		constexpr double Ratio = 2.5;
		constexpr double ReadShare = 0.42;  // of a box's width is read round the camera (PcRead)

		// A box is made in pieces: its clouds, then the way to the nearest one, then the light.
		constexpr int32 FillAcross = 64, FillDown = 8;  // columns of a piece
		constexpr int32 FillPieces = Cells / FillAcross * (Cells / FillDown);
		constexpr int32 NearPieces = 4;
		constexpr int32 LightPieces = Heights / 2 / 4;
		constexpr int32 AllPieces = FillPieces + NearPieces + LightPieces;

		TAutoConsoleVariable<float> CVarRays(TEXT("ps.CloudRays"), 0.0f, TEXT("Cloud rays per pixel across (0: the preset's)."), ECVF_RenderThreadSafe);
		TAutoConsoleVariable<int32> CVarWork(TEXT("ps.CloudWork"), 0, TEXT("Pieces of the cloud boxes made per frame (0: the preset's)."), ECVF_RenderThreadSafe);
		TAutoConsoleVariable<float> CVarBeyond(TEXT("ps.CloudMapsBeyond"), -1.0f, TEXT("From how many km off the maps of the clouds seen from above are shown instead of the boxes (-1: by height)."), ECVF_RenderThreadSafe);
		TAutoConsoleVariable<int32> CVarFreeze(TEXT("ps.CloudFreeze"), 0, TEXT("1: leave the cloud boxes as they are."), ECVF_RenderThreadSafe);

		FVector4f ToFloat(const FVector& V, double W = 0.0)
		{
			return FVector4f(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z), static_cast<float>(W));
		}

		// A box of one level, in the clouds' frame (km).
		struct FBox
		{
			bool bMade = false;
			int32 Slot = 0;
			double CellKm = 0.0;
			FVector East = FVector::ZeroVector, North = FVector::ZeroVector, Zenith = FVector::ZeroVector;
			FVector2D Middle = FVector2D::ZeroVector;
			FVector Sun = FVector::ZeroVector;  // its light is for
			int32 WeatherMaps = -1;             // its clouds are from
			double MadeAt = 0.0;                // s
		};

		double CellOf(int32 Level)
		{
			return FinestKm * FMath::Pow(Ratio, static_cast<double>(Level));
		}

		// Where to write how much of the screen they cover, once it can be written.
		FRHITexture* CoverTarget(const FFrame& Frame)
		{
			FRHITexture* Target = Frame.Cover && Frame.Cover->GetResource() ? Frame.Cover->GetResource()->TextureRHI.GetReference() : nullptr;
			return Target && EnumHasAnyFlags(Target->GetFlags(), TexCreate_UAV) ? Target : nullptr;
		}

		// Everything here belongs to the render thread.
		class FCloudPass
		{
		public:
			FFrame Frame;
			bool bShown = false;

			void Draw(FPostOpaqueRenderParameters& Parameters);

		private:
			// The grid's parameters for the boxes as shown, with Made in its level's place.
			void FillParameters(FCloudGridParameters& Out, const FBox* Made, int32 MadeLevel) const;
			void PlaceBox(FBox& Box, int32 Level, const FVector& Camera) const;
			FVector2D OnBox(const FBox& Box, const FVector& Camera) const;
			bool Wanted(int32 Level, double HeightKm) const;
			void StartNext();
			void Make(FRDGBuilder& GraphBuilder, int32 Pieces);
			void MakePiece(FRDGBuilder& GraphBuilder);
			void Relight(FRDGBuilder& GraphBuilder, int32 Pieces);
			void AddLight(FRDGBuilder& GraphBuilder, const FBox& Box, int32 Level, int32 Piece);
			bool DrawShadows(FRDGBuilder& GraphBuilder, double Passed);
			void DrawShadow(FRDGBuilder& GraphBuilder, FRHITexture* Shade, FRHITexture* Frames, int32 Level);

			TRefCountPtr<IPooledRenderTarget> CloudsTarget, LitTarget, GapsTarget, WorkTargets[2];
			FRDGTextureRef Clouds = nullptr, Lit = nullptr, Gaps = nullptr, Work[2] = {};

			FBox Boxes[Levels];
			int32 SpareSlot = Levels;
			int32 Making = INDEX_NONE;  // the level
			FBox MadeBox;
			int32 Piece = 0;
			int32 Lighting = INDEX_NONE;  // the level whose light follows the Sun
			int32 LightPiece = 0;
			uint32 StaleShadows = 0;  // a bit for each level
			struct FShadow
			{
				FShadowFade Fade;
				FBox Box;  // the map is of
				FVector Sun = FVector::ZeroVector;  // and for
				FVector4f Shown = FVector4f(-1.0f, 0.0f, 0.0f, 0.0f);  // what the light function has been told
			};
			FShadow Shadows[ShadeLevels];
			FCloudMaps Maps;
			float MapPart = 0.0f;  // how much of them is shown instead of the boxes

			FVector Camera = FVector::ZeroVector, Sun = FVector::UpVector;  // in the clouds' frame; km
			double HeightKm = 0.0;
			double Now = 0.0;
			FVector LastCamera = FVector::ZeroVector, Velocity = FVector::ZeroVector;  // km/s
		};

		FCloudPass* Pass = nullptr;
		FDelegateHandle PassHandle;
		std::atomic<bool> bReady{false}, bShadowsDrawn{false};
		std::atomic<int32> MadeCount{0}, LitCount{0};

		FVector2D FCloudPass::OnBox(const FBox& Box, const FVector& At) const
		{
			const double Along = Frame.RadiusKm / FMath::Max(FVector::DotProduct(At, Box.Zenith), 1.0);
			return FVector2D(FVector::DotProduct(At, Box.East), FVector::DotProduct(At, Box.North)) * Along;
		}

		// From high up the near boxes hold nothing that is read.
		bool FCloudPass::Wanted(int32 Level, double Height) const
		{
			return Level == Levels - 1 || Height - TopKm < ReadShare * Cells * CellOf(Level);
		}

		void FCloudPass::PlaceBox(FBox& Box, int32 Level, const FVector& At) const
		{
			// The frame stays while it can: then the clouds of a new box are those of the old one, cell by cell.
			const FBox& Old = Boxes[Level];
			const FVector Up = At.GetSafeNormal();
			if (Old.bMade && FVector::DotProduct(Old.Zenith, Up) > FMath::Cos(150.0 / Frame.RadiusKm))
			{
				Box.East = Old.East;
				Box.North = Old.North;
				Box.Zenith = Old.Zenith;
			}
			else
			{
				Box.Zenith = Up;
				Box.East = FVector::CrossProduct(FMath::Abs(Up.Z) < 0.95 ? FVector::ZAxisVector : FVector::XAxisVector, Up).GetSafeNormal();
				Box.North = FVector::CrossProduct(Up, Box.East);
			}
			Box.CellKm = CellOf(Level);
			const double Snap = 8.0 * Box.CellKm;
			const FVector2D Over = OnBox(Box, At);
			Box.Middle = FVector2D(FMath::RoundToDouble(Over.X / Snap) * Snap, FMath::RoundToDouble(Over.Y / Snap) * Snap);
			Box.Slot = SpareSlot;
			Box.Sun = Sun;
			Box.WeatherMaps = Frame.WeatherMaps;
			Box.bMade = false;
		}

		void FCloudPass::FillParameters(FCloudGridParameters& Out, const FBox* Made, int32 MadeLevel) const
		{
			Out.PcShape = Frame.Shape->GetResource()->TextureRHI;
			Out.PcBillows = Frame.Billows->GetResource()->TextureRHI;
			Out.PcFeathers = Frame.Feathers->GetResource()->TextureRHI;
			Out.PcWeatherA = Frame.WeatherA->GetResource()->TextureRHI;
			Out.PcWeatherB = Frame.WeatherB->GetResource()->TextureRHI;
			Out.PcClouds = Clouds;
			Out.PcLit = Lit;
			Out.PcGaps = Gaps;
			Out.PcWrap = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
			Out.PcLatLon = TStaticSamplerState<SF_Bilinear, AM_Wrap, AM_Clamp, AM_Clamp>::GetRHI();
			Out.PcClamp = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			Out.PcCamera = ToFloat(Camera, HeightKm);
			Out.PcSun = ToFloat(Sun);
			Out.PcGrid = FVector4f(Cells, Heights, Levels, static_cast<float>(FinestKm));
			Out.PcGrid2 = FVector4f(static_cast<float>(Ratio), static_cast<float>(TopKm), static_cast<float>(Frame.RadiusKm), Slots);
			// A level that isn't made yet, or not wanted up here, shows the next one's.
			const FBox* Shown = nullptr;
			for (int32 Level = MaxLevels - 1; Level >= 0; --Level)
			{
				const FBox* Box = Level >= Levels ? nullptr : (Made && Level == MadeLevel ? Made : &Boxes[Level]);
				Shown = Box && (Box == Made || Box->bMade) ? Box : Shown;
				const FBox& From = Shown ? *Shown : Boxes[Levels - 1];
				Out.PcEast[Level] = ToFloat(From.East, From.Middle.X);
				Out.PcNorth[Level] = ToFloat(From.North, From.Middle.Y);
				Out.PcZenith[Level] = ToFloat(From.Zenith, From.CellKm);
				Out.PcBox[Level] = FVector4f(From.Slot, 0.0f, 0.0f, 0.0f);
			}
			const float C = static_cast<float>(FMath::Cos(Frame.Carried)), S = static_cast<float>(FMath::Sin(Frame.Carried));
			Out.PcToBody[0] = FVector4f(C, -S, 0.0f, 0.0f);
			Out.PcToBody[1] = FVector4f(S, C, 0.0f, 0.0f);
			Out.PcCyclone = Frame.Cyclone;
			Out.PcToBody[2] = FVector4f(0.0f, 0.0f, 1.0f, 0.0f);
		}

		template <typename TShader>
		void AddMakePass(FRDGBuilder& GraphBuilder, FCloudMakeShader::FParameters* Parameters, const FIntVector& Groups)
		{
			const TShaderMapRef<TShader> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds box %d", Parameters->PcLevel), Shader, Parameters, Groups);
		}

		void FCloudPass::AddLight(FRDGBuilder& GraphBuilder, const FBox& Box, int32 Level, int32 Slab)
		{
			FCloudMakeShader::FParameters* P = GraphBuilder.AllocParameters<FCloudMakeShader::FParameters>();
			FillParameters(P->Grid, &Box, Level);
			P->Grid.PcSun = ToFloat(Box.Sun);
			P->PcLevel = Level;
			P->PcPieceStart = FIntVector(0, 0, Slab * 4);
			P->OutGrid = GraphBuilder.CreateUAV(Lit);
			AddMakePass<FCloudLightCS>(GraphBuilder, P, FIntVector(Cells / 16, Cells / 16, 1));
		}

		void FCloudPass::MakePiece(FRDGBuilder& GraphBuilder)
		{
			if (Piece >= FillPieces + NearPieces)
			{
				AddLight(GraphBuilder, MadeBox, Making, Piece - FillPieces - NearPieces);
				return;
			}
			FCloudMakeShader::FParameters* P = GraphBuilder.AllocParameters<FCloudMakeShader::FParameters>();
			FillParameters(P->Grid, &MadeBox, Making);
			P->PcLevel = Making;
			if (Piece < FillPieces)
			{
				P->PcPieceStart = FIntVector(Piece % (Cells / FillAcross) * FillAcross, Piece / (Cells / FillAcross) * FillDown, 0);
				P->OutGrid = GraphBuilder.CreateUAV(Clouds);
				AddMakePass<FCloudFillCS>(GraphBuilder, P, FIntVector(FillAcross / 8, FillDown / 8, 1));
				return;
			}
			const int32 Step = Piece - FillPieces;
			P->PcBefore = Step > 0 ? Work[1 - Step % 2] : nullptr;
			P->OutNear = GraphBuilder.CreateUAV(Step == 3 ? Gaps : Work[Step % 2]);
			const FIntVector Groups(Cells / 16, Cells / 16, Heights / 8);
			switch (Step)
			{
			case 0: AddMakePass<FCloudNearStartCS>(GraphBuilder, P, Groups); break;
			case 1: AddMakePass<FCloudNearXCS>(GraphBuilder, P, Groups); break;
			case 2: AddMakePass<FCloudNearYCS>(GraphBuilder, P, Groups); break;
			default: AddMakePass<FCloudNearZCS>(GraphBuilder, P, Groups); break;
			}
		}

		// The level that needs a new box most.
		void FCloudPass::StartNext()
		{
			double Most = 0.5;
			int32 Next = INDEX_NONE;
			for (int32 Level = 0; Level < Levels; ++Level)
			{
				const FBox& Box = Boxes[Level];
				if (!Wanted(Level, HeightKm))
				{
					continue;
				}
				double Need = 0.0;
				if (!Box.bMade)
				{
					Need = 1000.0 + Level;  // the widest first: the others show it meanwhile
				}
				else
				{
					// How much of the spare rim the camera has used up, and how much it will have in a second.
					const double Rim = (0.5 - ReadShare) * Cells * Box.CellKm;
					const FVector2D Off = (OnBox(Box, Camera + Velocity) - Box.Middle).GetAbs();
					Need = FMath::Max(Off.X, Off.Y) / Rim;
					if (Box.WeatherMaps != Frame.WeatherMaps)
					{
						Need = FMath::Max(Need, 0.45 + 0.05 * (Now - Box.MadeAt) / (Level + 1.0));
					}
				}
				if (Need > Most)
				{
					Most = Need;
					Next = Level;
				}
			}
			if (Next != INDEX_NONE)
			{
				Making = Next;
				Piece = 0;
				const double CameraSpeed = Velocity.Size();
				// A little ahead, but never so far that the camera's own place leaves the part that is read.
				const FVector Ahead = CameraSpeed > 0.0 ? Velocity * FMath::Min(1.0, 0.04 * Cells * CellOf(Next) / CameraSpeed) : FVector::ZeroVector;
				PlaceBox(MadeBox, Next, Boxes[Next].bMade ? Camera + Ahead : Camera);
			}
		}

		void FCloudPass::Make(FRDGBuilder& GraphBuilder, int32 Pieces)
		{
			for (int32 I = 0; I < Pieces; ++I)
			{
				if (Making == INDEX_NONE)
				{
					StartNext();
					if (Making == INDEX_NONE)
					{
						return;
					}
				}
				MakePiece(GraphBuilder);
				if (++Piece == AllPieces)
				{
					const int32 Old = Boxes[Making].bMade ? Boxes[Making].Slot : INDEX_NONE;
					MadeBox.bMade = true;
					MadeBox.MadeAt = Now;
					Boxes[Making] = MadeBox;
					// The slot it leaves, or one nobody shows.
					bool bTaken[Slots] = {};
					for (const FBox& Box : Boxes)
					{
						bTaken[Box.Slot] |= Box.bMade;
					}
					SpareSlot = Old;
					for (int32 Slot = 0; SpareSlot == INDEX_NONE && Slot < Slots; ++Slot)
					{
						SpareSlot = bTaken[Slot] ? INDEX_NONE : Slot;
					}
					Lighting = Lighting == Making ? INDEX_NONE : Lighting;
					Making = INDEX_NONE;
					StaleShadows = (1u << ShadeLevels) - 1;  // (each reads the others' boxes too)
					++MadeCount;
				}
			}
		}

		// The Sun moves on: the light in the boxes follows it in steps too small to see.
		void FCloudPass::Relight(FRDGBuilder& GraphBuilder, int32 Pieces)
		{
			const double Step = FMath::DegreesToRadians(0.15);
			for (int32 I = 0; I < Pieces; ++I)
			{
				if (Lighting == INDEX_NONE)
				{
					double Most = Step;
					for (int32 Level = 0; Level < Levels; ++Level)
					{
						const double Angle = FVector::CrossProduct(Boxes[Level].Sun, Sun).Size();
						if (Boxes[Level].bMade && Level != Making && Wanted(Level, HeightKm) && Angle > Most)
						{
							Most = Angle;
							Lighting = Level;
						}
					}
					if (Lighting == INDEX_NONE)
					{
						return;
					}
					LightPiece = 0;
					Boxes[Lighting].Sun = Sun;
				}
				AddLight(GraphBuilder, Boxes[Lighting], Lighting, LightPiece);
				if (++LightPiece == LightPieces)
				{
					StaleShadows |= Lighting < ShadeLevels ? 1u << Lighting : 0u;
					Lighting = INDEX_NONE;
					++LitCount;
				}
			}
		}

		// One level's shadows a frame, when its clouds or the Sun have changed. Until then the old ones stay in use.
		// Whether they are all there.
		bool FCloudPass::DrawShadows(FRDGBuilder& GraphBuilder, double Passed)
		{
			if (!Frame.Shade || !Frame.ShadeFrames || !Frame.Shade->GetResource() || !Frame.ShadeFrames->GetResource())
			{
				return true;
			}
			FRHITexture* Shade = Frame.Shade->GetResource()->TextureRHI;
			FRHITexture* Frames = Frame.ShadeFrames->GetResource()->TextureRHI;
			if (!Shade || !Frames || Shade->GetDesc().Extent.X != ShadeSize)
			{
				return true;
			}
			bool bAllThere = true, bDrewOne = false, bTell = false;
			for (int32 Level = 0; Level < ShadeLevels; ++Level)
			{
				const FBox& Box = Boxes[Level];
				FShadow& Shadow = Shadows[Level];
				const double Width = Cells * CellOf(Level);
				const bool bFollowed = Box.bMade && Wanted(Level, HeightKm);
				bool bElsewhere = false;
				if (bFollowed && Shadow.Fade.bDrawn)
				{
					const FVector BoxMiddle = Box.Zenith * Frame.RadiusKm + Box.East * Box.Middle.X + Box.North * Box.Middle.Y;
					const FVector2D Off = (OnBox(Shadow.Box, BoxMiddle) - Shadow.Box.Middle).GetAbs();
					bElsewhere = FVector::DotProduct(BoxMiddle, Shadow.Box.Zenith) <= 0.0 || FMath::Max(Off.X, Off.Y) > 0.25 * Width;
				}
				const double SunMoved = FMath::Acos(FMath::Clamp(FVector::DotProduct(Shadow.Sun, Sun), -1.0, 1.0));
				bAllThere &= Shadow.Fade.Advance(bFollowed, bElsewhere, SunMoved, Passed);
				const bool bDue = bFollowed && (StaleShadows & 1u << Level) != 0;
				if (!bDue || bDrewOne || !Shadow.Fade.CanDraw(bElsewhere))
				{
					bAllThere &= !bDue;
				}
				else
				{
					bDrewOne = true;
					Shadow.Fade.bDrawn = true;
					Shadow.Box = Box;
					Shadow.Sun = Sun;
					StaleShadows &= ~(1u << Level);
					DrawShadow(GraphBuilder, Shade, Frames, Level);
					bAllThere &= Shadow.Fade.Share >= 1.0f;
				}
				// The part that is shown glides along with the camera, and not with the box in strides.
				FVector2D Place = FVector2D::ZeroVector;
				if (Shadow.Fade.bDrawn && FVector::DotProduct(Camera, Shadow.Box.Zenith) > 0.0)
				{
					const double Most = 0.5 - ReadShare;
					Place = (OnBox(Shadow.Box, Camera) - Shadow.Box.Middle) / Width;
					Place = FVector2D(FMath::Clamp(Place.X, -Most, Most), FMath::Clamp(Place.Y, -Most, Most));
				}
				const FVector4f Shown(Shadow.Fade.Share, static_cast<float>(Place.X), static_cast<float>(Place.Y), 0.0f);
				bTell |= !Shown.Equals(Shadow.Shown, 1.0e-5f);
				Shadow.Shown = Shown;
			}
			if (bTell)
			{
				FCloudMakeShader::FParameters* P = GraphBuilder.AllocParameters<FCloudMakeShader::FParameters>();
				FillParameters(P->Grid, nullptr, INDEX_NONE);
				for (int32 Level = 0; Level < ShadeLevels; ++Level)
				{
					P->PcShadeShown[Level] = Shadows[Level].Shown;
				}
				P->OutFrames = GraphBuilder.CreateUAV(RegisterExternalTexture(GraphBuilder, Frames, TEXT("PlanetSim.CloudShadeFrames")));
				AddMakePass<FCloudShadeShownCS>(GraphBuilder, P, FIntVector(1, 1, 1));
			}
			bShadowsDrawn = true;
			return bAllThere;
		}

		void FCloudPass::DrawShadow(FRDGBuilder& GraphBuilder, FRHITexture* Shade, FRHITexture* Frames, int32 Level)
		{
			FCloudMakeShader::FParameters* P = GraphBuilder.AllocParameters<FCloudMakeShader::FParameters>();
			FillParameters(P->Grid, nullptr, INDEX_NONE);
			P->PcLevel = Level;
			P->PcShadeCells = ShadeSize / 2;
			P->OutShade = GraphBuilder.CreateUAV(RegisterExternalTexture(GraphBuilder, Shade, TEXT("PlanetSim.CloudShade")));
			P->OutFrames = GraphBuilder.CreateUAV(RegisterExternalTexture(GraphBuilder, Frames, TEXT("PlanetSim.CloudShadeFrames")));
			AddMakePass<FCloudShadeCS>(GraphBuilder, P, FIntVector(ShadeSize / 16, ShadeSize / 16, 1));
		}

		void FCloudPass::Draw(FPostOpaqueRenderParameters& Parameters)
		{
			if (!bShown || !Parameters.View || !Parameters.GraphBuilder || !Parameters.ColorTexture || !Parameters.DepthTexture)
			{
				return;
			}
			// FViewInfo is the renderer's own; it is an FSceneView first of all.
			const FSceneView& View = *reinterpret_cast<const FSceneView*>(Parameters.View);
			if (!View.Family || View.Family->Scene != Frame.Scene || View.bIsSceneCapture || View.bIsReflectionCapture || View.bIsPlanarReflection)
			{
				return;
			}
			for (const UTexture* Texture : {Frame.Shape, Frame.Billows, Frame.Feathers, Frame.WeatherA, Frame.WeatherB})
			{
				if (!Texture || !Texture->GetResource() || !Texture->GetResource()->TextureRHI)
				{
					return;
				}
			}
			if (Parameters.ProjMatrix.M[3][3] != 0.0)
			{
				return;  // no perspective
			}
			FRDGBuilder& GraphBuilder = *Parameters.GraphBuilder;
			RDG_EVENT_SCOPE_STAT(GraphBuilder, PlanetSimClouds, "PlanetSim clouds");

			// The camera in the clouds' frame.
			auto ToClouds = [this](const FVector& V) {
				return FVector(FVector::DotProduct(V, Frame.AxisX), FVector::DotProduct(V, Frame.AxisY), FVector::DotProduct(V, Frame.AxisZ));
			};
			const FVector At = ToClouds(Parameters.ViewMatrix.Inverse().GetOrigin() - Frame.Centre) * 1.0e-5;
			const double Time = View.Family->Time.GetRealTimeSeconds();
			const double Passed = Time - Now;
			Velocity = Passed > 1.0e-4 && Passed < 0.5 ? FMath::Lerp(Velocity, (At - LastCamera) / Passed, 0.2) : FVector::ZeroVector;
			LastCamera = At;
			Now = Time;
			Camera = At;
			HeightKm = At.Size() - Frame.RadiusKm;
			Sun = ToClouds(Frame.ToLight).GetSafeNormal();

			auto Keep = [&GraphBuilder](TRefCountPtr<IPooledRenderTarget>& Target, const TCHAR* Name, const FIntVector& Size, EPixelFormat Format, float Empty) {
				if (Target)
				{
					return GraphBuilder.RegisterExternalTexture(Target);
				}
				const FRDGTextureRef Texture = GraphBuilder.CreateTexture(
					FRDGTextureDesc::Create3D(Size, Format, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), Name);
				AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(Texture), FVector4f(Empty, 0.0f, 0.0f, 0.0f));
				Target = GraphBuilder.ConvertToExternalTexture(Texture);
				return Texture;
			};
			const FIntVector Half(Cells / 2, Cells / 2, Heights / 2);
			Clouds = Keep(CloudsTarget, TEXT("PlanetSim.Clouds"), FIntVector(Cells, Cells * Slots, Heights), PF_G16R16F, -1.0f);
			Lit = Keep(LitTarget, TEXT("PlanetSim.CloudLight"), FIntVector(Half.X, Half.Y * Slots, Half.Z), PF_G16R16F, 0.0f);
			Gaps = Keep(GapsTarget, TEXT("PlanetSim.CloudGaps"), FIntVector(Half.X, Half.Y * Slots, Half.Z), PF_R16F, 0.0f);
			Work[0] = Keep(WorkTargets[0], TEXT("PlanetSim.CloudGapsA"), Half, PF_R16F, 0.0f);
			Work[1] = Keep(WorkTargets[1], TEXT("PlanetSim.CloudGapsB"), Half, PF_R16F, 0.0f);

			// After a jump the old boxes are of no use.
			int32 Missing = 0;
			for (int32 Level = 0; Level < Levels; ++Level)
			{
				FBox& Box = Boxes[Level];
				if (Box.bMade)
				{
					const FVector2D Off = (OnBox(Box, Camera) - Box.Middle).GetAbs();
					if (FVector::DotProduct(Box.Zenith, Camera) < 0.5 * Frame.RadiusKm || FMath::Max(Off.X, Off.Y) > 0.3 * Cells * Box.CellKm)
					{
						Box.bMade = false;
						Making = INDEX_NONE;
						if (Lighting == Level)
						{
							Lighting = INDEX_NONE;
						}
					}
				}
				Missing += Box.bMade || !Wanted(Level, HeightKm) ? 0 : 1;
			}
			const bool bAll = Missing == 0;
			if (CVarFreeze.GetValueOnRenderThread() == 0 || !bAll)
			{
				// Little by little; quickly when most are missing (the start, a jump).
				const int32 Pieces = CVarWork.GetValueOnRenderThread() > 0 ? CVarWork.GetValueOnRenderThread() : Frame.Work;
				Make(GraphBuilder, Missing == 0 ? Pieces : (Missing == 1 ? 2 * Pieces : FMath::Max(8 * Pieces, 40)));
				Relight(GraphBuilder, bAll ? 2 : 0);
			}
			const bool bShadowsThere = DrawShadows(GraphBuilder, Passed);
			// From high up the maps take over, which are made on the way there.
			if (HeightKm > 0.6 * MapsFromKm)
			{
				if (CVarFreeze.GetValueOnRenderThread() == 0 || !Maps.IsReady())
				{
					FCloudGridParameters Common;
					FillParameters(Common, nullptr, INDEX_NONE);
					const int32 Pieces = CVarWork.GetValueOnRenderThread() > 0 ? CVarWork.GetValueOnRenderThread() : Frame.Work;
					const double C = FMath::Cos(Frame.Carried), S = FMath::Sin(Frame.Carried);
					FCloudMaps::FMoment Moment;
					Moment.Camera = Camera;
					Moment.Velocity = Velocity;
					Moment.RadiusKm = Frame.RadiusKm;
					Moment.Now = Now;
					Moment.WeatherTime = Frame.WeatherTime;
					Moment.Cyclone = FVector(C * Frame.Cyclone.X + S * Frame.Cyclone.Y, C * Frame.Cyclone.Y - S * Frame.Cyclone.X, Frame.Cyclone.Z);
					Moment.CycloneEye = Frame.Cyclone.W;
					Maps.Update(GraphBuilder, Moment, Common, Pieces);
				}
			}
			else if (HeightKm < 0.4 * MapsFromKm)
			{
				Maps.Free();
			}
			const float MapsWanted = HeightKm > MapsFromKm && Maps.IsUsable() ? 1.0f : 0.0f;
			MapPart = FMath::FInterpConstantTo(MapPart, MapsWanted, static_cast<float>(FMath::Clamp(Passed, 0.0, 0.1)), 1.5f);
			if (!Boxes[Levels - 1].bMade && MapsWanted > 0.0f)
			{
				MapPart = 1.0f;
			}
			bReady = bAll && bShadowsThere && (HeightKm <= MapsFromKm || (Maps.IsReady() && MapPart == MapsWanted));
			// Beyond this many km: at first behind the horizon, from 18 km on where the boxes' cells get too wide for small clouds, and then all the way in.
			double Beyond = HeightKm < 26.0 ? 320.0 * FMath::Pow(32.0 / 320.0, FMath::Clamp((HeightKm - MapsFromKm) / (18.0 - MapsFromKm), 0.0, 1.0)) :
				FMath::GetMappedRangeValueClamped(FVector2D(26.0, MapsOnlyKm), FVector2D(32.0, 20.0), HeightKm);
			Beyond = CVarBeyond.GetValueOnRenderThread() >= 0.0f ? CVarBeyond.GetValueOnRenderThread() : Beyond;
			if (HeightKm > MapsOnlyKm || !Boxes[Levels - 1].bMade)
			{
				Beyond = 0.0;
			}
			const bool bBoxesToo = MapPart < 1.0f || Beyond > 0.0;
			if ((!Boxes[Levels - 1].bMade && MapPart <= 0.0f) || Frame.Share <= 0.0f)
			{
				return;
			}

			// Rays, without the anti-aliasing's jitter.
			const FIntRect Rect = Parameters.ViewportRect;
			const float PerPixel = FMath::Clamp(CVarRays.GetValueOnRenderThread() > 0.0f ? CVarRays.GetValueOnRenderThread() : Frame.RaysPerPixel, 0.2f, 1.0f);
			const FIntPoint Rays(FMath::CeilToInt(Rect.Width() * PerPixel), FMath::CeilToInt(Rect.Height() * PerPixel));
			const FMatrix& ToView = Parameters.ViewMatrix;
			const FMatrix& ToClip = Parameters.ProjMatrix;
			FCloudViewParameters Scene;
			Scene.View = TUniformBufferRef<FViewUniformShaderParameters>(Parameters.ViewUniformBuffer);
			Scene.SceneDepth = Parameters.DepthTexture;
			const FVector2D Jitter = View.ViewMatrices.GetTemporalAAJitter();
			const FVector Right = ToClouds(ToView.GetColumn(0)) / ToClip.M[0][0], Up = ToClouds(ToView.GetColumn(1)) / ToClip.M[1][1];
			Scene.PcForward = ToFloat(ToClouds(ToView.GetColumn(2)) - Right * (ToClip.M[2][0] - Jitter.X) - Up * (ToClip.M[2][1] - Jitter.Y));
			Scene.PcRight = ToFloat(Right);
			Scene.PcUp = ToFloat(Up);
			Scene.PcViewRect = FVector4f(Rect.Min.X, Rect.Min.Y, Rect.Width(), Rect.Height());
			Scene.PcRayGrid = FVector4f(Rays.X, Rays.Y, 1.0f / Rays.X, 1.0f / Rays.Y);
			Scene.PcJitter = FVector4f(0.5 * Jitter.X * Rect.Width(), -0.5 * Jitter.Y * Rect.Height(), MapPart, Beyond);

			const FIntPoint Size(FMath::DivideAndRoundUp(Rays.X, 8) * 8, FMath::DivideAndRoundUp(Rays.Y, 8) * 8);
			Scene.PcShow = FVector4f(Frame.Share, 0.0f, 1.0f / Size.X, 1.0f / Size.Y);
			Scene.PcMoonlight = Frame.Moonlight;
			Scene.PcFlashes[0] = Frame.Flashes[0];
			Scene.PcFlashes[1] = Frame.Flashes[1];
			auto OfRays = [&GraphBuilder, &Size](EPixelFormat Format, const TCHAR* Name) {
				return GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(Size, Format, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), Name);
			};
			FRDGTextureRef Color = OfRays(PF_FloatRGBA, TEXT("PlanetSim.CloudColor"));
			FRDGTextureRef Distance = OfRays(PF_G32R32F, TEXT("PlanetSim.CloudDistance"));
			if (bBoxesToo)
			{
				FCloudRaysCS::FParameters* P = GraphBuilder.AllocParameters<FCloudRaysCS::FParameters>();
				FillParameters(P->Grid, nullptr, INDEX_NONE);
				P->Scene = Scene;
				P->OutColor = GraphBuilder.CreateUAV(Color);
				P->OutDistance = GraphBuilder.CreateUAV(Distance);
				const TShaderMapRef<FCloudRaysCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds rays %dx%d", Rays.X, Rays.Y), Shader, P, FIntVector(Size.X / 8, Size.Y / 8, 1));
			}
			if (MapPart > 0.0f)
			{
				const FRDGTextureRef Tops = OfRays(PF_A32B32G32R32F, TEXT("PlanetSim.CloudTops"));
				{
					FCloudFindTopsCS::FParameters* P = GraphBuilder.AllocParameters<FCloudFindTopsCS::FParameters>();
					FillParameters(P->Grid, nullptr, INDEX_NONE);
					Maps.FillParameters(GraphBuilder, P->Grid, P->Maps);
					P->Scene = Scene;
					P->OutTops = GraphBuilder.CreateUAV(Tops);
					const TShaderMapRef<FCloudFindTopsCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
					FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds tops %dx%d", Rays.X, Rays.Y), Shader, P, FIntVector(Size.X / 8, Size.Y / 8, 1));
				}
				FCloudMapRaysCS::FParameters* P = GraphBuilder.AllocParameters<FCloudMapRaysCS::FParameters>();
				FillParameters(P->Grid, nullptr, INDEX_NONE);
				Maps.FillParameters(GraphBuilder, P->Grid, P->Maps);
				P->Scene = Scene;
				P->PcMoon = ToFloat(ToClouds(Frame.ToMoon).GetSafeNormal(), Frame.MoonBright);
				P->PcTops = Tops;
				P->PcColorBefore = bBoxesToo ? Color : GSystemTextures.GetBlackDummy(GraphBuilder);
				P->PcDistanceBefore = bBoxesToo ? Distance : GSystemTextures.GetBlackDummy(GraphBuilder);
				if (bBoxesToo)
				{
					Color = OfRays(PF_FloatRGBA, TEXT("PlanetSim.CloudColorBoth"));
					Distance = OfRays(PF_G32R32F, TEXT("PlanetSim.CloudDistanceBoth"));
				}
				P->OutColor = GraphBuilder.CreateUAV(Color);
				P->OutDistance = GraphBuilder.CreateUAV(Distance);
				const TShaderMapRef<FCloudMapRaysCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds rays from above %dx%d", Rays.X, Rays.Y), Shader, P, FIntVector(Size.X / 8, Size.Y / 8, 1));
			}
			if (FRHITexture* Target = CoverTarget(Frame))
			{
				const FIntPoint Extent = Target->GetDesc().Extent;
				const FRDGTextureRef Cover = RegisterExternalTexture(GraphBuilder, Target, TEXT("PlanetSim.CloudCover"));
				FCloudCoverCS::FParameters* P = GraphBuilder.AllocParameters<FCloudCoverCS::FParameters>();
				P->Scene = Scene;
				P->PcColor = Color;
				P->PcSmooth = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
				P->PcCoverSize = FVector2f(1.0f / Extent.X, 1.0f / Extent.Y);
				P->OutCover = GraphBuilder.CreateUAV(Cover);
				const TShaderMapRef<FCloudCoverCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds cover"), Shader, P, FIntVector(FMath::DivideAndRoundUp(Extent.X, 8), FMath::DivideAndRoundUp(Extent.Y, 8), 1));
				// The materials of this frame's sky read it.
				GraphBuilder.UseExternalAccessMode(Cover, ERHIAccess::SRVMask);
			}
			{
				FCloudComposePS::FParameters* P = GraphBuilder.AllocParameters<FCloudComposePS::FParameters>();
				P->Scene = Scene;
				P->PcColor = Color;
				P->PcDistance = Distance;
				P->PcSmooth = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
				P->RenderTargets[0] = FRenderTargetBinding(Parameters.ColorTexture, ERenderTargetLoadAction::ELoad);
				const TShaderMapRef<FCloudComposePS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
				FPixelShaderUtils::AddFullscreenPass(GraphBuilder, GetGlobalShaderMap(GMaxRHIFeatureLevel), RDG_EVENT_NAME("Clouds over the scene"), Shader, P, Rect,
					TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_SourceAlpha>::GetRHI());
			}
		}
	}

	void Show(const FFrame& Frame)
	{
		check(IsInGameThread());
		ENQUEUE_RENDER_COMMAND(PlanetSimCloudsShow)([Frame](FRHICommandListImmediate&) {
			if (!Pass)
			{
				Pass = new FCloudPass;
				PassHandle = GetRendererModule().RegisterPostOpaqueRenderDelegate(
					FPostOpaqueRenderDelegate::CreateLambda([](FPostOpaqueRenderParameters& Parameters) { Pass->Draw(Parameters); }));
			}
			Pass->Frame = Frame;
			Pass->bShown = true;
		});
	}

	void Hide()
	{
		ENQUEUE_RENDER_COMMAND(PlanetSimCloudsHide)([](FRHICommandListImmediate& CommandList) {
			if (Pass)
			{
				if (FRHITexture* Target = CoverTarget(Pass->Frame))
				{
					FRDGBuilder GraphBuilder(CommandList);
					AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(RegisterExternalTexture(GraphBuilder, Target, TEXT("PlanetSim.CloudCover"))), 0.0f);
					GraphBuilder.Execute();
				}
				// The boxes' memory goes back too.
				GetRendererModule().RemovePostOpaqueRenderDelegate(PassHandle);
				delete Pass;
				Pass = nullptr;
			}
			bReady = false;
			bShadowsDrawn = false;
		});
	}

	bool IsReady()
	{
		return bReady;
	}

	bool AreShadowsDrawn()
	{
		return bShadowsDrawn;
	}

	FString Describe()
	{
		return FString::Printf(TEXT("ready %d, boxes made %d, relit %d"), bReady.load() ? 1 : 0, MadeCount.load(), LitCount.load());
	}
}
