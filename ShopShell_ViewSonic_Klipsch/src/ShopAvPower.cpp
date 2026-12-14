#include "ShopAvPower.h"
#include <string.h>
namespace {
constexpr char POWER[]="stat/s31-06/POWER";
constexpr char STATUS_TOPIC[]="stat/s31-06/STATUS11";
constexpr char LWT[]="tele/s31-06/LWT";
constexpr char QUERY[]="cmnd/s31-06/STATUS";
constexpr uint32_t POLL_MS=5000,STALE_MS=15000,SETTLE_MS=500;
AvPowerPolicy policy;
uint32_t generation=0,queryAt=0,observedAt=0,settleUntil=0;
bool subscribed=false,awaitingSnapshot=false,snapshotValid=false,observed=false;
bool due(uint32_t deadline){return int32_t(millis()-deadline)>=0;}
bool equals(const byte* p,unsigned n,const char* s){return n==strlen(s)&&memcmp(p,s,n)==0;}
void invalidate(){
    policy.unavailable();
    snapshotValid=false;awaitingSnapshot=false;
}
void observe(bool on){
    policy.observe(on);observedAt=millis();observed=true;
}
}
void shopAvPowerBegin(bool cold){policy.begin(cold);}
AvPowerPolicy& shopAvPowerPolicy(){return policy;}
uint32_t shopAvPowerAgeMs(){return observed?millis()-observedAt:UINT32_MAX;}
bool shopAvPowerReceive(const char* topic,const byte* p,unsigned n){
    if(strcmp(topic,POWER)&&strcmp(topic,STATUS_TOPIC)&&strcmp(topic,LWT))return false;
    if(!subscribed)return true;
    if(!strcmp(topic,LWT)){
        if(equals(p,n,"Offline")){invalidate();queryAt=millis();}
        else if(equals(p,n,"Online")&&!snapshotValid)queryAt=millis();
        return true;
    }
    if(!strcmp(topic,STATUS_TOPIC)){
        if(!awaitingSnapshot)return true;
        // Filter the large Tasmota reply, preserving only the relay field.
        StaticJsonDocument<96> filter;
        filter["StatusSTS"]["POWER"]=true;
        StaticJsonDocument<160> doc;
        if(deserializeJson(doc,p,n,DeserializationOption::Filter(filter)))return true;
        const char* v=doc["StatusSTS"]["POWER"]|"";
        if(strcmp(v,"ON")&&strcmp(v,"OFF"))return true;
        awaitingSnapshot=false;snapshotValid=true;observe(!strcmp(v,"ON"));
        return true;
    }
    // The observed S31 POWER and STATUS11 topics are non-retained. Ignore
    // POWER events until a fresh solicited snapshot establishes this session.
    if(snapshotValid){
        if(equals(p,n,"ON"))observe(true);
        else if(equals(p,n,"OFF"))observe(false);
    }
    return true;
}
void shopAvPowerLoop(WayneEsp32Telemetry& t){
    if(!t.connected()){
        if(subscribed||snapshotValid){invalidate();subscribed=false;}
        return;
    }
    if(generation!=t.connectionGeneration()){
        generation=t.connectionGeneration();subscribed=false;invalidate();
        queryAt=millis();
    }
    if(!subscribed){
        if(!due(queryAt))return;
        queryAt=millis()+2000;
        auto& m=t.mqttClient();
        if(!m.subscribe(POWER,0)||!m.subscribe(STATUS_TOPIC,0)||!m.subscribe(LWT,0))return;
        subscribed=true;settleUntil=millis()+SETTLE_MS;queryAt=settleUntil;
        return;
    }
    if(snapshotValid&&shopAvPowerAgeMs()>STALE_MS)invalidate();
    if(due(settleUntil)&&due(queryAt)){
        // STATUS 11 is read-only, not a relay command. Never publish POWER ON/OFF.
        awaitingSnapshot=t.mqttClient().publish(QUERY,"11",false);
        queryAt=millis()+(awaitingSnapshot?POLL_MS:2000);
    }
}