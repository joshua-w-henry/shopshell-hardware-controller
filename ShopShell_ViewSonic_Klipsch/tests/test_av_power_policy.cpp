#include "../src/AvPowerPolicy.h"
#include <assert.h>
#include <string.h>
int main(){
    AvPowerPolicy p;p.begin(false);
    p.observe(true);assert(!p.takeRequest());assert(p.cycleNumber()==0);
    p.unavailable();p.observe(true);assert(!p.takeRequest());
    p.observe(false);assert(p.state()==AvPowerPolicy::State::Off);
    p.observe(true);assert(p.hasRequest());assert(p.takeRequest());
    assert(!p.takeRequest());assert(p.cycleNumber()==1);
    p.observe(true);assert(!p.takeRequest());
    p.unavailable();p.observe(true);assert(!p.takeRequest());
    p.observe(false);p.unavailable();p.observe(true);
    assert(p.takeRequest());assert(p.cycleNumber()==2);
    p.observe(false);p.observe(true);p.observe(false);assert(!p.takeRequest());
    AvPowerPolicy c;c.begin(true);c.observe(true);assert(c.takeRequest());
    assert(!strcmp(c.requestReason(),"cold_controller_boot"));
    c.observe(true);assert(!c.takeRequest());
    AvPowerPolicy b;b.begin(true);b.observe(false);assert(!b.takeRequest());
    b.observe(true);assert(b.takeRequest());assert(!strcmp(b.requestReason(),"s31_power_restored"));
}