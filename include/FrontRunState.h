#pragma once

#include "FrontTrackState.h"

enum class RunState { Idle, Running, Paused, Stopped };
enum class RunAction { Start, Pause, Stop };
enum class RunChange { None, Started, Resumed, Paused, Stopped, StoppedDuringExit };

inline const char* runStateName(RunState state) {
    switch (state) {
    case RunState::Running: return "RUNNING";
    case RunState::Paused: return "PAUSED";
    case RunState::Stopped: return "STOPPED";
    default: return "IDLE";
    }
}

class FrontRun {
public:
    RunChange command(RunAction action, uint64_t now) {
        switch (action) {
        case RunAction::Start:
            if (state_ == RunState::Running) return RunChange::None;
            if (state_ == RunState::Paused) {
                startTiming(now);
                return RunChange::Resumed;
            }
            elapsedMs_ = 0;
            ++id_;
            track_ = FrontAxleDetector{};
            startTiming(now);
            return RunChange::Started;
        case RunAction::Pause:
            if (state_ != RunState::Running) return RunChange::None;
            elapsedMs_ = elapsed(now);
            state_ = RunState::Paused;
            return RunChange::Paused;
        case RunAction::Stop:
            if (state_ == RunState::Idle || state_ == RunState::Stopped) return RunChange::None;
            elapsedMs_ = elapsed(now);
            state_ = RunState::Stopped;
            return track_.finish(elapsedMs_) ? RunChange::StoppedDuringExit : RunChange::Stopped;
        }
        return RunChange::None;
    }

    bool sample(uint64_t now, SensorPair left, SensorPair right) {
        return state_ == RunState::Running && track_.sample(elapsed(now), left, right);
    }

    uint64_t elapsed(uint64_t now) const {
        return elapsedMs_ + (state_ == RunState::Running ? now - startedAtMs_ : 0);
    }

    RunState state() const { return state_; }
    uint32_t id() const { return id_; }
    const FrontAxleDetector& track() const { return track_; }

private:
    void startTiming(uint64_t now) {
        startedAtMs_ = now;
        state_ = RunState::Running;
    }

    FrontAxleDetector track_;
    RunState state_ = RunState::Idle;
    uint32_t id_ = 0;
    uint64_t startedAtMs_ = 0;
    uint64_t elapsedMs_ = 0;
};
