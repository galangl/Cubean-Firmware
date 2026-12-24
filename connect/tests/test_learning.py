import copy
import math
import sqlite3
import pytest
from cubean_roast_mcp.learning import Store,fit_loaded
from cubean_roast_mcp.models import Profile


def profile():
    return dict(schema=1,revision=1,id='beans-test',name='Test beans',context='Same beans / same hardware',weight=150.0,trackAfter=90,maxSeconds=400,heatLimit=70.0,trim=10.0,fanMinimum=30.0,tempLimit=230.0,points=[[0,160.,40.,30.],[90,100.,50.,30.],[200,150.,50.,30.],[400,200.,40.,30.]])

def roast(store,session=1,p=None,error=5,auto=True,manual=0,weight=150,missing=False,boot='boot1'):
    from cubean_roast_mcp.models import at
    p=p or profile();rows=[]
    for sec in range(1,401):
        if missing and 210<=sec<240:continue
        t=at(p,sec);rows.append([sec,t[1]-error,10,min(69,t[2]+6),t[3]])
    for end,running in [(160,True),(300,True),(400,False)]:
        state=dict(session=session,bootId=boot,decoderId='atom-v08',batch={'beans':'Test','weight':weight},running=running,events=[0,180,-1,-1,-1,-1 if running else 400],autoControl=dict(kind=1,kp=1,ki=.01,kd=0,limit=70,slew=5,period=1000,b0=.05,wc=.02,wo=.1),elapsed=end,pid=auto and running,fault=False,more=False,data={'BT':150,'Heat':55,'Fan':30,'Drum':100,'Cool':0},assist={'manualChanges':manual,'profileState':('running' if running else 'ended') if auto else 'staged','tracking':auto})
        rid=store.ingest({'state':state,'details':{'profile':p},'rows':[q for q in rows if q[0]<=end],'controller':'Cubean-test','firmware':'0.9.0-viewe-full'})
    return rid


def test_persistent_observation_and_candidate(tmp_path):
    s=Store(tmp_path);rid=roast(s,1);assert s.roast(rid)['analysis']['decision']=='needs_comparable_roast'
    rid2=roast(s,2);c=s.candidates()[0];assert c['source_roasts']==[rid2,rid]
    assert all(abs(x[1])<=3 for x in c['changes'])
    assert c['profile']['points'][0]==c['parent_profile']['points'][0]
    assert all(a[1]==b[1] and a[3]==b[3] for a,b in zip(c['profile']['points'],c['parent_profile']['points']))
    restored=Store(tmp_path);assert len(restored.list_roasts())==2;assert restored.candidates()==s.candidates()
    restored.feedback(rid,'Fruit improved but too dry',7);assert restored.roast(rid)['feedback']['rating']==7
    assert restored.roast(rid)['analysis']['tracking']['mae_c']==5
    restored.decide(c['id'],'rejected');assert restored.candidates()[0]['status']=='rejected'


def test_manual_incomplete_and_changed_context_do_not_learn(tmp_path):
    s=Store(tmp_path);a=roast(s,1,auto=False);assert s.roast(a)['analysis']['pid_validation']=='Not established'
    b=roast(s,2,manual=1);assert not s.roast(b)['analysis'].get('learning_eligible')
    c=roast(s,3,missing=True);assert s.roast(c)['analysis']['quality']['largest_gap_seconds']==31
    roast(s,4,weight=150);roast(s,5,weight=200);assert not s.candidates()


def test_no_change_and_worse_candidate(tmp_path):
    s=Store(tmp_path);roast(s,1,error=1);rid=roast(s,2,error=1);assert s.roast(rid)['analysis']['decision']=='no_change'
    s=Store(tmp_path/'worse');roast(s,1);roast(s,2);c=s.candidates()[0]
    rid=roast(s,3,p=c['profile'],error=9);a=s.roast(rid)['analysis'];assert a['decision']=='candidate_not_improved';assert len(s.candidates())==1


def test_restart_never_splices_sessions(tmp_path):
    s=Store(tmp_path);first=roast(s,1,boot='first');second=roast(s,1,boot='second');assert first!=second
    assert len(s.roast(first,True)['samples'])==400
    assert len(s.roast(second,True)['samples'])==400


def test_profile_validation_and_assessment(tmp_path):
    s=Store(tmp_path);p=profile();assert s.assess(p)['coverage_fraction']==0
    for field,value in [('trim',50),('points',[[0,200,40,30],[0,210,40,30]])]:
        invalid=copy.deepcopy(p);invalid[field]=value
        with pytest.raises(ValueError):Profile.model_validate(invalid)
    rid=roast(s);draft=s.profile_from_roast(rid);assert len(draft['points'])<=64 and draft['points'][0][0]==0


def test_passive_model_refuses_unidentifiable_and_estimates_supported_response():
    assert fit_loaded([[i,25+i*.1,0,20,30] for i in range(600)]) is None
    y=120;history=[];rows=[]
    for i in range(1400):
        u=25+7*math.sin(i/41)+5*math.sin(i/87);history.append(u)
        h=history[max(0,i-10)];y+=(25+5*h-y)/95
        rows.append([i,y,None,u,30])
    m=fit_loaded(rows);assert m is not None;assert 80<m['tau']<110 and 4<m['gain']<6
    assert m['verified'] is False


def test_completed_evidence_is_not_overwritten_by_later_setup(tmp_path):
    store=Store(tmp_path);rid=roast(store,1);before=store.roast(rid)
    # Same retained screen graph after an operator changes batch/profile settings.
    p=profile();p['name']='Later profile';p['revision']=99
    roast(store,1,p=p,weight=500)
    after=store.roast(rid)
    assert after['profile']==before['profile'] and after['settings']==before['settings']
    assert after['context']==before['context'] and after['analysis']==before['analysis']


def test_one_candidate_per_exact_parent_and_context(tmp_path):
    store=Store(tmp_path);roast(store,1);roast(store,2);candidate=store.candidates()[0]
    roast(store,3);assert len(store.candidates())==1
    changed=copy.deepcopy(candidate['profile']);changed['points'][2][2]-=2
    rid=roast(store,4,p=changed)
    assert 'comparison' not in store.roast(rid)['analysis']
