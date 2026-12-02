#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace VPFooting
{
// Local dimensions of the authored coastal apron, in centimetres.
inline constexpr double ApronX = 3500.;
inline constexpr double ApronY = -4000.;
inline constexpr double HalfWidth = 700.;
inline constexpr double HalfLength = 900.;
inline constexpr float WetSpeedScale = .86f;
inline constexpr float WetGripScale = .68f;

// Gameplay response for loose dust, exposed rock and dry pavement.
constexpr float AdenGroundGrip(float Asphalt, float Rock)
{
    const float Natural = .82f + (.93f - .82f) * Rock;
    return Natural + (1.f - Natural) * Asphalt;
}

constexpr double StepLengthCm(bool Crouching, bool Sprinting)
{
    return Crouching ? 105. : Sprinting ? 165. : 139.;
}

// Give near-stationary starts and reversals a grade before velocity builds.
constexpr double GradeIntentWeight(double GroundSpeed)
{
    return GroundSpeed < 45. ? 45. - GroundSpeed : 0.;
}

inline double GroundedRiseCm(double X, double Y, double Z, double NormalX, double NormalY, double NormalZ)
{
    if (NormalZ <= .5) return 0.;
    const double FloorRise = -(NormalX * X + NormalY * Y) / NormalZ;
    return std::clamp(Z, std::min(0., FloorRise), std::max(0., FloorRise));
}

inline double GroundedTravelCm(double X, double Y, double Z, double NormalX, double NormalY, double NormalZ)
{
    const double Horizontal = std::sqrt(X * X + Y * Y);
    if (Horizontal <= .1) return Horizontal;
    const double Rise = GroundedRiseCm(X, Y, Z, NormalX, NormalY, NormalZ);
    return std::sqrt(Horizontal * Horizontal + Rise * Rise);
}

struct FStepView
{
    static constexpr double MaxOffsetCm = 8.;
    double OffsetCm = 0.;

    void AddStep(double HorizontalCm, double ResidualRiseCm)
    {
        if (!(HorizontalCm > .1 && HorizontalCm < 100.)) return;
        const double Height = std::abs(ResidualRiseCm);
        if (!(Height >= 2.5 && Height <= 40.)) return;
        OffsetCm = std::clamp(OffsetCm - ResidualRiseCm, -MaxOffsetCm, MaxOffsetCm);
    }

    void Advance(double Seconds)
    {
        if (Seconds <= 0.) return;
        OffsetCm *= std::exp(-14. * Seconds);
        if (std::abs(OffsetCm) < .03) OffsetCm = 0.;
    }
};

struct FStanceView
{
    double OffsetCm = 0.;

    static double RestOffset(double EyeZ, double HalfHeight, bool Crouched)
    {
        return Crouched ? std::min(0., HalfHeight - 8. - EyeZ) : 0.;
    }

    void Advance(double HeadroomOffset, double Seconds)
    {
        if (Seconds <= 0.) return;
        OffsetCm += (HeadroomOffset - OffsetCm) * (1. - std::exp(-16. * Seconds));
        if (std::abs(OffsetCm - HeadroomOffset) < .03) OffsetCm = HeadroomOffset;
    }
};

struct FCadence
{
    double Progress = 0.;
    std::uint32_t Steps = 0;

    // Alternating feet complete one full cycle every two steps.
    double Cycle() const { return (double(Steps & 1u) + Progress) * .5; }

    void ResetContact() { Progress = 0.; }

    void Advance(double TravelCm, bool Crouching, bool Sprinting)
    {
        if (!(TravelCm > .1)) return;
        if (TravelCm > 300.)
        {
            ResetContact();
            return;
        }
        // Normalized progress preserves the next footfall across stance changes.
        const double Advanced = Progress + TravelCm / StepLengthCm(Crouching, Sprinting);
        const auto Completed = std::uint32_t(Advanced);
        Progress = Advanced - Completed;
        Steps += Completed;
    }
};

// Ignore shallow noise between the sampled triangles of the terrain mesh.
constexpr float AdenGradeScale(bool OnSourceGround, double NormalX, double NormalY,
    double NormalZ, double DirectionX, double DirectionY)
{
    if (!OnSourceGround || NormalZ <= .5) return 1.f;
    const double Grade = -(NormalX * DirectionX + NormalY * DirectionY) / NormalZ;
    if (Grade > .04)
    {
        const double Slowdown = (Grade - .04) * .35;
        return 1.f - float(Slowdown < .22 ? Slowdown : .22);
    }
    if (Grade < -.04)
    {
        const double Acceleration = (-Grade - .04) * .12;
        return 1.f + float(Acceleration < .06 ? Acceleration : .06);
    }
    return 1.f;
}

constexpr double ContactSpanCoverage(double Centre, double HalfExtent, double Radius)
{
    if (Radius <= 0.) return Centre >= -HalfExtent && Centre <= HalfExtent ? 1. : 0.;
    const double Inside = std::min(Centre + Radius, HalfExtent) - std::max(Centre - Radius, -HalfExtent);
    return std::clamp(Inside / (2. * Radius), 0., 1.);
}

constexpr float ApronCoverage(bool TouchingHarborGround, double X, double Y, double Z, double RadiusX, double RadiusY)
{
    if (!TouchingHarborGround || Z < -10. || Z > 3.) return 0.f;
    // Approximate the contact patch by the capsule's projected bounds.
    return float(ContactSpanCoverage(X - ApronX, HalfWidth, RadiusX)
        * ContactSpanCoverage(Y - ApronY, HalfLength, RadiusY));
}
}
