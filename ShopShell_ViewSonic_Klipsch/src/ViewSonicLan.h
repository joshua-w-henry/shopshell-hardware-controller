#pragma once

#include <Arduino.h>
#include <WiFi.h>

class ViewSonicLanControl
{
public:
    ViewSonicLanControl(IPAddress address, uint16_t port = 5000, uint32_t timeoutMs = 900);

    bool setStandby();
    bool setPowerOn();
    bool getPower(bool &on, String &rawValue);
    bool setMute(bool muted);
    bool setDisplayPort();
    bool setHdmi1();
    bool getInput(String &source, bool &signalDetected, String &rawValue);

    bool lastOk() const { return _lastOk; }
    const String &lastCommand() const { return _lastCommand; }
    const String &lastReply() const { return _lastReply; }
    uint32_t lastAttemptMs() const { return _lastAttemptMs; }
    uint32_t lastConnectMs() const { return _lastConnectMs; }
    uint32_t lastWriteMs() const { return _lastWriteMs; }
    uint32_t lastReadMs() const { return _lastReadMs; }
    uint32_t lastTotalMs() const { return _lastTotalMs; }
    const char *lastResult() const { return _lastResult; }

private:
    bool sendSetCommand(
        const char *command,
        bool acceptSuccessfulWriteWithoutReply = false);
    bool sendGetCommand(
        const char *command,
        char expectedCommandCode,
        String &value);

    IPAddress _address;
    uint16_t _port;
    uint32_t _timeoutMs;
    bool _lastOk = false;
    String _lastCommand = "none";
    String _lastReply = "none";
    uint32_t _lastAttemptMs = 0;
    uint32_t _lastConnectMs = 0, _lastWriteMs = 0, _lastReadMs = 0, _lastTotalMs = 0;
    const char *_lastResult = "not_tested";
    bool transact(const char *command, char expectedCommandCode,
                  String &value, bool acceptSuccessfulWriteWithoutReply);
};
