#include "VPAdenRoadSurface.h"

#include "VPAdenAtlasProjection.h"
#include "VPAdenTerrainSurface.h"

#if WITH_EDITOR
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#endif

namespace VPAdenRoadSurface
{
using VPAdenAtlas::Local;

double FSegment::WeightAt(const FVector2D& Point) const
{
    const FVector2D Offset = Point - Start;
    const double Along = FMath::Clamp(FVector2D::DotProduct(Offset, Direction), 0., Length);
    const double DistanceSq = (Offset - Direction * Along).SquaredLength();
    const double Outer = HalfWidth + ShoulderHalfBandCm;
    if (DistanceSq >= FMath::Square(Outer)) return 0.;
    if (DistanceSq <= FMath::Square(HalfWidth - ShoulderHalfBandCm)) return 1.;
    return VPAdenTerrainSurface::SmoothWeight((Outer - FMath::Sqrt(DistanceSq)) / (2. * ShoulderHalfBandCm));
}

int32 FNetwork::Cell(double Position, double Origin)
{
    return FMath::Clamp(FMath::FloorToInt32((Position - Origin) * CellsPerAxis / Local.Width()), 0, CellsPerAxis - 1);
}

void FNetwork::Add(const FVector2D& Start, const FVector2D& End, VPAdenRoads::EGroup Group)
{
    const FVector2D Delta = End - Start;
    const double Length = Delta.Length();
    const double HalfWidth = HalfWidthCm(Group);
    if (Length <= UE_DOUBLE_SMALL_NUMBER || HalfWidth <= 0.) return;
    if (Cells.IsEmpty()) Cells.SetNum(CellsPerAxis * CellsPerAxis);
    const int32 Index = Segments.Add({Start, End, Delta / Length, Length, HalfWidth, Group});
    const double Pad = HalfWidth + ShoulderHalfBandCm;
    const int32 FirstX = Cell(FMath::Min(Start.X, End.X) - Pad, Local.West);
    const int32 LastX = Cell(FMath::Max(Start.X, End.X) + Pad, Local.West);
    const int32 FirstY = Cell(FMath::Min(Start.Y, End.Y) - Pad, Local.North);
    const int32 LastY = Cell(FMath::Max(Start.Y, End.Y) + Pad, Local.North);
    for (int32 Y = FirstY; Y <= LastY; ++Y)
        for (int32 X = FirstX; X <= LastX; ++X)
            Cells[Y * CellsPerAxis + X].Add(Index);
}

double FNetwork::WeightAt(const FVector2D& Point) const
{
    if (Cells.IsEmpty() || !Local.Contains({Point.X, Point.Y})) return 0.;
    const int32 Index = Cell(Point.Y, Local.North) * CellsPerAxis + Cell(Point.X, Local.West);
    double Weight = 0.;
    for (const int32 Segment : Cells[Index])
    {
        Weight = FMath::Max(Weight, Segments[Segment].WeightAt(Point));
        if (Weight == 1.) break;
    }
    return Weight;
}

bool FNetwork::Overlaps(const FBox2D& Area) const
{
    for (const auto& Segment : Segments)
    {
        const double Pad = Segment.HalfWidth + ShoulderHalfBandCm;
        const FBox2D Footprint(
            FVector2D(FMath::Min(Segment.Start.X, Segment.End.X) - Pad,
                FMath::Min(Segment.Start.Y, Segment.End.Y) - Pad),
            FVector2D(FMath::Max(Segment.Start.X, Segment.End.X) + Pad,
                FMath::Max(Segment.Start.Y, Segment.End.Y) + Pad));
        if (Area.Intersect(Footprint)) return true;
    }
    return false;
}

#if WITH_EDITOR
bool FNetwork::BakeCoveragePng(const FString& Filename) const
{
    if (Segments.IsEmpty() || !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true)) return false;
    constexpr int32 Size = CoverageResolution;
    constexpr double Step = Local.Width() / Size;
    const auto ToPixel = [](double Position, double Origin)
    {
        return FMath::Clamp(FMath::FloorToInt32((Position - Origin) / Step), 0, Size - 1);
    };
    FImage Image(Size, Size, ERawImageFormat::G8, EGammaSpace::Linear);
    auto Pixels = Image.AsG8();
    FMemory::Memzero(Pixels.GetData(), Pixels.Num());
    for (const auto& Segment : Segments)
    {
        const double Pad = Segment.HalfWidth + ShoulderHalfBandCm;
        const int32 FirstX = ToPixel(FMath::Min(Segment.Start.X, Segment.End.X) - Pad, Local.West);
        const int32 LastX = ToPixel(FMath::Max(Segment.Start.X, Segment.End.X) + Pad, Local.West);
        const int32 FirstY = ToPixel(FMath::Min(Segment.Start.Y, Segment.End.Y) - Pad, Local.North);
        const int32 LastY = ToPixel(FMath::Max(Segment.Start.Y, Segment.End.Y) + Pad, Local.North);
        for (int32 Y = FirstY; Y <= LastY; ++Y)
        {
            for (int32 X = FirstX; X <= LastX; ++X)
            {
                uint8& Pixel = Pixels[Y * Size + X];
                if (Pixel == 255) continue;
                const FVector2D Centre(Local.West + (X + .5) * Step, Local.North + (Y + .5) * Step);
                Pixel = FMath::Max(Pixel, uint8(FMath::RoundToInt32(255. * Segment.WeightAt(Centre))));
            }
        }
    }
    return FImageUtils::SaveImageByExtension(*Filename, Image);
}
#endif
}
