#pragma once

// CameraEase - the menu's camera follows the player's face smoothly instead of jumping to it. No game code (checked by
// tests\Tests.cpp); src\RealMenu\MenuCamera.cpp measures where the face is. Distances in game units, times in seconds.

#include <algorithm>
#include <cmath>

namespace CameraEase
{
    constexpr float kTime = 0.12f;      // how slowly it follows: about 0.3 s until it is there
    constexpr float kMostStep = 0.05f;  // a longer frame (loading) counts as this much, or it would jump after it

    // One axis: where the camera is and how fast it moves.
    struct Axis
    {
        float at = 0.0f;
        float speed = 0.0f;

        // One frame towards a_goal, starting and stopping softly, never past it (critically damped spring).
        void Step(float a_goal, float a_seconds)
        {
            const float seconds = std::clamp(a_seconds, 0.0f, kMostStep);
            const float pull = 2.0f / kTime;
            const float way = at - a_goal;
            const float push = (speed + pull * way) * seconds;
            const float fade = std::exp(-pull * seconds);
            speed = (speed - pull * push) * fade;
            at = a_goal + (way + push) * fade;
            if (std::fabs(at - a_goal) < 0.05f && std::fabs(speed) < 1.0f) {
                at = a_goal;  // there: the camera's place no longer changes
                speed = 0.0f;
            }
        }
    };
}
