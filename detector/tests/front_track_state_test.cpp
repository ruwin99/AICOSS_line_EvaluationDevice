#include "../../include/FrontTrackState.h"

#include <cassert>
#include <cstdio>

constexpr SensorPair clear{false, false};
constexpr SensorPair outer{true, false};
constexpr SensorPair inner{false, true};
constexpr SensorPair both{true, true};

static void outerAloneIsAnImmediateScoredExit() {
    FrontTrackDetector detector;
    detector.sample(50, clear);
    detector.sample(100, outer);
    assert(detector.offTrack() && detector.phase() == FrontPhase::AtLine);
    assert(detector.elapsed(120) == 20 && detector.totalOutMs(120) == 20);
    detector.sample(170, clear);
    assert(!detector.offTrack() && detector.phase() == FrontPhase::OnTrack);
    assert(detector.lastResult() == FrontResult::Touch && detector.lastMs() == 70);
    assert(detector.totalOutMs(200) == 70);
}

static void innerOffFirstIsATouch() {
    FrontTrackDetector detector;
    detector.sample(50, outer);
    assert(detector.phase() == FrontPhase::AtLine && detector.elapsed(100) == 50);
    detector.sample(110, both);
    assert(detector.phase() == FrontPhase::AtLine && detector.offTrack() && detector.elapsed(120) == 70);
    detector.sample(130, outer);
    assert(detector.phase() == FrontPhase::TurningBack && detector.offTrack());
    detector.sample(160, clear);
    assert(detector.phase() == FrontPhase::OnTrack);
    assert(detector.lastResult() == FrontResult::Touch && detector.lastMs() == 110);
    assert(detector.totalOutMs(200) == 110);
    detector.sample(200, inner);
    assert(detector.phase() == FrontPhase::AtLine && detector.offTrack());
    detector.sample(240, clear);
    assert(detector.lastResult() == FrontResult::Touch && detector.lastMs() == 40);
    assert(detector.totalMs(250) == 150 && detector.totalOutMs(250) == 150);
}

static void outerOffFirstRequiresAnOrderedReturn() {
    FrontTrackDetector detector;
    detector.sample(100, outer);
    detector.sample(110, both);
    detector.sample(130, inner);
    assert(detector.phase() == FrontPhase::Exiting && detector.offTrack());
    detector.sample(160, clear);
    detector.sample(900, clear);
    assert(detector.phase() == FrontPhase::OffTrack && detector.offTrack());
    assert(detector.elapsed(900) == 800 && detector.totalOutMs(900) == 800);

    detector.sample(901, outer);
    detector.sample(910, both);
    detector.sample(915, outer);
    detector.sample(920, clear);
    assert(detector.phase() == FrontPhase::OffTrack);

    detector.sample(1010, inner);
    detector.sample(1020, both);
    detector.sample(1050, outer);
    assert(detector.phase() == FrontPhase::Returning && detector.offTrack());
    detector.sample(1080, clear);
    assert(detector.phase() == FrontPhase::OnTrack && !detector.offTrack());
    assert(detector.lastResult() == FrontResult::Exit && detector.lastMs() == 980);
    assert(detector.totalOutMs(1200) == 980);

    detector.sample(1210, both);
    detector.sample(1220, outer);
    detector.sample(1240, clear);
    assert(detector.lastResult() == FrontResult::Touch && detector.lastMs() == 30);
    assert(detector.totalMs(1300) == 1010 && detector.totalOutMs(1300) == 1010);
}

static void cancelledOrIncompleteReturnIsStillOutside() {
    FrontTrackDetector detector;
    detector.sample(100, both);
    detector.sample(110, inner);
    detector.sample(120, both); // Hesitation while on the line.
    detector.sample(130, inner);
    detector.sample(140, clear);
    detector.sample(200, inner);
    detector.sample(210, both);
    detector.sample(220, inner); // Outer went OFF first on the attempted return.
    detector.sample(230, clear);
    assert(detector.phase() == FrontPhase::OffTrack && detector.elapsed(230) == 130);
    detector.sample(250, inner);
    detector.sample(260, both);
    detector.sample(270, clear); // Neither OFF order was observed.
    assert(detector.phase() == FrontPhase::OffTrack && detector.lastResult() == FrontResult::None);
    detector.sample(300, inner);
    detector.sample(310, both);
    detector.sample(320, outer);
    detector.sample(330, clear);
    assert(detector.lastResult() == FrontResult::Exit && detector.lastMs() == 230);
}

static void simultaneousOffHasNoKnownDirection() {
    FrontTrackDetector detector;
    detector.sample(100, both);
    detector.sample(130, clear);
    assert(detector.phase() == FrontPhase::Unknown && !detector.offTrack());
    assert(detector.elapsed(150) == 0 && detector.totalOutMs(150) == 30);
    assert(detector.lastResult() == FrontResult::Unknown && detector.lastMs() == 30);
    detector.sample(200, inner);
    assert(detector.phase() == FrontPhase::Unknown && detector.offTrack());
    detector.sample(210, both);
    detector.sample(220, outer);
    detector.sample(230, clear);
    assert(detector.phase() == FrontPhase::OnTrack);
    assert(detector.lastResult() == FrontResult::Unknown && detector.lastMs() == 30);
    assert(detector.totalMs(300) == 60 && detector.totalOutMs(300) == 60);
}

static void rightCrossingRequiresRightReturn() {
    FrontAxleDetector detector;
    assert(!detector.sample(10, clear, outer));
    assert(detector.offTrack() && detector.currentSide() == FrontSide::Right);
    assert(detector.phase() == FrontPhase::AtLine && detector.elapsed(12) == 2);
    detector.sample(14, clear, both);
    detector.sample(16, clear, inner);
    detector.sample(18, clear, clear);
    assert(detector.phase() == FrontPhase::OffTrack && detector.currentSide() == FrontSide::Right);

    detector.sample(20, inner, clear);
    detector.sample(22, both, clear);
    detector.sample(24, outer, clear);
    assert(!detector.sample(26, clear, clear));
    assert(detector.phase() == FrontPhase::OffTrack && detector.currentSide() == FrontSide::Right);

    detector.sample(30, clear, inner);
    detector.sample(32, clear, both);
    detector.sample(34, clear, outer);
    assert(detector.sample(36, clear, clear));
    assert(detector.lastMs() == 26 && detector.eventSide() == FrontSide::Both);
    assert(detector.rightResult() == FrontResult::Exit && detector.phase() == FrontPhase::OnTrack);
}

static void overlappingSidesCountOnceAndKeepEventDirection() {
    FrontAxleDetector detector;
    assert(!detector.sample(10, outer, clear));
    assert(detector.currentSide() == FrontSide::Left);
    assert(!detector.sample(15, outer, outer));
    assert(detector.currentSide() == FrontSide::Both);
    assert(!detector.sample(20, clear, outer));
    assert(detector.currentSide() == FrontSide::Right && detector.elapsed(20) == 10);
    assert(detector.sample(30, clear, clear));
    assert(detector.lastMs() == 20 && detector.totalOutMs(30) == 20);
    assert(detector.currentSide() == FrontSide::Unknown && detector.eventSide() == FrontSide::Both);
    assert(!detector.sample(40, clear, outer));
    assert(detector.sample(50, clear, clear));
    assert(detector.lastMs() == 10 && detector.totalOutMs(50) == 30);
    assert(detector.eventSide() == FrontSide::Right);
}

int main() {
    outerAloneIsAnImmediateScoredExit();
    innerOffFirstIsATouch();
    outerOffFirstRequiresAnOrderedReturn();
    cancelledOrIncompleteReturnIsStillOutside();
    simultaneousOffHasNoKnownDirection();
    rightCrossingRequiresRightReturn();
    overlappingSidesCountOnceAndKeepEventDirection();
    std::puts("7 front track sequences passed.");
}
