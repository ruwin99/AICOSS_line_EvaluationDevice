#pragma once

#include <stdint.h>

struct SensorPair {
    bool outer;
    bool inner;
};

enum class Phase { Clear, OuterTouched, CrossingOut, Outside, CrossingIn, Returning };

class Timer {
public:
    uint64_t lastMs = 0;
    unsigned count = 0;

    bool active() const { return active_; }
    uint64_t elapsed(uint64_t now) const { return active_ ? now - startedAt_ : 0; }
    uint64_t total(uint64_t now) const { return completedMs_ + elapsed(now); }

    void update(uint64_t now, bool active) {
        if (active == active_) return;
        if (active) {
            startedAt_ = now;
        } else {
            lastMs = now - startedAt_;
            completedMs_ += lastMs;
            ++count;
        }
        active_ = active;
    }

private:
    bool active_ = false;
    uint64_t startedAt_ = 0;
    uint64_t completedMs_ = 0;
};

class Side : public Timer {
public:
    Phase phase = Phase::Clear;

    void sample(uint64_t now, SensorPair sensor, unsigned gapMs) {
        const bool quiet = !sensor.outer && !sensor.inner;
        if (quiet && !quietPending_) {
            quietPending_ = true;
            quietSince_ = now;
        }
        const bool gapExpired = quietPending_ && now - quietSince_ >= gapMs;

        switch (phase) {
        case Phase::Clear:
            if (sensor.outer) {
                phase = sensor.inner ? Phase::Outside : Phase::OuterTouched;
            }
            break;
        case Phase::OuterTouched:
            if (sensor.inner && !gapExpired) {
                phase = Phase::CrossingOut;
            } else if (!sensor.outer && gapExpired) {
                phase = Phase::Clear;
            }
            break;
        case Phase::CrossingOut:
            if (quiet) phase = Phase::Outside;
            break;
        case Phase::Outside:
            if (sensor.inner && !sensor.outer) phase = Phase::CrossingIn;
            break;
        case Phase::CrossingIn:
            if (gapExpired && !sensor.inner) {
                phase = Phase::Outside;
            } else if (sensor.outer) {
                phase = Phase::Returning;
            }
            break;
        case Phase::Returning:
            if (quiet) phase = Phase::Clear;
            break;
        }

        if (!quiet) quietPending_ = false;
        update(now, phase != Phase::Clear);
    }

private:
    bool quietPending_ = false;
    uint64_t quietSince_ = 0;
};

class LineDetector {
public:
    explicit LineDetector(unsigned gapMs) : gapMs_(gapMs) {}

    Side left, right;
    Timer either;

    void sample(uint64_t now, SensorPair leftSensors, SensorPair rightSensors) {
        left.sample(now, leftSensors, gapMs_);
        right.sample(now, rightSensors, gapMs_);
        either.update(now, left.active() || right.active());
    }

private:
    unsigned gapMs_;
};
