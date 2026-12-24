#include "../main/core.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

using namespace cubean;
using Phase = CalibrationState;
enum class Case { Standard, Delayed, Immediate, SlowRamp, Spike };

// Synthetic 600 s pulse. A transient peaking at +6 C two minutes into
// heating pulls the single-time-constant fits to the zero-delay boundary.
static double temperature(double t, Case trial) {
    if (trial == Case::Spike && t == 4) return 23;
    if (trial == Case::SlowRamp && t <= 12) return 22 + .04 * t;
    const double lag = trial == Case::Immediate ? 0 : 5;
    const double u = std::max(0., t - lag);
    const double rise = 30 * 7.5 * (1 - std::exp(-std::min(600., u) / 950));
    return 22 + rise * std::exp(-std::max(0., u - 600) / 950)
              + 6 * (u / 120) * std::exp(1 - u / 120);
}

static void simulate(Case trial) {
    auto core = std::make_unique<Core>();
    auto& c = *core;
    auto& a = c.assist;
    CalibrationPlan p;
    p.stune = trial != Case::Standard;
    constexpr uint64_t start = 50000;
    c.temp = 22;
    c.lastRx = start;
    assert(a.calibrate(c, p, start).empty());
    uint64_t now = start;
    for (; now < start + 2000000 && a.calBusy() && a.calState != Phase::Review; now += 10) {
        if ((now - start) % 250 == 0) {
            c.lastRx = now;
            if (a.pulse.on) c.temp = temperature((now - start - a.pulse.on) / 1000., trial);
        }
        c.tick(now);
        assert(c.heat == (a.calState == Phase::Step ? 30 : 0));
        assert(!c.pid && !a.temporaryGains && !a.canSave());
    }
    assert(a.fitEvaluated && !a.saved.hasActive && !a.candidateSaved);
    if (trial != Case::Delayed) {
        assert(a.calState == Phase::Failed && c.cooling && c.fan == 100);
        assert(a.fit.full.delay == 0 && a.fit.train.delay == 0 && a.fit.onsetDelay == 0);
        assert(!a.modelSupported && !a.candidateReady && !a.stune.ready);
        return;
    }
    assert(a.calState == Phase::Review && a.candidateReady && a.modelSupported);
    assert(a.failures.empty() && a.stune.ready && !a.candidate.verified);
    assert(std::fabs(a.fit.onsetDelay - 6) < .01);
    assert(a.fit.full.delay == a.fit.onsetDelay && a.fit.train.delay == a.fit.onsetDelay);
    assert(a.stune.delay > a.fit.onsetDelay && a.stunePreview.held);
    assert(a.stunePreview.peak <= p.verifyLimit() && a.canVerify(c, now));

    // With a colder verification start, the measured onset alone would
    // allow verification. The slower sTune delay must veto it at confirmation.
    c.temp = 45;
    c.lastRx = now;
    auto preview = [&](float delay) {
        auto plant = a.fit.full;
        plant.delay = delay;
        return previewHold(p, plant, a.baselineTemp, c.temp, a.candidate.control.periodMs,
                           a.candidate.slew, a.candidate.kp, a.candidate.ki);
    };
    const auto first = preview(a.fit.onsetDelay);
    assert(first.held && first.peak < p.verifyLimit());
    assert(preview(a.stune.delay).peak > p.verifyLimit());
    assert(a.canVerify(c, now) && !a.verify(c, now, a.runId).empty());
    assert(a.calState == Phase::Failed && c.cooling && !c.heat && !c.pid);
    assert(!a.temporaryGains && !a.candidateReady && !a.canSave());
}

int main() {
    for (auto trial : {Case::Standard, Case::Delayed, Case::Immediate, Case::SlowRamp, Case::Spike})
        simulate(trial);
    std::cout << "PASS sTune onset recovery, ambiguous traces and verification veto\n";
}
