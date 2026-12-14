#include "ShopRfMqtt.h"
#include "ShopRf.h"
#include "ShopAvPower.h"
#include "ControllerConfig.h"
#include "uu2022.h"
#include "wayne_fan32.h"
#include <esp_system.h>

namespace {
WayneEsp32Telemetry* owner=nullptr;
String base,session,availability;
uint32_t generation=0,lastTx=0,nextAttempt=0;
size_t discoveryIndex=0;
bool subscribed=false,availabilityKnown=false,available=false;
constexpr size_t nShop=sizeof(UU2022::commands)/sizeof(UU2022::commands[0]);
constexpr size_t nLight=sizeof(WayneFan32::shopActions)/sizeof(WayneFan32::shopActions[0]);
constexpr size_t total=nShop+nLight;
static_assert(nShop==14 && nLight==15,"all captured commands required");
const char* key(bool light){return light?"shop_light":"shop";}
const char* model(bool light){return light?"Fan32 31B9":"UU2022 FFA562";}
String label(const char* name){
  String s(name);bool upper=true;
  for(unsigned i=0;i<s.length();++i){if(s[i]=='_'){s[i]=' ';upper=true;}else if(upper){s[i]=toupper(s[i]);upper=false;}}
  return s;
}
bool sendJson(const String& topic,JsonDocument& d,bool retain){
  char payload[1200];if(d.overflowed()||measureJson(d)>=sizeof(payload))return false;
  size_t n=serializeJson(d,payload,sizeof(payload));
  return owner->mqttClient().publish(topic.c_str(),reinterpret_cast<const uint8_t*>(payload),n,retain);
}
String commandTopic(bool light,const char* name){return session+"/"+key(light)+"/"+name;}
void report(const String& device,const String& cmd,const char* result,uint32_t id,const String& packets=""){
  if(!owner||!owner->connected())return;
  StaticJsonDocument<512> d;
  d["command"]=cmd;d["result"]=result;d["tx_id"]=id;d["packets"]=packets;d["fan_feedback"]=false;
  sendJson(base+"/"+device+"/result",d,false);
}
void receive(char* topic,byte* payload,unsigned int length){
  if(shopAvPowerReceive(topic,payload,length))return;
  // PubSubClient has no retained-message flag in callback. Fresh random session
  // topics are subscribed only after each clean MQTT reconnect, so stale retained
  // commands on previous sessions cannot be replayed. HA retain=false.
  if(length!=5||memcmp(payload,"PRESS",5)!=0)return;
  String t(topic),prefix=session+"/";
  if(!subscribed||!t.startsWith(prefix))return;
  String tail=t.substring(prefix.length());int slash=tail.indexOf('/');
  if(slash<1)return;
  String device=tail.substring(0,slash),cmd=tail.substring(slash+1);
  if(device!="shop"&&device!="shop_light")return;
  if(cmd.indexOf('/')>=0||!cmd.length())return;
  const char* why=nullptr;int code=shopRfMqttSend(device,cmd,why);
  if(code==202)report(device,cmd,"accepted",shopRfTxId(),shopRfLastPackets());
  else report(device,cmd,why,shopRfTxId());
}
bool discover(size_t i){
  bool light=i>=nShop;
  const char* cmd=light?WayneFan32::shop.actions[i-nShop].name:UU2022::commands[i].name;
  String id=owner->deviceId()+"_"+key(light);
  String uid=id+"_"+cmd;
  StaticJsonDocument<1400> d;
  d["name"]=label(cmd);d["unique_id"]=uid;
  d["command_topic"]=commandTopic(light,cmd);
  d["payload_press"]="PRESS";d["retain"]=false;d["qos"]=0;
  d["icon"]=String(cmd).startsWith("light")?"mdi:lightbulb":"mdi:fan";
  d["availability_mode"]="all";
  JsonArray av=d.createNestedArray("availability");
  av.createNestedObject()["topic"]=owner->availabilityTopic();
  av.createNestedObject()["topic"]=availability;
  auto dev=d.createNestedObject("device");
  dev.createNestedArray("identifiers").add(id);
  dev["name"]=light?"Shop Big Ass Fan with Light":"Shop Big Ass Fan";
  dev["manufacturer"]="Big Ass Fans";dev["model"]=model(light);
  dev["via_device"]=owner->deviceId();dev["sw_version"]=FIRMWARE_ID;
  return sendJson("homeassistant/button/"+uid+"/config",d,true);
}
}
void shopRfMqttLoop(WayneEsp32Telemetry& telemetry){
  if(!telemetry.connected()){subscribed=false;availabilityKnown=false;return;}
  owner=&telemetry;
  uint32_t now=millis();
  if(generation!=telemetry.connectionGeneration()){
    generation=telemetry.connectionGeneration();
    base=telemetry.stateTopic();base.remove(base.lastIndexOf('/'));base+="/rf";
    char token[20];snprintf(token,sizeof(token),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
    session=base+"/command/"+token;
    availability=base+"/availability";
    telemetry.mqttClient().setCallback(receive);
    subscribed=false;discoveryIndex=0;availabilityKnown=false;nextAttempt=now;
    lastTx=shopRfTxId();
  }
  if(!subscribed){
    if(int32_t(now-nextAttempt)<0)return;
    nextAttempt=now+2000;
    subscribed=telemetry.mqttClient().subscribe((session+"/+/+").c_str(),0);
    if(!subscribed)return;
  }
  bool a=shopRfAvailable();
  if(!availabilityKnown||a!=available){
    if(telemetry.mqttClient().publish(availability.c_str(),a?"online":"offline",true)){
      availabilityKnown=true;available=a;
    }
  }
  if(discoveryIndex<total&&int32_t(now-nextAttempt)>=0){
    if(discover(discoveryIndex)){++discoveryIndex;nextAttempt=now+30;}
    else nextAttempt=now+2000;
  }
  if(!shopRfBusy()&&lastTx!=shopRfTxId()){
    lastTx=shopRfTxId();
    report(shopRfLastDevice(),shopRfLastCommand(),shopRfLastResult().c_str(),lastTx,shopRfLastPackets());
  }
}
