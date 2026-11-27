#pragma once

#include "LineState.h"

enum class FrontPhase { OnTrack, AtLine, Exiting, TurningBack, OffTrack, Returning, Unknown };
enum class FrontResult { None, Touch, Exit, Unknown };
enum class FrontSide { Unknown, Left, Right, Both };

inline const char* frontSideName(FrontSide side) {
    switch (side) {
    case FrontSide::Left: return "left";
    case FrontSide::Right: return "right";
    case FrontSide::Both: return "both";
    default: return "unknown";
    }
}

class FrontTrackDetector {
public:
    void sample(uint64_t now, SensorPair sensors) {
        const FrontPhase previous = phase_;
        advancePhase(sensors);

        // A line hit is already a scored exit. A full crossing keeps it active off the tape.
        const bool out = sensors.outer || sensors.inner || fullyOutside();
        const bool finished = time_.active() && !out;
        time_.update(now, out);
        if (!finished) return;

        if (previous == FrontPhase::OffTrack) {
            lastResult_ = FrontResult::Exit;
        } else if (previous == FrontPhase::Unknown || phase_ == FrontPhase::Unknown) {
            lastResult_ = FrontResult::Unknown;
        } else {
            lastResult_ = FrontResult::Touch;
        }
    }

    FrontPhase phase() const {
        if (fullyOutside() && returnStep_ != ReturnStep::Waiting) return FrontPhase::Returning;
        if (phase_ == FrontPhase::OnTrack && offTrack()) return FrontPhase::AtLine;
        return phase_;
    }
    bool offTrack() const { return time_.active(); }
    uint64_t elapsed(uint64_t now) const { return time_.elapsed(now); }
    uint64_t lastMs() const { return time_.lastMs; }
    uint64_t totalMs(uint64_t now) const { return time_.total(now); }
    uint64_t totalOutMs(uint64_t now) const { return time_.total(now); }
    FrontResult lastResult() const { return lastResult_; }

private:
    enum class ReturnStep { Waiting, InnerOnly, Both, OuterOnly };
    bool fullyOutside() const { return phase_ == FrontPhase::OffTrack; }

    void advancePhase(SensorPair sensors) {
        if (fullyOutside() || phase_ == FrontPhase::Unknown) {
            if (observeReturn(sensors)) phase_ = FrontPhase::OnTrack;
            return;
        }

        if (sensors.outer && sensors.inner) {
            phase_ = FrontPhase::AtLine;
        } else if (phase_ == FrontPhase::OnTrack) {
            return;
        } else if (sensors.inner) {
            phase_ = FrontPhase::Exiting;
        } else if (sensors.outer) {
            phase_ = FrontPhase::TurningBack;
        } else if (phase_ == FrontPhase::Exiting) {
            phase_ = FrontPhase::OffTrack;
        } else if (phase_ == FrontPhase::TurningBack) {
            phase_ = FrontPhase::OnTrack;
        } else {
            phase_ = FrontPhase::Unknown;
        }
    }

    bool observeReturn(SensorPair sensors) {
        // Required return pattern: inner only -> both -> outer only -> clear.
        if (sensors.outer && sensors.inner) {
            if (returnStep_ != ReturnStep::Waiting) returnStep_ = ReturnStep::Both;
        } else if (sensors.inner) {
            returnStep_ = ReturnStep::InnerOnly;
        } else if (sensors.outer) {
            if (returnStep_ == ReturnStep::Both) {
                returnStep_ = ReturnStep::OuterOnly;
            } else if (returnStep_ != ReturnStep::OuterOnly) {
                returnStep_ = ReturnStep::Waiting;
            }
        } else {
            const bool returned = returnStep_ == ReturnStep::OuterOnly;
            returnStep_ = ReturnStep::Waiting;
            return returned;
        }
        return false;
    }

    FrontPhase phase_ = FrontPhase::OnTrack;
    ReturnStep returnStep_ = ReturnStep::Waiting;
    FrontResult lastResult_ = FrontResult::None;
    Timer time_;
};

class FrontAxleDetector {
public:
    bool sample(uint64_t now, SensorPair leftSensors, SensorPair rightSensors) {
        left_.sample(now, leftSensors);
        right_.sample(now, rightSensors);
        const bool leftOut = left_.offTrack();
        const bool rightOut = right_.offTrack();
        currentSide_ = leftOut && rightOut ? FrontSide::Both :
            leftOut ? FrontSide::Left : rightOut ? FrontSide::Right : FrontSide::Unknown;

        const bool out = leftOut || rightOut;
        if (out) {
            if (!time_.active()) eventSide_ = currentSide_;
            else if (currentSide_ != eventSide_) eventSide_ = FrontSide::Both;
        }
        // Measure the union of the two sides, including overlapping line touches.
        const bool completed = time_.active() && !out;
        time_.update(now, out);
        return completed;
    }

    FrontPhase phase() const {
        const FrontPhase left = left_.phase();
        const FrontPhase right = right_.phase();
        if (currentSide_ == FrontSide::Left) return left;
        if (currentSide_ == FrontSide::Right) return right;
        if (!offTrack()) {
            return left == FrontPhase::Unknown || right == FrontPhase::Unknown ?
                FrontPhase::Unknown : FrontPhase::OnTrack;
        }
        if (left == FrontPhase::OffTrack || right == FrontPhase::OffTrack) return FrontPhase::OffTrack;
        if (left == FrontPhase::Returning || right == FrontPhase::Returning) return FrontPhase::Returning;
        if (left == FrontPhase::Exiting || right == FrontPhase::Exiting) return FrontPhase::Exiting;
        if (left == FrontPhase::TurningBack || right == FrontPhase::TurningBack) return FrontPhase::TurningBack;
        return FrontPhase::AtLine;
    }

    FrontSide currentSide() const { return currentSide_; }
    FrontSide eventSide() const { return eventSide_; }
    bool offTrack() const { return time_.active(); }
    uint64_t elapsed(uint64_t now) const { return time_.elapsed(now); }
    uint64_t totalOutMs(uint64_t now) const { return time_.total(now); }
    uint64_t lastMs() const { return time_.lastMs; }
    FrontResult leftResult() const { return left_.lastResult(); }
    FrontResult rightResult() const { return right_.lastResult(); }

    bool finish(uint64_t now) {
        const bool finished = time_.active();
        time_.update(now, false);
        currentSide_ = FrontSide::Unknown;
        left_ = FrontTrackDetector{};
        right_ = FrontTrackDetector{};
        return finished;
    }

private:
    FrontTrackDetector left_;
    FrontTrackDetector right_;
    Timer time_;
    FrontSide currentSide_ = FrontSide::Unknown;
    FrontSide eventSide_ = FrontSide::Unknown;
};
