#pragma once

// HeightFixCore - when Mu Joint Fix's height fix is switched for one character (JointFix.cpp). No game code: checked by tests\Tests.cpp.

#include <set>
#include <string>
#include <string_view>

namespace HeightFix
{
    enum class Do
    {
        kNothing,
        kOff,
        kOn
    };

    // a_lifts: the feet it wears lift the body by themselves. a_offByUs: we switched the fix off for it. a_due: time to ask again (the SL-OStim
    // patch switches it on for everybody at a scene's end). On again only when it was us who switched it off, never during a scene.
    inline Do Decide(bool a_lifts, bool a_offByUs, bool a_due, bool a_scene)
    {
        if (a_lifts) {
            return !a_offByUs || a_due ? Do::kOff : Do::kNothing;
        }
        return a_offByUs && !a_scene ? Do::kOn : Do::kNothing;
    }

    // The scenes running now, by the script events the patch listens to as well.
    class Scenes
    {
    public:
        // a_what: the event's argument (SexLab: the scene's number). True: a scene ended.
        bool Event(std::string_view a_event, const std::string& a_what)
        {
            if (a_event == "ostim_prestart" || a_event == "ostim_start") {
                _running.insert("ostim");
            } else if (a_event == "AnimationStart") {
                _running.insert("sexlab " + a_what);
            } else if (a_event == "ostim_end") {
                return _running.erase("ostim") > 0;
            } else if (a_event == "AnimationEnd") {
                return _running.erase("sexlab " + a_what) > 0;
            }
            return false;
        }

        bool Running() const { return !_running.empty(); }
        void Clear() { _running.clear(); }

    private:
        std::set<std::string> _running;
    };
}
