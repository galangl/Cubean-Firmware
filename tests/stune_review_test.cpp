#include "../main/core.hpp"
#include <cassert>
#include <iostream>
#include <memory>

using namespace cubean;
using S=CalibrationState;
constexpr uint64_t epoch=29013, entered=epoch+1900000;

// Independent of model fitting. The closed loop and colder-start veto are
// exercised end to end by stune_test and stune_onset_test.
static std::unique_ptr<Core> review(bool extended=true) {
    auto c=std::make_unique<Core>();
    CalibrationPlan p;
    if(extended) p.selectMethod(true,1);
    else p.stune=true;
    c->temp=25; c->lastRx=epoch;
    auto &a=c->assist;
    assert(a.calibrate(*c,p,epoch).empty());
    a.candidate=a.beforeCal; a.candidate.control.kind=1;
    a.candidateReady=a.fitEvaluated=a.modelSupported=true;
    a.baselineTemp=25; a.modelGain=7.4f; a.modelTau=1000; a.modelDelay=7;
    a.phase(S::Review,entered,"Review");
    c->temp=50; c->lastRx=entered;
    assert(a.canVerify(*c,entered)&&a.phaseLeft(entered)==p.review);
    return c;
}
static void stopped(Core &c,uint64_t now,bool expired){
    auto &a=c.assist;
    assert(a.calState==S::Failed&&a.reviewExpired==expired);
    assert(!a.canVerify(c,now)&&!a.verify(c,now,a.runId).empty());
    assert(!a.candidateReady&&!a.temporaryGains&&!a.verifiedCandidate&&!a.verificationPeak);
    assert(!a.canSave()&&!a.saveCandidate(c).empty()&&!a.candidateSaved&&!a.saved.hasActive);
    assert(!c.pid&&!c.heat&&c.cooling&&c.fan==100&&c.drum==2);
    assert(!a.failures.empty()&&a.phaseLeft(now)==0);
}
int main(){
    CalibrationPlan p;
    p.selectMethod(true,3);
    assert(p.valid()&&p.kind==1&&p.maxSeconds==4800&&p.minimum()==4710&&p.review==900);
    p.selectMethod(false,2);
    assert(p.valid()&&p.kind==2&&p.maxSeconds==4200&&p.minimum()==4110&&p.review==300);
    p.maxSeconds=4500;p.selectMethod(true,3);p.selectMethod(true,3);
    assert(p.valid()&&p.maxSeconds==4500&&p.review==300);
    p.stepSeconds=390;p.syncReview();assert(p.review==900&&p.minimum()==4500&&p.valid());
    p.stepSeconds=391;assert(!p.valid());p.syncReview();assert(p.valid()&&p.review==300);
    for(bool extended:{false,true}){
        auto c=review(extended);auto &a=c->assist;
        const auto end=entered+(extended?900000:300000);
        for(auto now=entered;now<end;now+=1000){
            c->lastRx=now;c->tick(now);
            assert(a.phaseLeft(now)==(end-now)/1000&&a.canVerify(*c,now));
            assert(!c->pid&&!c->heat&&!a.canSave()&&!a.reviewExpired);
            assert(c->fan==30&&c->drum==2&&a.calState==S::Review);
        }
        c->lastRx=end-1;
        assert(a.phaseLeft(end-1)==1&&a.canVerify(*c,end-1));
        assert(!a.verify(*c,end-1,a.runId+1).empty()&&!c->pid);
        // A request can arrive after the deadline but before the next tick.
        assert(!a.phaseLeft(end)&&!a.canVerify(*c,end));
        assert(!a.verify(*c,end,a.runId).empty()&&!c->pid&&!c->heat);
        c->tick(end);stopped(*c,end,true);
        assert(a.message=="Review expired. No verification or save.");
        assert(a.failures.front().find(extended?"limit 900 s":"limit 300 s")!=std::string::npos);
        const auto old=a.runId;
        c->stop();c->lastRx=end+100;
        assert(a.calibrate(*c,p,end+100).empty()&&!a.reviewExpired&&a.runId!=old);
        assert(!a.verify(*c,end+100,old).empty()&&!c->heat&&!c->pid);
    }
    for(int issue=0;issue<5;++issue){
        auto c=review();auto &a=c->assist;
        const auto end=entered+900000;
        c->lastRx=end;
        switch(issue){
            case 0:c->temp=89;break; // Too warm for the reviewed start
            case 1:c->lastRx=end-3001;break;
            case 2:c->fan=31;break;
            case 3:c->fault=true;break;
            case 4:a.modelGain=2;break; // Hold unreachable
        }
        c->tick(end);stopped(*c,end,false);
    }
    auto c=review();auto &a=c->assist;
    const auto cutoff=epoch+(a.calPlan.maxSeconds-a.calPlan.verify-a.calPlan.cool)*1000;
    a.phaseStarted=cutoff-899950; // simulate a delayed transition
    c->lastRx=cutoff-1;
    assert(a.phaseLeft(cutoff-1)==1&&a.canVerify(*c,cutoff-1));
    assert(!a.phaseLeft(cutoff)&&!a.canVerify(*c,cutoff));
    c->tick(cutoff);stopped(*c,cutoff,false);
    std::cout<<"PASS sTune review 300/900 s, run binding, exact deadlines, heat off, safety precedence and cooling reserve\n";
}
