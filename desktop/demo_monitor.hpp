// R29: what the monitor says, from the selection and the feed. No drawing, so it can be tested alone.
// Wording: design/click-a-computer/notes.md, States, and mockup.html.
#pragma once
#include "demo_selection.hpp"

namespace demo {

// Only an agent of the app with a session has a computer. GitHub status never does.
inline bool hasComputer(const Agent& a) { return !a.git && !a.members.empty() && !a.id.empty(); }

// The feed now, which can change while the monitor is open (Pause) without a new selection.
inline Feed feedNow(bool paused, bool fresh, bool problem, int64_t updatedMs) {
    return paused ? Feed::Paused : fresh && !problem && updatedMs > 0 ? Feed::Live : Feed::Disconnected;
}

// The red line under the title. Empty while live. asOf: the snapshot's local time.
inline std::string feedBand(Feed feed, const std::string& asOf) {
    if (feed == Feed::Live) return {};
    return std::string(feed == Feed::Paused ? "Updates paused" : "Disconnected") + ". This is from " + asOf + " and may have changed.";
}

inline bool isCurrent(const Selection& s) { return s.timing == Timing::Current || s.timing == Timing::CurrentAsOf; }
// Green only while current and live.
inline bool labelLive(const Selection& s, Feed feed) { return isCurrent(s) && feed == Feed::Live; }
inline std::string frameLabel(const Selection& s, Feed feed, const std::string& asOf) {
    if (!isCurrent(s)) return "Latest demo";
    return feed == Feed::Live ? "Current demo" : "Current demo as of " + asOf;
}
inline std::string frameReason(const Selection& s) {
    return isCurrent(s) ? "Its task is in progress." : s.timing == Timing::LatestAgentIdle
        ? "Its task is still open, but the agent is not working." : "Its task is not in progress.";
}

inline std::string stepsName(const Selection& s, Feed feed) { return s.busy && feed == Feed::Live ? "live steps" : "last recorded steps"; }

enum class PictureView { Waiting, Shown, Missing, Unreadable };
// The words at the top of the screen, when it shows words instead of a picture.
inline std::string screenHeading(const Selection& s, Feed feed, PictureView picture) {
    const auto steps = "These are its " + stepsName(s, feed) + ".";
    switch (s.kind) {
        case Kind::NoRecord: return "No demo recorded. " + steps;
        case Kind::NotFound: return "Demo not found. " + steps;
        case Kind::TestProgram: return "This demo is a test program. It has no picture and nothing to open.";
        case Kind::Page: break;
    }
    if (picture == PictureView::Missing) return "There is no picture of this demo. Open demo still works.";
    if (picture == PictureView::Unreadable) return "The picture of this demo can\xE2\x80\x99t be read. Open demo still works.";
    return {};  // Waiting for the picture, or showing it: the label row says enough.
}

inline std::string kindName(Kind k) { return k == Kind::Page ? "Web page" : k == Kind::TestProgram ? "Test program" : ""; }
inline std::string olderNote(const std::string& taken) {
    return "The demo changed after this picture was taken on " + taken + ". Open demo shows the newest.";
}
constexpr const char* pictureCaption = "This is a picture. Open demo to use it.";
constexpr const char* notOpened = "Not opened. The file is missing, or it is not a web page in this app\xE2\x80\x99s folder.";
constexpr const char* noSteps = "No steps recorded yet.";
constexpr const char* noResult = "No result recorded yet.";

} // namespace demo
