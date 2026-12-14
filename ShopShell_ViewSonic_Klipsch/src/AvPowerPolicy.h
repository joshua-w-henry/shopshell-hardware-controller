#pragma once
#include <stdint.h>

// A confirmed OFF->ON is evidence of a new switched equipment power cycle.
// Loss of telemetry alone is not evidence. Retain the last observed relay
// state across MQTT reconnects; a soft controller restart must not ramp gain.
class AvPowerPolicy {
public:
    enum class State : uint8_t { Unknown, Off, On };
    void begin(bool cold) { coldEligible=cold; }
    void unavailable() { current=State::Unknown; }
    void observe(bool on) {
        const State next=on?State::On:State::Off;
        if(next==State::Off) {
            pending=false;
            coldEligible=false;
        } else if(last==State::Off || (last==State::Unknown && coldEligible)) {
            ++cycle;
            pending=true;
            reason=last==State::Off?"s31_power_restored":"cold_controller_boot";
        }
        last=current=next;
        coldEligible=false;
    }
    bool takeRequest() {
        if(!pending || current!=State::On)return false;
        pending=false;
        return true;
    }
    bool hasRequest()const{return pending;}
    State state()const{return current;}
    State lastConfirmed()const{return last;}
    uint32_t cycleNumber()const{return cycle;}
    const char* requestReason()const{return reason;}
    const char* stateName()const{
        return current==State::On?"on":current==State::Off?"off":"unknown";
    }
private:
    State current=State::Unknown,last=State::Unknown;
    bool coldEligible=false,pending=false;
    uint32_t cycle=0;
    const char* reason="none";
};