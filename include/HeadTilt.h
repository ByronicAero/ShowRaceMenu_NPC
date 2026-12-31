#pragma once

// HeadTilt - keeps a session NPC's head level while an idle of its own tilts it. No game code (checked by tests\Tests.cpp);
// src\RealMenu.cpp (HeadAim) measures the head and aims it. Angles in radians, up = positive.

#include <algorithm>
#include <cmath>

namespace HeadTilt
{
    constexpr float kReach = 0.45f;      // the most it aims up / down against a tilt
    constexpr float kOtherPose = 0.9f;   // tilted more than this: lying, bending... - not a standing idle, left alone
    constexpr float kLevel = 0.12f;      // tilted less than this counts as level

    constexpr float kStep = 0.05f;       // the time one full step stands for, in seconds

    // The aim's next correction, a_seconds after the last one: a small step against the tilt seen now (the head follows its aim slowly).
    // Called each frame it glides; 20 times a second the head was seen to move in jerks.
    inline float Next(float a_correction, float a_tilt, float a_seconds = kStep)
    {
        const float part = std::clamp(a_seconds / kStep, 0.0f, 1.0f);
        if (std::fabs(a_tilt) > kOtherPose) {
            return a_correction * (1.0f - 0.1f * part);
        }
        if (std::fabs(a_tilt) < 0.02f) {
            return a_correction;
        }
        return std::clamp(a_correction - 0.08f * part * a_tilt, -kReach, kReach);
    }

    // The part of it that stays on while the head follows the mouse: none if it did not help (this idle takes no aim).
    inline float ForMouse(float a_correction, float a_tilt) { return std::fabs(a_tilt) <= kLevel ? a_correction : 0.0f; }
}
