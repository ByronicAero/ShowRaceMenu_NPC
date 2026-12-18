#pragma once

// SkseLog - reads skse64.log to tell why RaceMenu (skee64.dll) did not answer this plugin: SKSE did not load it, or SKSE's
// first start-up message (PostLoad, type 0) never reached it because the plugin before it never returned. No game code:
// tests\Tests.cpp checks it with lines in the format of a real skse64.log.

#include <istream>
#include <string.h>  // _stricmp
#include <map>
#include <string>
#include <vector>

struct SkseStartReport
{
    bool        readable = false;    // the log had SKSE's plugin lines
    bool        skeeListed = false;  // a "plugin skee64.dll ..." line was there
    bool        skeeLoaded = false;  // "... loaded correctly"
    std::string skeeLine;            // that line as SKSE wrote it
    bool        skeeGotStart = false;  // skee was sent message type 0
    bool        startFinished = false;  // the first type 0 dispatch ended ("dispatched message.")
    std::string stoppedAt;              // unfinished: the DLL the last type 0 message went to
};

// Reads skse64.log text (lines as SKSE 2.x writes them).
inline SkseStartReport ReadSkseStart(std::istream& a_in)
{
    SkseStartReport                    r;
    std::map<std::string, std::string> dllOf;  // handle -> DLL file name
    std::string                        skeeHandle;
    int                                depth = 0;      // nested dispatches (a plugin can dispatch while it gets one)
    bool                               inFirst = false;  // inside the first type 0 dispatch
    bool                               firstSeen = false;
    std::string                        lastSentTo;
    for (std::string line; std::getline(a_in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        // plugin skee64.dll (00000001 skee 00050000) loaded correctly (handle 18)
        if (line.starts_with("plugin ") && line.find(".dll") != std::string::npos) {
            r.readable = true;
            const auto dll = line.substr(7, line.find(".dll") + 4 - 7);
            if (const auto h = line.find("(handle "); h != std::string::npos) {
                dllOf[line.substr(h + 8, line.find(')', h) - (h + 8))] = dll;
            }
            if (_stricmp(dll.c_str(), "skee64.dll") == 0) {
                r.skeeListed = true;
                r.skeeLine = line;
                r.skeeLoaded = line.find("loaded correctly") != std::string::npos;
                if (const auto h = line.find("(handle "); h != std::string::npos) {
                    skeeHandle = line.substr(h + 8, line.find(')', h) - (h + 8));
                }
            }
            continue;
        }
        if (line.starts_with("dispatch message (")) {
            if (!firstSeen && depth == 0 && line.starts_with("dispatch message (0)")) {
                firstSeen = true;
                inFirst = true;
            }
            ++depth;
            continue;
        }
        if (line == "dispatched message.") {
            if (depth > 0 && --depth == 0 && inFirst) {
                inFirst = false;
                r.startFinished = true;
            }
            continue;
        }
        // sending message type 0 to plugin 18
        if (inFirst && depth == 1 && line.starts_with("sending message type 0 to plugin ")) {
            lastSentTo = line.substr(33);
            if (lastSentTo == skeeHandle) {
                r.skeeGotStart = true;
            }
        }
    }
    if (firstSeen && !r.startFinished && !lastSentTo.empty()) {
        const auto it = dllOf.find(lastSentTo);
        r.stoppedAt = it != dllOf.end() ? it->second : "plugin " + lastSentTo;
    }
    return r;
}
