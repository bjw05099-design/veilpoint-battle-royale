#pragma once

#include <algorithm>
#include <cmath>

namespace VPWeaponView
{
inline constexpr float HipFov = 92.f;
inline constexpr float SightFov = 70.f;
inline constexpr double MagazineTravel = 15.;

inline double Approach(double Current, bool Enabled, double Seconds, double Speed)
{
    const double Step = std::clamp(Seconds, 0., .1) * Speed;
    return std::clamp(Current + (Enabled ? Step : -Step), 0., 1.);
}

inline bool CanRaiseSight(bool Held, bool Visible, bool Reloading, bool Sprinting, bool Obstructed)
{
    return Held && Visible && !Reloading && !Sprinting && !Obstructed;
}

struct FPose
{
    double Lower, Roll, MagazineDrop, BoltPull;
};

inline double Ramp(double Phase, double Start, double End)
{
    const double T = std::clamp((Phase - Start) / (End - Start), 0., 1.);
    return T * T * (3. - 2. * T);
}

inline double EquipWeight(double Progress)
{
    return 1. - Ramp(Progress, 0., 1.);
}

inline constexpr double ClearanceProbeLength = 84.;

inline double ClearanceBlend(double Distance)
{
    return 1. - Ramp(Distance, 24., ClearanceProbeLength);
}

inline bool SightBlockedBySurface(double Clearance, bool PreviouslyBlocked)
{
    return PreviouslyBlocked ? Clearance > .19 : Clearance >= .29;
}

inline double ApproachClearance(double Current, double Target, double Time)
{
    const double Step = std::clamp(Time, 0., .1) * (Target > Current ? 13. : 7.);
    return Current + std::clamp(Target - Current, -Step, Step);
}

inline double LandingStrength(double DownwardVelocity)
{
    return std::clamp((DownwardVelocity - 160.) / 650., 0., 1.);
}

inline double LandingDip(double Age, double Strength)
{
    return Strength * 5. * (Ramp(Age, 0., .08) - Ramp(Age, .08, .30));
}

struct FMotion
{
    double Pace = 0.;
    double Strafe = 0.;
    double PitchLag = 0.;
    double YawLag = 0.;
    double Crouch = 0.;
    double Air = 0.;
};

struct FTranslationLag
{
    double Forward = 0.;
    double PreviousX = 0.;
    double PreviousY = 0.;
    bool GroundedSample = false;

    void Advance(double VelocityX, double VelocityY, double ForwardX, double ForwardY, double Seconds, bool Grounded)
    {
        if (Seconds <= 0.) return;
        double Target = 0.;
        if (Grounded && GroundedSample && Seconds <= .1)
        {
            // Compare world velocity before projecting so turning in place cannot add translation.
            const double ForwardChange = (VelocityX - PreviousX) * ForwardX + (VelocityY - PreviousY) * ForwardY;
            Target = std::clamp(ForwardChange / (Seconds * 1500.), -1., 1.);
        }
        Forward += (Target - Forward) * (1. - std::exp(-12. * std::min(Seconds, .1)));
        PreviousX = VelocityX;
        PreviousY = VelocityY;
        GroundedSample = Grounded;
    }
};

inline void AdvanceMotion(FMotion& Motion, double GroundSpeed, double LateralSpeed,
    double PitchDelta, double YawDelta, double Seconds, bool Crouching, bool Falling)
{
    if (Seconds <= 0.) return;
    const double Step = std::min(Seconds, .1);
    const double Speed = std::clamp(GroundSpeed, 0., 720.);
    const double Weight = 1. - std::exp(-12. * Step);
    const double TurnScale = Seconds <= .1 ? .012 / Seconds : 0.;

    Motion.Pace += (Speed / 720. - Motion.Pace) * Weight;
    Motion.Strafe += (std::clamp(LateralSpeed / 490., -1., 1.) - Motion.Strafe) * Weight;
    Motion.PitchLag += (std::clamp(-PitchDelta * TurnScale, -2.5, 2.5) - Motion.PitchLag) * Weight;
    Motion.YawLag += (std::clamp(-YawDelta * TurnScale, -3.5, 3.5) - Motion.YawLag) * Weight;
    Motion.Crouch += (double(Crouching) - Motion.Crouch) * Weight;
    Motion.Air += (double(Falling) - Motion.Air) * Weight;
}

struct FShotProfile
{
    double Slide, Pitch, ActionTravel, SettleSeconds;
};

// Values describe only the first-person model animation in VEILPOINT.
inline constexpr FShotProfile M4A1Shot{1.8, 1.5, 2., .18};
inline constexpr FShotProfile AKMShot{2.4, 2.1, 2.5, .24};

struct FShotPose
{
    double Slide, Pitch, ActionTravel;
};

inline FShotPose ShotPose(const FShotProfile& Profile, double Age)
{
    if (Age < 0. || Age >= Profile.SettleSeconds) return {};
    const double Phase = Age / Profile.SettleSeconds;
    const double Kick = 1. - Ramp(Phase, 0., .64);
    const double FollowThrough = Ramp(Phase, .48, .73) - Ramp(Phase, .73, 1.);
    const double Weight = Kick - .12 * FollowThrough;
    return {Profile.Slide * Weight, Profile.Pitch * Weight,
        Profile.ActionTravel * (1. - Ramp(Phase, .06, .43))};
}

inline FPose Pose(double ReloadPhase, bool Empty, double SprintBlend)
{
    const double Sprint = std::clamp(SprintBlend, 0., 1.);
    if (ReloadPhase < 0.)
        return {9. * Sprint, -11. * Sprint, 0., 0.};

    const double Lower = Ramp(ReloadPhase, 0., .22) - Ramp(ReloadPhase, .80, 1.);
    const double MagDrop = Ramp(ReloadPhase, .22, .42) - Ramp(ReloadPhase, .52, .68);
    const double Bolt = Empty ? Ramp(ReloadPhase, .70, .76) - Ramp(ReloadPhase, .76, .83) : 0.;
    return {10. * Lower + 9. * Sprint * (1. - Lower),
        -18. * Lower - 11. * Sprint * (1. - Lower), MagazineTravel * MagDrop, 4. * Bolt};
}
}
