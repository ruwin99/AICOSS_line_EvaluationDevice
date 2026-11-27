#include "../../include/FrontRunState.h"

#include <cassert>
#include <cstdio>

constexpr SensorPair clear{false, false};
constexpr SensorPair outer{true, false};

int main() {
    FrontRun run;
    assert(run.state() == RunState::Idle && run.elapsed(1000) == 0 && run.id() == 0);
    assert(!run.sample(1100, outer, clear) && !run.track().offTrack());
    assert(run.command(RunAction::Stop, 1200) == RunChange::None);
    assert(run.command(RunAction::Start, 2000) == RunChange::Started);
    assert(run.id() == 1 && run.elapsed(2000) == 0);

    assert(!run.sample(2200, clear, outer));
    assert(run.track().currentSide() == FrontSide::Right);
    assert(run.command(RunAction::Pause, 2500) == RunChange::Paused);
    assert(!run.sample(6500, clear, clear) && run.track().offTrack());
    assert(run.elapsed(6500) == 500 && run.track().elapsed(run.elapsed(6500)) == 300);

    assert(run.command(RunAction::Start, 7000) == RunChange::Resumed);
    assert(run.id() == 1 && run.elapsed(7200) == 700);
    assert(run.sample(7200, clear, clear));
    assert(run.track().lastMs() == 500 && run.track().eventSide() == FrontSide::Right);
    assert(!run.sample(7300, outer, outer));
    assert(run.command(RunAction::Pause, 7500) == RunChange::Paused);
    assert(run.command(RunAction::Stop, 9000) == RunChange::StoppedDuringExit);
    assert(run.state() == RunState::Stopped && !run.track().offTrack());
    assert(run.elapsed(15000) == 1000 && run.track().totalOutMs(run.elapsed(15000)) == 700);
    assert(run.track().lastMs() == 200 && run.track().eventSide() == FrontSide::Both);
    assert(run.command(RunAction::Stop, 15000) == RunChange::None);
    assert(!run.sample(16000, outer, clear));

    assert(run.command(RunAction::Start, 16000) == RunChange::Started);
    assert(run.id() == 2 && run.elapsed(16000) == 0 && run.track().totalOutMs(0) == 0);
    assert(run.command(RunAction::Stop, 16500) == RunChange::Stopped);
    assert(run.elapsed(17000) == 500 && run.track().totalOutMs(500) == 0);
    std::puts("Run idle, start, pause, resume, stop and fresh-run timing passed.");
}
