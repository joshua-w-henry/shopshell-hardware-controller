#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace UU2022 {
// Measured on UU2022-15T4 remote, 2026-12-13. Bit convention: low/high.
constexpr float frequencyMHz=433.92f;
constexpr uint16_t shortUs=337, longUs=675, gapUs=9321;
constexpr unsigned bits=32, repeats=6, pulsesPerFrame=66;
struct Command {const char* name; uint8_t code;};
constexpr Command commands[]={
 {"power",0x13},{"speed_1",0x04},{"speed_2",0x01},{"speed_3",0xA5},
 {"speed_4",0x10},{"speed_5",0x40},{"speed_6",0xF2},{"breeze",0x9F},
 {"sleep",0xA0},{"reverse",0x0A},{"timer_off",0x5A},
 {"timer_1h",0x08},{"timer_4h",0x80},{"timer_8h",0x20}
};
inline const Command* byName(const char* n){for(const auto& c:commands)if(!strcmp(n,c.name))return &c;return nullptr;}
inline const Command* byCode(uint8_t code){for(const auto& c:commands)if(c.code==code)return &c;return nullptr;}
constexpr uint32_t packet(uint32_t identifier,uint8_t command){return (uint32_t(command)<<24)|(identifier&0xFFFFFFu);}
struct Pulse {uint16_t us; bool high;};
inline size_t encode(uint32_t value,Pulse (&out)[pulsesPerFrame]){
 size_t n=0; out[n++]={shortUs,true};
 for(int bit=31;bit>=0;--bit){const bool one=(value>>bit)&1u;out[n++]={one?shortUs:longUs,false};out[n++]={one?longUs:shortUs,true};}
 out[n++]={gapUs,false}; return n;
}
static_assert(packet(0xFFA562,0x04)==0x04FFA562,"packet format");
static_assert(packet(0xFFA562,0x20)==0x20FFA562,"packet format");
}

