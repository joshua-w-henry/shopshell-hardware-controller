#pragma once
#include <WebServer.h>
void shopRfBegin();
void shopRfLoop();
void shopRfRoutes(WebServer& server);
void shopRfOtaStart();
void shopRfOtaError();

bool shopRfAvailable();
bool shopRfBusy();
uint32_t shopRfTxId();
const String& shopRfLastDevice();
const String& shopRfLastCommand();
const String& shopRfLastResult();
const String& shopRfLastPackets();
int shopRfMqttSend(const String& device,const String& cmd,const char*& why);
