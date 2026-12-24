import pytest
from cubean_roast_mcp.bridge import BridgeError
from test_learning import profile

@pytest.mark.asyncio
async def test_old_firmware_blocks_assist_without_writes(bridge,controller):
    state=await bridge.status()
    with pytest.raises(BridgeError,match='0.9.0'):await bridge.assist_adjust('profileStage',{'profile':profile()},state['state_key'])
    assert not controller.writes

@pytest.mark.asyncio
async def test_assist_validation_ticket_and_no_retry(bridge,controller):
    controller.state['assist']={'schema':1};controller.state['bootId']='new-boot'
    state=await bridge.status();bad=profile();bad['heatLimit']=5
    with pytest.raises(BridgeError):await bridge.assist_adjust('profileStage',{'profile':bad},state['state_key'])
    assert not controller.writes
    controller.state['controlRevision']+=1
    with pytest.raises(BridgeError):await bridge.assist_adjust('profileStage',{'profile':profile()},state['state_key'])
    assert not controller.writes
    state=await bridge.status();controller.lose_ack=True
    with pytest.raises(BridgeError) as exc:await bridge.assist_adjust('profileStage',{'profile':profile()},state['state_key'])
    assert exc.value.outcome=='unknown';assert len(controller.writes)==1
    with pytest.raises(BridgeError):await bridge.assist_adjust('profileStage',{'profile':profile()},state['state_key'])
    assert len(controller.writes)==1

@pytest.mark.asyncio
async def test_observe_old_firmware_is_read_only(bridge,controller):
    data=await bridge.observe();assert data['state']['running'];assert not controller.writes

@pytest.mark.asyncio
async def test_reboot_discards_ticket_and_old_graph(bridge,controller):
    controller.state['bootId']='boot1';state=await bridge.status()
    controller.state['bootId']='boot2';controller.samples=[[1,90,0,0,30]]
    await bridge.status();assert bridge._history==[[1,90,0,0,30]]
    with pytest.raises(BridgeError):await bridge.adjust('setHeat',40,state['state_key'])
    assert not controller.writes
