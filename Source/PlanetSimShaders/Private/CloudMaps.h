#pragma once

#include "CloudGridParameters.h"

BEGIN_SHADER_PARAMETER_STRUCT(FCloudMapParameters, )
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PcMapA)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PcMapB)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PcHighA)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PcHighB)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, PcCeilingA)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, PcCeilingB)
	SHADER_PARAMETER_SAMPLER(SamplerState, PcMapSmooth)
END_SHADER_PARAMETER_STRUCT()

namespace PlanetSimClouds
{
	// The clouds seen from above, for the view from orbit (Shaders/Private/CloudMaps.ush): the same clouds as in the
	// boxes, but only the top of each column of air, so that fine cells can reach to the horizon. The near map moves
	// along under the camera like the boxes; the other one is of the whole planet, so a fast camera always has something
	// to look at. Both are made a tile at a time, the nearest first, and again when the weather over a tile is old.
	// Belongs to the render thread.
	class FCloudMaps
	{
	public:
		struct FMoment
		{
			FVector Camera = FVector::ZeroVector;    // in the clouds' frame; km
			FVector Velocity = FVector::ZeroVector;  // km/s
			double RadiusKm = 0.0;
			double Now = 0.0;                        // s
			double WeatherTime = 0.0;                // the weather maps are for, s
			FVector Cyclone = FVector::ZeroVector;   // the direction to its eye times how far it reaches (km)
			double CycloneEye = 0.0;
		};

		// Makes a little of them (Pieces: about as much work as that many pieces of a box; more while some are missing).
		// Common: what the shaders know about the clouds; its levels are replaced by the near map.
		void Update(FRDGBuilder& GraphBuilder, const FMoment& Moment, const FCloudGridParameters& Common, int32 Pieces);
		void FillParameters(FRDGBuilder& GraphBuilder, FCloudGridParameters& Grid, FCloudMapParameters& Out) const;
		// There is something to show.
		bool IsUsable() const { return bUsable; }
		// All that can be seen from here is made.
		bool IsReady() const { return bReady; }
		// Their memory goes back.
		void Free();

	private:
		static constexpr int32 Cells = 2048;     // across the near map, and across a side of the whole planet's (kPcFace)
		static constexpr int32 Tile = 64;        // made at once, across
		static constexpr int32 Block = 4;        // has one ceiling (kPcBlock)
		static constexpr int32 Mips = 3;
		static constexpr int32 WholeSlot = 2;    // the near map has two: a new one is made while the old one is shown
		static constexpr int32 Slots = 3;

		struct FTile
		{
			FIntPoint At = FIntPoint::ZeroValue;  // its first cell
			FVector Up = FVector::ZAxisVector;    // its middle
			double Weather = 0.0;                 // that its clouds are from
			bool bMade = false;
			bool bWrong = false;                  // but there is another weather by now
		};
		struct FMap
		{
			bool bMade = false;
			int32 Slot = 0;
			FVector East = FVector::XAxisVector, North = FVector::YAxisVector, Zenith = FVector::ZAxisVector;
			FVector2D Middle = FVector2D::ZeroVector;
			TArray<FTile> Tiles;
		};
		// What to make next, in this order.
		enum class EWork : uint8 { Seen, Near, Wrong, Unseen, Old, None };

		static FVector2D OnMap(const FMap& Map, const FVector& At, double RadiusKm);
		static FIntPoint SizeOf(int32 Slot);
		void StartNear(FRDGBuilder& GraphBuilder, const FMoment& Moment);
		void StartWhole();
		void NoteWeather(const FMoment& Moment);
		static void SetNear(FCloudGridParameters& Grid, const FMap& Map);
		void MakeTiles(FRDGBuilder& GraphBuilder, const FMoment& Moment, const FCloudGridParameters& Common, const FMap& Map, TConstArrayView<FTile*> Tiles);
		void AddCeilings(FRDGBuilder& GraphBuilder, int32 Slot, const FCloudGridParameters& Common);

		// The clouds; what spreads out high above them (in cells twice as wide); the highest in each block of cells; and round it.
		enum class EKind : uint8 { Map, High, Own, Around };
		FRDGTextureRef Texture(FRDGBuilder& GraphBuilder, int32 Slot, EKind Kind) const;

		mutable TRefCountPtr<IPooledRenderTarget> Targets[Slots][4];
		FMap Near, NextNear, Whole;
		bool bNext = false;  // NextNear is being made
		bool bUsable = false, bReady = false;
		bool bMoved[Slots] = {};            // all its ceilings are to be made again
		TArray<FIntPoint> Touched[Slots];   // or those of these tiles
		double LastWeather = 0.0, LastWeatherAt = -1.0e9;
		FVector Cyclone = FVector::ZeroVector;  // that the maps know of
		double CycloneEye = 0.0;
	};
}
