#include "../main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
int main() {
  Core c;
  uint64_t now = 10000;
  c.temp = 100;
  c.lastRx = now;
  assert(!c.claimNetwork(Source::Web,7,now));
  c.select(Source::ArtisanWS,now);auto epoch=c.controlEpoch;
  c.tick(now+16000);assert(c.owner==Source::ArtisanWS);
  assert(c.claimNetwork(Source::ArtisanWS,7,now+16000));assert(!c.claimNetwork(Source::ArtisanWS,8,now+16000));
  assert(!c.claimNetwork(Source::Web,7,now+16000));c.lastRx=now+16000;
  c.command("OT1;50",Source::ArtisanWS,now+16000);assert(c.heat==50);
  c.disconnectNetwork(Source::ArtisanWS,8,epoch);assert(c.heat==50);
  c.disconnectNetwork(Source::Web,7,epoch);assert(c.heat==50);
  c.disconnectNetwork(Source::ArtisanWS,7,epoch);assert(!c.heat&&c.cooling&&c.owner==Source::Local);
  c.select(Source::ArtisanWS, now + 17000);
  assert(c.claimNetwork(Source::ArtisanWS, 7, now + 17000));
  auto epoch2 = c.controlEpoch;
  c.disconnectNetwork(Source::Web, 7, epoch);
  assert(c.owner == Source::ArtisanWS); // Reused socket / stale epoch cannot
                                        // affect new owner.
  c.command("UNITS;F", Source::ArtisanWS, now + 17000);
  assert(c.fahrenheit[4]);
  c.command("UNITS;C", Source::Web, now + 17000);
  assert(!c.fahrenheit[3]);
  assert(!c.command("MARK;Charge", Source::Ble, now + 17000).empty());
  assert(!c.running);
  c.command("READ", Source::Web,
            now + 30000); // Observers cannot refresh the owner's deadline.
  c.tick(now + 32001);
  assert(c.owner == Source::Local && c.cooling &&
         !c.ownsNetwork(Source::ArtisanWS, 7, epoch2));
  c.stop();
  assert(c.beginUpdate(now + 32001));
  assert(!c.command("OT1;50", Source::Local, now + 32001).empty());
  assert(!c.command("MARK;Charge", Source::Local, now + 32001).empty());
  c.select(Source::Web, now + 32001);
  assert(c.owner == Source::Local);
  assert(!c.claimNetwork(Source::Web, 7, now + 32001));
  c.command("ESTOP", Source::Local, now + 32001);
  assert(c.cooling &&
         !c.updateAllowed(
             now + 32001)); // Physical stop still works, aborts update guard.
  c.endUpdate();
  assert(!c.beginUpdate(now + 32001));
  c.stop();
  c.running = true;
  assert(!c.beginUpdate(now + 32001));
  c.running = false;
  c.armed = true;
  assert(!c.beginUpdate(now + 32001));
  c.armed = false;
  c.fault = true;
  assert(!c.beginUpdate(now + 32001));
  c.fault = false;
  c.panelPresent = true;
  c.panelSeen = now + 32001;
  assert(!c.beginUpdate(now + 32001));
  c.panelPresent = false;
  assert(c.beginUpdate(now + 32001));
  assert(c.updateAllowed(now + 32001));
  c.endUpdate();
  c.select(Source::Web,now+33000);assert(c.owner==Source::Local); // legacy mode aliases shared Standalone
  assert(c.networkSetupAllowed(now+33000));assert(c.beginUpdate(now+33000));c.endUpdate();
  assert(c.beginNetworkSetup(now+33000));assert(!c.claimNetwork(Source::Web,10,now+33000));c.endUpdate();
  c.cooling=true;assert(!c.networkSetupAllowed(now+33000));c.stop();assert(c.networkSetupAllowed(now+33000));
  std::cout<<"PASS: Artisan exclusive lease and timeout, stale socket isolation, web cannot claim or refresh Artisan deadline, units, milestones, OTA/network idle guards, emergency cooling, legacy Web mode aliases shared Standalone\n";
}
