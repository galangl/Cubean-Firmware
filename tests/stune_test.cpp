#include "../main/core.hpp"
#include <cassert>
#include <cmath>
#include <deque>
#include <iostream>
#include <memory>

using namespace cubean;
using S = CalibrationState;
enum class Trial { Save, Cancel, Cutoff, NoRise, Gap, Peak, Trip, ColdVeto };

static void restored(const Core& c) {
    assert(!c.heat && !c.pid && !c.assist.temporaryGains);
    assert(c.control.kind == 0 && c.setpoint == 173 && c.pidMax == 65 && c.slew == 8);
    assert(c.kp == 11 && c.ki == 1.25f && c.kd == 3);
}

static void simulate(Trial trial, unsigned waitMs=5000, bool extended=false, ManualModel model={}) {
    CalibrationPlan p;
    if (extended) p.selectMethod(true,1);
    else p.stune = true; // Original 300 s review, including older clients.
    p.kind = 1;
    const bool fast = trial == Trial::Peak;
    p.heat = fast ? 20 : 30;
    p.stepSeconds = fast ? 360 : 600;
    auto core = std::make_unique<Core>();
    auto& c = *core;
    auto& a = c.assist;
    constexpr uint64_t start = 52013;
    c.lastRx = start;
    c.temp = 25;
    c.setpoint = 173;
    c.kp = 11; c.ki = 1.25f; c.kd = 3;
    c.pidMax = p.heat - 1;
    assert(!a.calibrate(c, p, start).empty() && c.canIdle() && !c.armed);
    c.pidMax = 65; c.slew = 8;
    assert(a.calibrate(c, p, start).empty());
    a.manualModel=model;
    assert(!a.verify(c, start, a.runId).empty());

    // Closed-loop simulation using the actual capped, integer heat commands.
    // Challenge the tuner with both a fast plant and a slowly responding drum.
    // The extended cases use the same seven-second plant delay. As the
    // drum cools further, the forecast can veto a late confirmation.
    std::deque<double> lag(extended ? 700 : fast ? 1000 : 1800, 0);
    double bt = 25;
    bool reviewed = false, verifying = false, cooling = false;
    for (uint64_t i = 0; i < p.maxSeconds * 100 && a.calBusy(); ++i) {
        const uint64_t now = start + i * 10;
        const double applied = lag.front();
        lag.pop_front();
        lag.push_back(c.heat);
        bt += (25 + (fast ? 5.0 : 7.4) * applied - bt) * .01 / (fast ? 95 : 1000);
        if(a.calState == S::Cooling) bt += (25 - bt)*.01/120;
        // Missing two sample buckets still passes the full fit's 4 s gap
        // check. The shorter sTune window must independently reject it.
        const bool gap = trial == Trial::Gap && a.calState == S::Step &&
                         now - a.phaseStarted >= 11000 && now - a.phaseStarted < 13000;
        if (i % 25 == 0 && !gap) {
            c.lastRx = now;
            c.temp = trial == Trial::NoRise ? 25 : bt;
            if (trial == Trial::Trip && a.calState == S::Verify && c.heat > 0) c.temp = 92.1f;
            if (trial == Trial::Cutoff && a.calState == S::Step) c.temp = p.tempLimit - 5;
        }
        c.tick(now);
        assert(c.heat <= p.heat);
        if (a.calBusy()) assert(!a.canSave());
        if (a.calState == S::Observe || a.calState == S::Fit) {
            restored(c);
            assert(!a.candidateReady && c.fan == p.fan && c.drum == 2);
        }
        if (a.calState == S::Review) {
            assert(trial == Trial::Save || trial == Trial::Cancel || trial == Trial::Trip || trial == Trial::ColdVeto);
            restored(c);
            assert(a.fitEvaluated && a.modelSupported && a.fit.offSpan >= p.observe - 3);
            assert(a.candidateReady && !a.candidate.verified && a.candidate.valid());
            assert(a.candidate.control.kind == 1 && a.candidate.kd == 0);
            assert(a.candidate.kp > 0 && a.candidate.ki > 0);
            assert(a.candidate.limit == p.heat && a.candidate.slew <= c.slew);
            if (!reviewed) {
                const auto& s = a.stune;
                assert(a.stunePreview.held && a.stunePreview.peak <= p.verifyLimit());
                assert(s.ready && s.seconds > s.delay && s.seconds < a.pulse.duration());
                assert(s.delay > 0 && s.tau > 0 && s.gain > 0);
                // sTune 2.4.0 NoOvershoot_PI with seconds, degrees C and heat percent.
                assert(std::fabs(s.kp - .35 * s.tau / (s.gain * s.delay)) < 1e-5);
                assert(std::fabs(s.ki - 1. / (1.2 * s.tau)) < 1e-7);
                if(model.valid()) {
                    assert(std::fabs(a.candidate.kp-.35*model.tau/(model.gain*model.delay))<1e-5);
                    assert(std::fabs(a.candidate.ki-1./(1.2*model.tau))<1e-7);
                } else assert(a.candidate.kp == s.kp && a.candidate.ki == s.ki);
                assert(s.baselineKp > 0 && s.baselineKi > 0 && s.kp != s.baselineKp);
                assert(!a.saveCandidate(c).empty());
                assert(!a.verify(c, now, a.runId + 1).empty());
                reviewed = true;
            }
            if (now - a.phaseStarted < waitMs) continue;
            const auto result=a.verify(c, now, a.runId);
            if (trial == Trial::ColdVeto) {
                assert(!result.empty() && !a.reviewExpired && a.calState == S::Failed);
                assert(a.stunePreview.peak > p.verifyLimit() && !a.temporaryGains);
                continue;
            }
            assert(result.empty());
            assert(!a.verify(c, now, a.runId).empty());
            assert(a.temporaryGains && c.pid && c.control.kind == 1);
            assert(c.kp == a.candidate.kp && c.ki == a.candidate.ki && c.kd == 0);
            assert(c.pidMax == p.heat && c.setpoint == p.verifyTarget);
            verifying = true;
        }
        if (trial == Trial::Cancel && a.calState == S::Verify && c.heat > 0) {
            assert(a.cancelCalibration(c).empty());
        }
        if (a.calState == S::Cooling) {
            restored(c);
            assert(c.cooling && c.fan == 100 && !a.candidate.verified);
            cooling = true;
        }
    }
    restored(c);
    assert(!a.saved.hasActive && !a.saved.presetCount);
    if (trial == Trial::Save) {
        for (const auto& why : a.failures) std::cerr << why << '\n';
        assert(reviewed && verifying && cooling && c.temp <= 50 && a.calState == S::Complete);
        assert(a.canSave() && a.saveCandidate(c).empty() && !a.canSave());
        assert(a.saved.presets[0].verified && c.control.kind == 1 && c.pidMax == p.heat);
        assert(!c.heat && !c.pid && !a.saveCandidate(c).empty());
        assert(a.rollback(c).empty());
        restored(c);
    } else {
        assert(!a.candidateReady && !a.canSave() && !a.saveCandidate(c).empty());
        assert(c.cooling && c.fan == 100 && c.drum == 2);
        if (trial == Trial::Cancel) assert(reviewed && verifying && a.calState == S::Cancelled);
        else if (trial == Trial::ColdVeto) assert(reviewed && !verifying && !a.verificationPeak);
        else if (trial == Trial::Trip) assert(reviewed && verifying && a.calState == S::Failed && a.verificationPeak > 92);
        else assert(!reviewed && !verifying && a.calState == S::Failed && !a.failures.empty());
        if (trial == Trial::Cutoff) assert(a.pulse.duration() < 1);
        if (trial == Trial::Peak) assert(a.stune.ready && a.stunePreview.peak > p.verifyLimit() && a.standardPreview.peak < p.verifyLimit());
        if (trial == Trial::Gap) assert(a.modelSupported && !a.stune.ready);
    }
}

static void highPower() {
    CalibrationPlan p;
    assert(p.heat == 30);
    for (bool stune : {false, true}) {
        p.stune = stune;
        for (int heat = 4; heat <= 81; ++heat) {
            p.heat = heat;
            assert(p.valid() == (heat >= 5 && heat <= (stune ? 80 : 40)));
        }
    }
    p.heat = 79.5f;
    assert(!p.valid());
    p.heat = 80;
    p.tempLimit = 160;
    constexpr uint64_t start = 50000;
    auto pulse = [&]() {
        auto core = std::make_unique<Core>();
        auto& c = *core;
        c.temp = 25;
        c.lastRx = start;
        c.pidMax = 79;
        assert(!c.assist.calibrate(c,p,start).empty() && c.canIdle() && !c.armed);
        c.pidMax = 80;
        assert(c.assist.calibrate(c,p,start).empty());
        for (unsigned s = 0; s <= p.baselineSeconds; ++s) {
            assert(!c.heat && !c.pid);
            c.lastRx = start + 1000*s;
            c.tick(c.lastRx);
        }
        assert(c.assist.calState == S::Step && c.assist.pulse.level == 80);
        assert(c.heat == 80 && !c.pid && c.fan == p.fan && c.drum == 2);
        return core;
    };
    auto stopped = [](const Core& c) {
        assert(!c.heat && !c.pid && !c.armed && c.cooling && c.fan == 100 && c.drum == 2);
        assert(!c.assist.canSave() && !c.assist.candidateReady && !c.assist.saved.hasActive);
        assert(c.pidMax == 80 && c.control.kind == 0 && c.kp == 12);
    };
    auto c = pulse();
    assert(c->assist.cancelCalibration(*c).empty() && c->assist.calState == S::Cancelled);
    stopped(*c);
    c = pulse();
    c->temp = p.tempLimit;
    c->lastRx += 250;
    c->tick(c->lastRx);
    assert(c->assist.calState == S::Failed);
    stopped(*c);
    c = pulse();
    c->temp = p.tempLimit - 5;
    c->lastRx += 1000;
    c->tick(c->lastRx);
    assert(!c->heat && c->assist.pulse.duration() <= 1);
    assert(c->assist.calState == S::Failed && !c->assist.stune.ready);
    stopped(*c);
    c = pulse();
    for (unsigned s = 1; s <= 90; ++s) {
        assert(c->heat == 80 && c->assist.calState == S::Step);
        c->temp = 25 + 1.9f*s/90;
        c->lastRx += 1000;
        c->tick(c->lastRx);
    }
    assert(c->assist.calState == S::Failed && c->assist.pulse.off-c->assist.pulse.on == 90000);
    stopped(*c);

    // Delayed heating from actual 80% commands. The rise guard should end
    // this pulse before the fixed cut point, with ample data for the fit.
    c = pulse();
    auto& a = c->assist;
    std::deque<double> lag(1800, 0);
    double bt = 25;
    const auto on = c->lastRx;
    for (unsigned i = 1; i <= (p.stepSeconds+p.observe+p.compute)*100 && a.calBusy(); ++i) {
        bt += (25 + 3*lag.front() - bt)*.01/600;
        lag.pop_front();
        lag.push_back(c->heat);
        const auto now = on + 10*i;
        if (i%25 == 0) { c->temp = bt; c->lastRx = now; }
        const auto prev = a.calState;
        c->tick(now);
        if (prev == S::Step && a.calState == S::Observe) {
            assert(c->temp < p.tempLimit - 5);
            assert(std::fabs(a.phaseLimit() + a.pulse.duration() - (p.stepSeconds + p.observe)) <= 1);
        }
        assert(c->heat == (a.calState == S::Step ? 80 : 0) && !c->pid && !a.canSave());
        if (a.calState == S::Review) break;
    }
    assert(a.pulse.duration() >= 150 && a.pulse.duration() < p.stepSeconds);
    assert(a.fit.offSpan + a.pulse.duration() >= p.stepSeconds + p.observe - 3);
    assert(a.modelSupported && a.stune.ready && !a.saved.hasActive);
    if (a.calState == S::Review) {
        assert(a.candidate.limit == 80 && !a.candidate.verified);
        assert(a.cancelCalibration(*c).empty());
    } else {
        assert(a.calState == S::Failed && (!a.stunePreview.held || a.stunePreview.peak > p.verifyLimit()));
    }
    stopped(*c);
}

int main() {
    ManualModel measured{7.4f,1000,18};
    assert(measured.valid());
    assert((!ManualModel{NAN,1000,18}.valid()));
    assert((!ManualModel{7,1000,0}.valid()));
    assert((!ManualModel{7,2400,4}.valid()));
    Core idle;
    assert(!idle.assist.retryManual(idle,100,1,measured).empty());
    assert(!idle.heat&&!idle.armed&&!idle.assist.canSave());
    simulate(Trial::Save,5000,false,measured);
    simulate(Trial::NoRise,5000,false,measured);
    highPower();
    CalibrationPlan p;
    assert(!p.stune && p.valid());
    p.stune = true;
    for (int kind : {0, 1, 2}) {
        p.kind = kind;
        assert(p.valid() == (kind == 1));
    }
    for (auto trial : {Trial::Save, Trial::Cancel, Trial::Cutoff, Trial::NoRise, Trial::Gap, Trial::Peak, Trial::Trip}) simulate(trial);
    simulate(Trial::Save,301000,true);
    simulate(Trial::ColdVeto,899990,true);
    std::cout << "PASS delayed verification, cooling, separate save, rollback and colder-start veto\n";
    std::cout << "PASS sTune PI limits through 80%, verification, save, rollback and cancellation\n";
}
