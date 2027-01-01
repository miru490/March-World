#pragma once
namespace StudyLift
{
    inline double MinimumHeight(double RadiusMM) { return (RadiusMM*1730.)/945.; }
    inline bool Fits(double RadiusMM,double Scale) { return RadiusMM<=945.*Scale; }
}
