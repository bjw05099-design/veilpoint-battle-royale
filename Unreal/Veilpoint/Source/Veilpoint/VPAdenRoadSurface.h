#pragma once

#include "CoreMinimal.h"
#include "VPAdenRoadStyle.h"

namespace VPAdenRoadSurface
{
inline constexpr int32 CoverageResolution = 4096;
inline constexpr double ShoulderHalfBandCm = 70.;

// Artistic widths for public centrelines whose source has no width or surface tags.
constexpr double HalfWidthCm(VPAdenRoads::EGroup Group)
{
    switch (Group)
    {
    case VPAdenRoads::EGroup::Arterial: return 420.;
    case VPAdenRoads::EGroup::Connector: return 300.;
    case VPAdenRoads::EGroup::Local: return 210.;
    default: return 0.;
    }
}

struct FSegment
{
    FVector2D Start, End, Direction;
    double Length, HalfWidth;
    VPAdenRoads::EGroup Group;

    double WeightAt(const FVector2D& Point) const;
};

class FNetwork
{
public:
    void Add(const FVector2D& Start, const FVector2D& End, VPAdenRoads::EGroup Group);
    double WeightAt(const FVector2D& Point) const;
    bool Overlaps(const FBox2D& Area) const;
    TConstArrayView<FSegment> GetSegments() const { return Segments; }

#if WITH_EDITOR
    bool BakeCoveragePng(const FString& Filename) const;
#endif

private:
    static constexpr int32 CellsPerAxis = 28;
    static int32 Cell(double Position, double Origin);
    TArray<FSegment> Segments;
    TArray<TArray<int32>> Cells;
};
}
