#pragma once
#include <WebServer.h>
void shopRfBegin();
void shopRfLoop();
void shopRfRoutes(WebServer& server);
void shopRfOtaStart();
void shopRfOtaError();
