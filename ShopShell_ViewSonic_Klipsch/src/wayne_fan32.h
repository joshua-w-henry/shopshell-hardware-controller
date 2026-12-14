#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
// Receive-derived protocol family. Physical TX not verified.
namespace WayneFan32 {
constexpr float frequencyMHz=433.92f;
constexpr unsigned pulsesPerFrame=66;
struct Code { uint8_t command; bool modifier; };
struct Action { const char* name; Code first; Code second; uint8_t count; };
struct Timing { uint16_t shortUs,longUs,gapUs; };
struct Profile { uint16_t remote; Timing timing; const Action* actions; size_t count; };
// Single MLSK17L action map, instantiated with the device's upper command nibble.
template<uint8_t Prefix> struct MLSK17L {
 static_assert((Prefix&0x0Fu)==0,"prefix must occupy the upper nibble");
 static constexpr Action actions[]={
  {"speed_1",{uint8_t(Prefix|0x8),0},{0,0},1},
  {"speed_2",{uint8_t(Prefix|0x9),0},{0,0},1},
  {"speed_3",{uint8_t(Prefix|0xE),0},{0,0},1},
  {"speed_4",{uint8_t(Prefix|0x5),0},{0,0},1},
  {"speed_5",{uint8_t(Prefix|0x7),1},{0,0},1},
  {"speed_6",{uint8_t(Prefix|0x6),0},{0,0},1},
  {"fan_power",{uint8_t(Prefix|0x1),0},{0,0},1},
  {"master_power",{uint8_t(Prefix|0x2),0},{0,0},1},
  {"light_toggle",{uint8_t(Prefix|0x3),0},{0,0},1},
  {"brightness_up",{uint8_t(Prefix|0x4),0},{0,0},1},
  {"brightness_down",{uint8_t(Prefix|0x8),1},{0,0},1},
  {"cct",{uint8_t(Prefix|0xC),1},{0,0},1},
  {"breeze",{uint8_t(Prefix|0xA),1},{0,0},1},
  {"reverse",{uint8_t(Prefix|0x4),1},{0,0},1},
  {"timer_2h",{uint8_t(Prefix|0x6),1},{0,0},1},
  {"timer_4h",{uint8_t(Prefix|0x7),0},{0,0},1},
  {"timer_8h",{uint8_t(Prefix|0x9),1},{0,0},1}
 };
};
template<uint8_t Prefix> constexpr Action MLSK17L<Prefix>::actions[];
template<uint8_t Prefix> constexpr Profile mlsk17l(uint16_t remote,Timing timing){
 return {remote,timing,MLSK17L<Prefix>::actions,sizeof(MLSK17L<Prefix>::actions)/sizeof(Action)};
}
static constexpr auto& diningActions=MLSK17L<0x50>::actions;
static constexpr auto& playroomActions=MLSK17L<0x60>::actions;

constexpr Action shopActions[]={
 {"speed_1",{8,0},{0,0},1},
 {"speed_2",{9,0},{0,0},1},
 {"speed_3",{14,0},{0,0},1},
 {"speed_4",{5,0},{0,0},1},
 {"speed_5",{7,1},{0,0},1},
 {"speed_6",{6,0},{0,0},1},
 {"fan_off",{11,0},{0,0},1},
 {"all_off",{3,0},{0,0},1},
 {"light_toggle",{4,0},{0,0},1},
 {"forward",{2,0},{0,0},1},
 {"reverse",{8,1},{0,0},1},
 {"breeze",{10,1},{0,0},1},
 {"timer_1h",{1,0},{0,0},1},
 {"timer_2h",{4,1},{0,0},1},
 {"timer_4h",{12,1},{15,1},2}
};
constexpr Profile dining=mlsk17l<0x50>(0x562F,{257,752,7998});
constexpr Profile playroom=mlsk17l<0x60>(0x2624,{256,751,7967});
constexpr Profile shop={0x31B9,{260,752,8172},shopActions,sizeof(shopActions)/sizeof(Action)};
constexpr uint8_t seqNibble(Code c,uint8_t counter){return (c.modifier?8u:0u)|(counter&7u);}
constexpr uint8_t fold(uint32_t v){return v?uint8_t((v&15u)^fold(v>>4)):0u;}
constexpr uint8_t checksum(uint16_t remote,Code c,uint8_t counter){
 return (fold(remote)^fold(c.command)^seqNibble(c,counter)^0xAu)&15u;
}
constexpr uint32_t packet(uint16_t remote,Code c,uint8_t counter){
 return (uint32_t(remote)<<16)|(uint32_t(c.command)<<8)|(uint32_t(seqNibble(c,counter))<<4)|checksum(remote,c,counter);
}
constexpr uint8_t nextCounter(uint8_t n){return (n+1u)&7u;}
inline const Action* byName(const Profile& profile,const char* name){
 for(size_t i=0;i<profile.count;i++) if(!strcmp(profile.actions[i].name,name))return &profile.actions[i];
 return nullptr;
}
struct Decoded {uint16_t remote;Code code;uint8_t counter;};
inline bool decode(uint32_t v,Decoded& out){
 out.remote=uint16_t(v>>16);out.code={uint8_t(v>>8),(v&0x80u)!=0};out.counter=(v>>4)&7u;
 return (v&15u)==checksum(out.remote,out.code,out.counter);
}
struct Pulse {uint16_t us;bool high;};
inline size_t encode(uint32_t v,const Timing& t,Pulse (&out)[pulsesPerFrame]){
 size_t n=0;for(int bit=31;bit>=0;--bit){bool one=(v>>bit)&1u;out[n++]={one?t.longUs:t.shortUs,true};out[n++]={one?t.shortUs:t.longUs,false};}
 out[n++]={t.shortUs,true};out[n++]={t.gapUs,false};return n;
}
static_assert(packet(dining.remote,{0x58,0},2)==0x562F582Bu,"dining speed 1");
static_assert(packet(dining.remote,{0x58,1},5)==0x562F58D4u,"dining dim down");
static_assert(packet(shop.remote,{0x0C,1},2)==0x31B90CACu,"shop timer first");
static_assert(packet(shop.remote,{0x0F,1},3)==0x31B90FBEu,"shop timer second");
static_assert(nextCounter(7)==0,"rollover");
}
