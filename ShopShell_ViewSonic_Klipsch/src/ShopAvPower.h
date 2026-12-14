#pragma once
#include <WayneEsp32Telemetry.h>
#include "AvPowerPolicy.h"
void shopAvPowerBegin(bool cold);
void shopAvPowerLoop(WayneEsp32Telemetry& telemetry);
bool shopAvPowerReceive(const char* topic,const byte* payload,unsigned length);
AvPowerPolicy& shopAvPowerPolicy();
uint32_t shopAvPowerAgeMs();