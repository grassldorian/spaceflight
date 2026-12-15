#include "CloudMaps.h"

#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SystemTextures.h"

class FCloudMapShader : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FCloudGridParameters, Grid)
		SHADER_PARAMETER(int32, PcLevel)
		SHADER_PARAMETER(FIntVector, PcPieceStart)
		SHADER_PARAMETER(FIntVector4, PcCeilingSize)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, PcMapBefore)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, PcHighBefore)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, PcCeilingBefore)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutMap)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutMapHalf)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutMapQuarter)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, OutCeiling)
	END_SHADER_PARAMETER_STRUCT()

	FCloudMapShader() = default;
	FCloudMapShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer) : FGlobalShader(Initializer) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};

#define PLANETSIM_CLOUD_SHADER(Name) \
class Name : public FCloudMapShader \
{ \
	DECLARE_GLOBAL_SHADER(Name); \
	SHADER_USE_PARAMETER_STRUCT(Name, FCloudMapShader); \
};
PLANETSIM_CLOUD_SHADER(FCloudMapCS)
PLANETSIM_CLOUD_SHADER(FCloudMapHighCS)
PLANETSIM_CLOUD_SHADER(FCloudMapMipsCS)
PLANETSIM_CLOUD_SHADER(FCloudMapCeilingCS)
PLANETSIM_CLOUD_SHADER(FCloudMapCeilingAroundCS)
#undef PLANETSIM_CLOUD_SHADER
IMPLEMENT_GLOBAL_SHADER(FCloudMapCS, "/PlanetSim/Private/CloudGrid.usf", "MapCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudMapHighCS, "/PlanetSim/Private/CloudGrid.usf", "MapHighCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudMapMipsCS, "/PlanetSim/Private/CloudGrid.usf", "MapMipsCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudMapCeilingCS, "/PlanetSim/Private/CloudGrid.usf", "MapCeilingCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FCloudMapCeilingAroundCS, "/PlanetSim/Private/CloudGrid.usf", "MapCeilingAroundCS", SF_Compute);

namespace PlanetSimClouds
{
	namespace
	{
		constexpr double CellKm = 0.2;        // of the near map
		constexpr double ReadKm = 150.0;      // of it is read round the camera, at most
		constexpr double FaceRim = 1.008;     // kPcFaceRim
		constexpr float TileCost = 2.0f;      // against a piece of a box
		constexpr double OldWeather = 120.0;  // s: clouds from before that are gone over again

		FVector4f ToFloat(const FVector& V, double W)
		{
			return FVector4f(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z), static_cast<float>(W));
		}
	}

	FIntPoint FCloudMaps::SizeOf(int32 Slot)
	{
		return Slot == WholeSlot ? FIntPoint(3 * Cells, 2 * Cells) : FIntPoint(Cells, Cells);
	}

	FVector2D FCloudMaps::OnMap(const FMap& Map, const FVector& At, double RadiusKm)
	{
		const double Along = RadiusKm / FMath::Max(FVector::DotProduct(At, Map.Zenith), 1.0);
		return FVector2D(FVector::DotProduct(At, Map.East), FVector::DotProduct(At, Map.North)) * Along;
	}

	FRDGTextureRef FCloudMaps::Texture(FRDGBuilder& GraphBuilder, int32 Slot, EKind Kind) const
	{
		static const TCHAR* Names[] = {TEXT("PlanetSim.CloudMap"), TEXT("PlanetSim.CloudAnvils"), TEXT("PlanetSim.CloudHighest"), TEXT("PlanetSim.CloudCeiling")};
		TRefCountPtr<IPooledRenderTarget>& Target = Targets[Slot][static_cast<int32>(Kind)];
		if (Target)
		{
			return GraphBuilder.RegisterExternalTexture(Target);
		}
		const bool bMap = Kind == EKind::Map || Kind == EKind::High;
		const FIntPoint Size = SizeOf(Slot) / (Kind == EKind::Map ? 1 : (Kind == EKind::High ? 2 : Block));
		const int32 Levels = Kind == EKind::Own ? 1 : Mips;
		const FRDGTextureRef Made = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(Size, bMap ? PF_A2B10G10R10 : PF_R16F,
			FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV, Levels), Names[static_cast<int32>(Kind)]);
		for (int32 Mip = 0; Mip < Levels; ++Mip)
		{
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Made, Mip)), FVector4f(0.0f, 0.0f, 0.0f, 0.0f));
		}
		Target = GraphBuilder.ConvertToExternalTexture(Made);
		return Made;
	}

	void FCloudMaps::Free()
	{
		*this = FCloudMaps();
	}

	// The whole planet's tiles (PcFaceUp says where a cell of it is).
	void FCloudMaps::StartWhole()
	{
		Whole.Slot = WholeSlot;
		Whole.bMade = true;
		Whole.Tiles.Reset();
		for (int32 Y = 0; Y < 2 * Cells; Y += Tile)
		{
			for (int32 X = 0; X < 3 * Cells; X += Tile)
			{
				const int32 Column = X / Cells, Row = Y / Cells, Side = Row * 3 + Column;
				const double U = ((X - Column * Cells + 0.5 * Tile) / Cells * 2.0 - 1.0) * FaceRim, V = ((Y - Row * Cells + 0.5 * Tile) / Cells * 2.0 - 1.0) * FaceRim;
				const double W = Side & 1 ? -1.0 : 1.0;
				FTile& New = Whole.Tiles.AddDefaulted_GetRef();
				New.At = FIntPoint(X, Y);
				New.Up = (Side / 2 == 0 ? FVector(W, U, V) : (Side / 2 == 1 ? FVector(V, W, U) : FVector(U, V, W))).GetSafeNormal();
			}
		}
	}

	// A new near map, further on. What the old one has already is copied.
	void FCloudMaps::StartNear(FRDGBuilder& GraphBuilder, const FMoment& Moment)
	{
		// A little ahead of the camera, but never so far that its own place leaves the part that is read.
		const double Speed = Moment.Velocity.Size();
		const FVector Place = Moment.Camera + (Near.bMade && Speed > 1.0e-3 ? Moment.Velocity * (0.07 * Cells * CellKm / Speed) : FVector::ZeroVector);
		const FVector Up = Place.GetSafeNormal();
		const bool bSameFrame = Near.bMade && FVector::DotProduct(Near.Zenith, Up) > FMath::Cos(300.0 / Moment.RadiusKm);
		NextNear = FMap();
		NextNear.Slot = Near.bMade ? 1 - Near.Slot : 0;
		NextNear.Zenith = bSameFrame ? Near.Zenith : Up;
		NextNear.East = bSameFrame ? Near.East : FVector::CrossProduct(FMath::Abs(Up.Z) < 0.95 ? FVector::ZAxisVector : FVector::XAxisVector, Up).GetSafeNormal();
		NextNear.North = bSameFrame ? Near.North : FVector::CrossProduct(Up, NextNear.East);
		const double Snap = Tile * CellKm;
		const FVector2D At = OnMap(NextNear, Place, Moment.RadiusKm);
		NextNear.Middle = FVector2D(FMath::RoundToDouble(At.X / Snap) * Snap, FMath::RoundToDouble(At.Y / Snap) * Snap);

		constexpr int32 Across = Cells / Tile;
		const FIntPoint Over = bSameFrame ? FIntPoint(FMath::RoundToInt((NextNear.Middle.X - Near.Middle.X) / Snap), FMath::RoundToInt((NextNear.Middle.Y - Near.Middle.Y) / Snap))
			: FIntPoint(Across, Across);
		const FIntRect Kept(FMath::Max(-Over.X, 0), FMath::Max(-Over.Y, 0), FMath::Min(Across - Over.X, Across), FMath::Min(Across - Over.Y, Across));
		for (int32 Y = 0; Y < Across; ++Y)
		{
			for (int32 X = 0; X < Across; ++X)
			{
				FTile& New = NextNear.Tiles.AddDefaulted_GetRef();
				if (Kept.Contains(FIntPoint(X, Y)))
				{
					New = Near.Tiles[(Y + Over.Y) * Across + X + Over.X];
				}
				New.At = FIntPoint(X, Y) * Tile;
				const FVector2D On = (FVector2D(New.At) + 0.5 * Tile - 0.5 * Cells) * CellKm + NextNear.Middle;
				New.Up = (NextNear.Zenith * Moment.RadiusKm + NextNear.East * On.X + NextNear.North * On.Y).GetSafeNormal();
			}
		}
		if (Kept.Width() > 0 && Kept.Height() > 0)
		{
			auto Copy = [&](EKind Kind, int32 Mip, int32 TileSize) {
				FRHICopyTextureInfo Info;
				Info.Size = FIntVector(Kept.Width() * TileSize, Kept.Height() * TileSize, 1);
				Info.SourcePosition = FIntVector((Kept.Min.X + Over.X) * TileSize, (Kept.Min.Y + Over.Y) * TileSize, 0);
				Info.DestPosition = FIntVector(Kept.Min.X * TileSize, Kept.Min.Y * TileSize, 0);
				Info.SourceMipIndex = Info.DestMipIndex = Mip;
				AddCopyTexturePass(GraphBuilder, Texture(GraphBuilder, Near.Slot, Kind), Texture(GraphBuilder, NextNear.Slot, Kind), Info);
			};
			for (int32 Mip = 0; Mip < Mips; ++Mip)
			{
				Copy(EKind::Map, Mip, Tile >> Mip);
				Copy(EKind::High, Mip, Tile / 2 >> Mip);
			}
			Copy(EKind::Own, 0, Tile / Block);
		}
		bMoved[NextNear.Slot] = true;
		bNext = true;
	}

	// Which tiles have the wrong clouds now: all after a jump in time, those near it when a hurricane has moved.
	void FCloudMaps::NoteWeather(const FMoment& Moment)
	{
		auto All = [this](auto&& Do) {
			for (FMap* Map : {&Near, &NextNear, &Whole})
			{
				for (FTile& One : Map->Tiles)
				{
					Do(One);
				}
			}
		};
		if (Moment.WeatherTime != LastWeather)
		{
			// (Under time warp it changes all the time, and the maps follow as they can.)
			if (FMath::Abs(Moment.WeatherTime - LastWeather) > 1200.0 && Moment.Now - LastWeatherAt > 3.0)
			{
				All([](FTile& One) { One.bWrong = true; });
			}
			LastWeather = Moment.WeatherTime;
			LastWeatherAt = Moment.Now;
		}
		const double Reach = Moment.Cyclone.Size(), OldReach = Cyclone.Size();
		const FVector Eye = Moment.Cyclone.GetSafeNormal(), OldEye = Cyclone.GetSafeNormal();
		if (FVector::Distance(Eye, OldEye) * Moment.RadiusKm > 4.0 || FMath::Abs(Reach - OldReach) > 0.1 * Reach || FMath::Abs(CycloneEye - Moment.CycloneEye) > 1.0)
		{
			const double TileKm = 0.75 * Tile * 1.3;
			All([&](FTile& One) {
				One.bWrong |= (Reach > 1.0 && FVector::Distance(One.Up, Eye) * Moment.RadiusKm < 1.7 * Reach + TileKm)
					|| (OldReach > 1.0 && FVector::Distance(One.Up, OldEye) * Moment.RadiusKm < 1.7 * OldReach + TileKm);
			});
			Cyclone = Moment.Cyclone;
			CycloneEye = Moment.CycloneEye;
		}
	}

	void FCloudMaps::SetNear(FCloudGridParameters& Grid, const FMap& Map)
	{
		Grid.PcGrid = FVector4f(Cells, 1.0f, 1.0f, static_cast<float>(CellKm));
		// One that isn't made is nowhere near.
		const bool bThere = Map.Tiles.Num() > 0;
		Grid.PcEast[0] = ToFloat(Map.East, bThere ? Map.Middle.X : 1.0e7);
		Grid.PcNorth[0] = ToFloat(Map.North, bThere ? Map.Middle.Y : 1.0e7);
		Grid.PcZenith[0] = ToFloat(Map.Zenith, CellKm);
	}

	void FCloudMaps::AddCeilings(FRDGBuilder& GraphBuilder, int32 Slot, const FCloudGridParameters& Common)
	{
		const FIntPoint Size = SizeOf(Slot) / Block;
		const FRDGTextureRef Own = Texture(GraphBuilder, Slot, EKind::Own), Around = Texture(GraphBuilder, Slot, EKind::Around);
		const TShaderMapRef<FCloudMapCeilingAroundCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		for (int32 Mip = 0; Mip < Mips; ++Mip)
		{
			const FRDGTextureUAVRef Out = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Around, Mip), ERDGUnorderedAccessViewFlags::SkipBarrier);
			auto Add = [&](const FIntPoint& From, const FIntPoint& Blocks) {
				FCloudMapShader::FParameters* P = GraphBuilder.AllocParameters<FCloudMapShader::FParameters>();
				P->Grid = Common;
				P->PcPieceStart = FIntVector(From.X, From.Y, 0);
				P->PcCeilingSize = FIntVector4(Size.X, Size.Y, Slot == WholeSlot ? 1 : 0, 1 << Mip);
				P->PcCeilingBefore = Own;
				P->OutCeiling = Out;
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds map %d: ceilings", Slot), Shader, P,
					FIntVector(FMath::DivideAndRoundUp(Blocks.X, 8), FMath::DivideAndRoundUp(Blocks.Y, 8), 1));
			};
			if (bMoved[Slot])
			{
				Add(FIntPoint::ZeroValue, FIntPoint(Size.X >> Mip, Size.Y >> Mip));
				continue;
			}
			// A tile's, and those next to it.
			const int32 Across = Tile / Block >> Mip;
			for (const FIntPoint& At : Touched[Slot])
			{
				Add(At / Tile * Across - FIntPoint(1, 1), FIntPoint(Across + 2, Across + 2));
			}
		}
		bMoved[Slot] = false;
		Touched[Slot].Reset();
	}

	void FCloudMaps::MakeTiles(FRDGBuilder& GraphBuilder, const FMoment& Moment, const FCloudGridParameters& Common, const FMap& Map, TConstArrayView<FTile*> Tiles)
	{
		// The clouds, and the anvils.
		FRDGTextureSRVRef Finest[2];
		FRDGTextureUAVRef Out[2][Mips];
		for (int32 High = 0; High < 2; ++High)
		{
			const FRDGTextureRef Clouds = Texture(GraphBuilder, Map.Slot, High ? EKind::High : EKind::Map);
			Finest[High] = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(Clouds, 0));
			for (int32 Mip = 0; Mip < Mips; ++Mip)
			{
				Out[High][Mip] = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Clouds, Mip), ERDGUnorderedAccessViewFlags::SkipBarrier);
			}
		}
		const FRDGTextureUAVRef OutOwn = GraphBuilder.CreateUAV(Texture(GraphBuilder, Map.Slot, EKind::Own), ERDGUnorderedAccessViewFlags::SkipBarrier);
		const TShaderMapRef<FCloudMapCS> MapShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		const TShaderMapRef<FCloudMapHighCS> HighShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		const TShaderMapRef<FCloudMapMipsCS> MipsShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		const TShaderMapRef<FCloudMapCeilingCS> CeilingShader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
		for (int32 Step = 0; Step < 5; ++Step)
		{
			const int32 High = Step & 1, Across = High ? Tile / 2 : Tile;
			for (const FTile* One : Tiles)
			{
				FCloudMapShader::FParameters* P = GraphBuilder.AllocParameters<FCloudMapShader::FParameters>();
				P->Grid = Common;
				SetNear(P->Grid, Map.Slot == WholeSlot ? Near : Map);
				P->PcLevel = Map.Slot == WholeSlot ? 1 : 0;
				P->PcPieceStart = FIntVector(One->At.X >> High, One->At.Y >> High, 1 + High);
				if (Step < 2)
				{
					P->OutMap = Out[High][0];
					if (High)
					{
						FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds map %d: anvils", Map.Slot), HighShader, P, FIntVector(Across / 8, Across / 8, 1));
					}
					else
					{
						FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds map %d", Map.Slot), MapShader, P, FIntVector(Across / 8, Across / 8, 1));
					}
				}
				else if (Step < 4)
				{
					P->PcMapBefore = Finest[High];
					P->OutMapHalf = Out[High][1];
					P->OutMapQuarter = Out[High][2];
					FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds map %d: mips", Map.Slot), MipsShader, P, FIntVector(Across / 32, Across / 32, 1));
				}
				else
				{
					P->PcMapBefore = Finest[0];
					P->PcHighBefore = Finest[1];
					P->OutCeiling = OutOwn;
					FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Clouds map %d: highest", Map.Slot), CeilingShader, P, FIntVector(Tile / Block / 4, Tile / Block / 4, 1));
				}
			}
		}
		for (FTile* One : Tiles)
		{
			One->bMade = true;
			One->bWrong = false;
			One->Weather = Moment.WeatherTime;
			Touched[Map.Slot].Add(One->At);
		}
	}

	void FCloudMaps::Update(FRDGBuilder& GraphBuilder, const FMoment& Moment, const FCloudGridParameters& Common, int32 Pieces)
	{
		if (Whole.Tiles.Num() == 0)
		{
			StartWhole();
			LastWeather = Moment.WeatherTime;
			LastWeatherAt = Moment.Now;
		}
		NoteWeather(Moment);

		// Does the near map still reach far enough? Under time warp a new one would be behind before it was made.
		const double Speed = Moment.Velocity.Size();
		const bool bTooFast = Speed * 4.0 > 0.14 * Cells * CellKm;
		double Need = 0.0;  // at 1 it is at its end
		if (Near.bMade)
		{
			const FVector Soon = Moment.Camera + Moment.Velocity;
			const FVector2D Off = (OnMap(Near, Soon, Moment.RadiusKm) - Near.Middle).GetAbs();
			Need = FVector::DotProduct(Soon.GetSafeNormal(), Near.Zenith) < 0.5 ? 1000.0 : FMath::Max(Off.X, Off.Y) / (0.48 * Cells * CellKm - ReadKm);
		}
		if (Need > 5.0)
		{
			Near = FMap();  // nothing of it is read any more
		}
		if (bTooFast)
		{
			bNext = false;
		}
		else if (!bNext && (!Near.bMade || Need > 0.5))
		{
			StartNear(GraphBuilder, Moment);
		}

		// What can be seen from here, and will be soon.
		const FVector Up = Moment.Camera.GetSafeNormal();
		const double Height = FMath::Max(Moment.Camera.Size() - Moment.RadiusKm, 1.0);
		const double Reach = FMath::Acos(Moment.RadiusKm / (Moment.RadiusKm + Height)) + FMath::Acos(Moment.RadiusKm / (Moment.RadiusKm + TopKm)) + 0.05
			+ FMath::Min(2.0 * Speed / Moment.RadiusKm, 0.3);
		const double Edge = Reach < UE_DOUBLE_PI ? FMath::Cos(Reach) : -2.0;

		struct FWanted
		{
			FTile* One;
			double Close;
		};
		bReady = true;
		bool bFirst = true;
		float Budget = 0.0f;
		for (;;)
		{
			// The most pressing kind of work there is, and all the tiles that ask for it, of one map.
			EWork Most = EWork::None;
			FMap* Of = nullptr;
			TArray<FWanted> Wanted;
			auto Look = [&](FMap& Map, auto&& Kind) {
				for (FTile& One : Map.Tiles)
				{
					const double Close = FVector::DotProduct(One.Up, Up);
					const EWork Work = Kind(One, Close > Edge);
					if (Work < Most)
					{
						Most = Work;
						Of = &Map;
						Wanted.Reset();
					}
					if (Work == Most && Of == &Map && Work != EWork::None)
					{
						Wanted.Add({&One, Close});
					}
				}
			};
			auto IsOld = [&Moment](const FTile& One) { return FMath::Abs(Moment.WeatherTime - One.Weather) > OldWeather; };
			Look(Whole, [&](const FTile& One, bool bSeen) {
				return !One.bMade ? (bSeen ? EWork::Seen : EWork::Unseen) : (bSeen && One.bWrong ? EWork::Wrong : (bSeen && IsOld(One) ? EWork::Old : EWork::None));
			});
			if (bNext)
			{
				Look(NextNear, [](const FTile& One, bool) { return One.bMade ? EWork::None : EWork::Near; });
			}
			else if (Near.bMade)
			{
				Look(Near, [&](const FTile& One, bool) { return One.bWrong ? EWork::Wrong : (IsOld(One) ? EWork::Old : EWork::None); });
			}
			if (bNext && Most > EWork::Near)
			{
				// It is complete.
				Near = MoveTemp(NextNear);
				Near.bMade = true;
				NextNear = FMap();
				bNext = false;
				continue;
			}
			bUsable |= Most != EWork::Seen;
			const bool bMissing = Most == EWork::Seen || Most == EWork::Wrong || (Most == EWork::Near && !Near.bMade);
			if (bFirst)
			{
				// Faster while something is missing, or the camera gets close to the end of the near map.
				Budget = Pieces * (bMissing ? 8.0f : (Most == EWork::Near ? (Need > 0.95 ? 3.0f : (Need > 0.75 ? 1.7f : 1.0f)) : (Most == EWork::Unseen ? 2.0f : 1.0f)));
				bFirst = false;
			}
			bReady &= !bMissing;
			if (Most == EWork::None || Budget <= 0.0f)
			{
				break;
			}
			Wanted.Sort([](const FWanted& A, const FWanted& B) { return A.Close > B.Close; });
			TArray<FTile*, TInlineAllocator<64>> Now;
			for (const FWanted& One : Wanted)
			{
				if (Budget <= 0.0f)
				{
					break;
				}
				Now.Add(One.One);
				Budget -= TileCost;
			}
			MakeTiles(GraphBuilder, Moment, Common, *Of, Now);
		}
		for (int32 Slot = 0; Slot < Slots; ++Slot)
		{
			if (bMoved[Slot] || Touched[Slot].Num() > 0)
			{
				AddCeilings(GraphBuilder, Slot, Common);
			}
		}
	}

	void FCloudMaps::FillParameters(FRDGBuilder& GraphBuilder, FCloudGridParameters& Grid, FCloudMapParameters& Out) const
	{
		SetNear(Grid, Near);
		Out.PcMapA = Texture(GraphBuilder, Near.Slot, EKind::Map);
		Out.PcMapB = Texture(GraphBuilder, WholeSlot, EKind::Map);
		Out.PcHighA = Texture(GraphBuilder, Near.Slot, EKind::High);
		Out.PcHighB = Texture(GraphBuilder, WholeSlot, EKind::High);
		Out.PcCeilingA = Texture(GraphBuilder, Near.Slot, EKind::Around);
		Out.PcCeilingB = Texture(GraphBuilder, WholeSlot, EKind::Around);
		Out.PcMapSmooth = TStaticSamplerState<SF_Trilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	}
}
