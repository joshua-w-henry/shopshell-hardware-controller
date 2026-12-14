#include "ShopRf.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <driver/rmt.h>
#include "uu2022.h"
#include "wayne_fan32.h"
#include "ShopRfPage.h"

namespace {
constexpr int RF_SCK=18, RF_MISO=19, RF_MOSI=23, CS=22, DATA=4, GDO2=34;
constexpr rmt_channel_t CH=RMT_CHANNEL_4;
constexpr unsigned MAX_ITEMS=660;
rmt_item32_t wave[MAX_ITEMS];
size_t used=0;
bool ready=false,busy=false,installed=false,updating=false,sleepCommanded=false;
uint8_t counter=4,version=0xff;
uint32_t started=0, serialId=0;
String lastDevice,lastCommand,lastPackets,lastResult="not_sent";
unsigned lastRepeats=0;
int lastPower=0;
WebServer* web=nullptr;

// Bounded SPI presence check before using the bench-proven driver.
bool probe() {
  sleepCommanded=false;
  SPI.begin(RF_SCK,RF_MISO,RF_MOSI,CS);
  SPI.beginTransaction(SPISettings(1000000,MSBFIRST,SPI_MODE0));
  digitalWrite(CS,LOW);
  uint32_t t=micros();
  while(digitalRead(RF_MISO) && uint32_t(micros()-t)<5000) delayMicroseconds(2);
  bool ok=!digitalRead(RF_MISO);
  if(ok){SPI.transfer(0xF1);version=SPI.transfer(0);}
  digitalWrite(CS,HIGH);SPI.endTransaction();SPI.end();
  return ok && version!=0 && version!=0xff && !shopCc1101Faulted();
}
void sleepRadio() {
  ELECHOUSE_cc1101.goSleep();
  sleepCommanded=!shopCc1101Faulted();
  if(!sleepCommanded)ready=false;
}
void configure() {
  ELECHOUSE_cc1101.setSidle();
  ELECHOUSE_cc1101.setCCMode(0);
  ELECHOUSE_cc1101.setModulation(2);
  ELECHOUSE_cc1101.setMHZ(433.92f);
  ELECHOUSE_cc1101.setRxBW(270.0);
  ELECHOUSE_cc1101.setDRate(5.0);
  ELECHOUSE_cc1101.setSyncMode(0);
  pinMode(DATA,INPUT_PULLDOWN);sleepRadio();
}
template<typename P> bool append(const P* p,size_t n,unsigned reps) {
  if(n%2 || used+(n/2)*reps>MAX_ITEMS)return false;
  for(unsigned r=0;r<reps;++r)for(size_t i=0;i<n;i+=2){
    auto& a=wave[used++];
    a.level0=p[i].high;a.duration0=p[i].us;
    a.level1=p[i+1].high;a.duration1=p[i+1].us;
  }
  return true;
}
void finish(bool ok) {
  const bool responsive=probe();
  if(responsive)ELECHOUSE_cc1101.setSidle();
  if(installed){rmt_tx_stop(CH);rmt_driver_uninstall(CH);installed=false;}
  pinMode(DATA,INPUT_PULLDOWN);
  if(responsive&&!shopCc1101Faulted())sleepRadio();
  else {ready=false;ok=false;}
  busy=false;
  lastResult=ok&&ready&&sleepCommanded?"sent_unverified":"tx_error";
}
void respond(int status,JsonDocument& doc) {
  String body;serializeJson(doc,body);web->sendHeader("Cache-Control","no-store");
  web->send(status,"application/json",body);
}
void error(int status,const char* msg) {
  StaticJsonDocument<256> d;d["ok"]=false;d["error"]=msg;respond(status,d);
}
void status() {
  StaticJsonDocument<768> d;
  d["ok"]=true;d["radio_ready"]=ready;d["busy"]=busy;d["updating"]=updating;
  d["radio_mode"]="tx_on_demand";d["radio_sleep_commanded"]=sleepCommanded;d["version_register"]=version;d["frequency_mhz"]=433.92;d["counter"]=counter;
  d["tx_id"]=serialId;d["last_device"]=lastDevice;d["last_command"]=lastCommand;
  d["packets"]=lastPackets;d["repeats"]=lastRepeats;d["power_dbm"]=lastPower;
  d["result"]=lastResult;d["fan_feedback"]=false;
  respond(200,d);
}
bool integer(const String& s,int& out) {
  if(!s.length())return false;
  char* end=nullptr;long v=strtol(s.c_str(),&end,10);
  if(*end || v < -100 || v > 100)return false;
  out=int(v);return true;
}
int startCommand(const String& device,const String& cmd,int reps,int power,int seq,const char*& why){
  auto fail=[&](int code,const char* text){why=text;return code;};
  if(!ready || busy || updating)return fail(409,"radio unavailable or busy");
  if(reps<1||reps>10||!(power==-20||power==-15||power==-10||power==0)){return fail(400,"repeats 1..10; power -20,-15,-10,0");}
  used=0;uint32_t values[2]={};unsigned n=1;
  if(device=="shop_light"){
    const auto* a=WayneFan32::byName(WayneFan32::shop,cmd.c_str());
    if(!a){return fail(400,"unknown command");}
    n=a->count;
    for(unsigned j=0;j<n;j++){
      values[j]=WayneFan32::packet(WayneFan32::shop.remote,j?a->second:a->first,seq);
      WayneFan32::Pulse pulses[WayneFan32::pulsesPerFrame];
      auto count=WayneFan32::encode(values[j],WayneFan32::shop.timing,pulses);
      if(!append(pulses,count,reps)){return fail(500,"waveform capacity");}
      seq=WayneFan32::nextCounter(seq);
    }
  } else if(device=="shop"){
    const auto* c=UU2022::byName(cmd.c_str());
    if(!c){return fail(400,"unknown command");}
    values[0]=UU2022::packet(0xFFA562,c->code);
    UU2022::Pulse pulses[UU2022::pulsesPerFrame];
    auto count=UU2022::encode(values[0],pulses);
    if(!append(pulses,count,reps)){return fail(500,"waveform capacity");}
  } else {return fail(400,"unknown fan");}
  if(!probe()){ready=false;return fail(503,"CC1101 SPI probe failed");}
  lastDevice=device;lastCommand=cmd;lastPackets="";
  for(unsigned j=0;j<n;j++){char hex[12];snprintf(hex,sizeof(hex),"%08lX",(unsigned long)values[j]);if(j)lastPackets+=",";lastPackets+=hex;}
  ++serialId;lastRepeats=reps;lastPower=power;lastResult="starting";
  ELECHOUSE_cc1101.setSidle();ELECHOUSE_cc1101.setPA(power);
  if(shopCc1101Faulted()){finish(false);return fail(503,"CC1101 SPI fault");}
  pinMode(DATA,INPUT_PULLDOWN);
  rmt_config_t cfg=RMT_DEFAULT_CONFIG_TX((gpio_num_t)DATA,CH);
  cfg.clk_div=80;cfg.mem_block_num=4;
  cfg.tx_config.idle_output_en=true;cfg.tx_config.idle_level=RMT_IDLE_LEVEL_LOW;
  esp_err_t r=rmt_config(&cfg);
  if(r==ESP_OK){r=rmt_driver_install(CH,0,0);installed=r==ESP_OK;}
  if(r!=ESP_OK){finish(false);return fail(500,"RF RMT initialization failed");}
  ELECHOUSE_cc1101.SetTx();delay(2);
  if(shopCc1101Faulted()){finish(false);return fail(503,"CC1101 TX SPI fault");}
  r=rmt_write_items(CH,wave,used,false);
  if(r!=ESP_OK){finish(false);return fail(500,"RF RMT write failed");}
  if(device=="shop_light")counter=seq;
  busy=true;started=millis();lastResult="transmitting";
  Serial.printf("Shop RF TX id=%lu %s %s %s repeats=%u power=%d\n",(unsigned long)serialId,device.c_str(),cmd.c_str(),lastPackets.c_str(),reps,power);
  why="accepted";return 202;
}
void sendCommand() {
  // Explicit POST only, custom header prevents simple cross-origin form posts.
  if(web->header("X-Wayne-RF")!="1"){error(403,"explicit RF header required");return;}
  if(!ready || busy || updating){error(409,"radio unavailable or busy");return;}
  String device=web->arg("device"),cmd=web->arg("cmd");
  int reps=8,power=0,seq=counter;
  if(web->hasArg("repeats") && !integer(web->arg("repeats"),reps)){error(400,"invalid repetitions");return;}
  if(web->hasArg("power") && !integer(web->arg("power"),power)){error(400,"invalid power");return;}
  if(web->hasArg("counter") && (!integer(web->arg("counter"),seq)||seq<0||seq>7)){error(400,"invalid counter");return;}
  const char* why=nullptr;int code=startCommand(device,cmd,reps,power,seq,why);
  if(code!=202){error(code,why);return;}
  StaticJsonDocument<384> d;d["ok"]=true;d["tx_id"]=serialId;d["packets"]=lastPackets;d["result"]=lastResult;respond(202,d);
}
void catalog(){
  StaticJsonDocument<2048> d;
  auto a=d.createNestedArray("shop");for(auto& c:UU2022::commands)a.add(c.name);
  auto b=d.createNestedArray("shop_light");for(size_t i=0;i<WayneFan32::shop.count;i++)b.add(WayneFan32::shop.actions[i].name);
  respond(200,d);
}
}
void shopRfBegin(){
  pinMode(DATA,INPUT_PULLDOWN);pinMode(GDO2,INPUT);pinMode(CS,OUTPUT);digitalWrite(CS,HIGH);
  SPI.begin(RF_SCK,RF_MISO,RF_MOSI,CS);
  if(probe()){
    ELECHOUSE_cc1101.setSpiPin(RF_SCK,RF_MISO,RF_MOSI,CS);ELECHOUSE_cc1101.setGDO0(DATA);
    ELECHOUSE_cc1101.Init();ready=ELECHOUSE_cc1101.getCC1101();
    if(ready)configure();
    if(shopCc1101Faulted())ready=false;
  }
  Serial.printf("Shop RF CC1101 %s version=0x%02X\n",ready?"ready":"unavailable",version);
}
void shopRfLoop(){
  if(!busy)return;
  if(rmt_wait_tx_done(CH,0)==ESP_OK)finish(true);
  else if(millis()-started>1500)finish(false);
}
void shopRfRoutes(WebServer& server){
  web=&server;static const char* headers[]={"X-Wayne-RF"};server.collectHeaders(headers,1);
  server.on("/rf/console",HTTP_GET,[](){web->send_P(200,"text/html",SHOP_RF_PAGE);});
  server.on("/rf/status",HTTP_GET,status);
  server.on("/rf/commands",HTTP_GET,catalog);
  server.on("/rf/send",HTTP_POST,sendCommand);
}
void shopRfOtaStart(){updating=true;if(busy)finish(false);else if(ready&&!sleepCommanded){if(probe())sleepRadio();else ready=false;}}
void shopRfOtaError(){updating=false;if(ready&&!sleepCommanded){if(probe())sleepRadio();else ready=false;}}

bool shopRfAvailable(){return ready&&!updating;}
bool shopRfBusy(){return busy;}
uint32_t shopRfTxId(){return serialId;}
const String& shopRfLastDevice(){return lastDevice;}
const String& shopRfLastCommand(){return lastCommand;}
const String& shopRfLastResult(){return lastResult;}
const String& shopRfLastPackets(){return lastPackets;}
int shopRfMqttSend(const String& device,const String& cmd,const char*& why){return startCommand(device,cmd,8,0,counter,why);}
