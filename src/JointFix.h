#pragma once

// JointFix - Mu Joint Fix raises a character by the height of its feet. The feet of a bird or bat race lift the body by themselves (values in
// their mesh), so it was raised twice and floated. While such feet are on, that one fix is off for that character, by Mu Joint Fix's own
// script function. Its SL-OStim patch uses the same switch: HeightFixCore.h has the rules that keep the two apart.
namespace JointFix
{
    // Once, all data loaded: starts the check when Mu Joint Fix is there.
    void Start();

    // A save is being loaded: no scene is running.
    void GameLoading();
}
