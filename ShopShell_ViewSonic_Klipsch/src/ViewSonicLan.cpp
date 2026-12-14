#include "ViewSonicLan.h"
#include <lwip/sockets.h>
#include <errno.h>

ViewSonicLanControl::ViewSonicLanControl(
    IPAddress address,
    uint16_t port,
    uint32_t timeoutMs)
    : _address(address),
      _port(port),
      _timeoutMs(timeoutMs)
{
}

bool ViewSonicLanControl::setStandby()
{
    // IFP70 Set Power: s ! 000 = standby.
    //
    // On the IFP6570, accepting standby starts the Android shutdown countdown
    // and the LAN-control service may disappear before it returns 401+<CR>.
    // A successful TCP connection plus a complete command write is therefore
    // sufficient for standby only. Explicit negative replies still fail.
    return sendSetCommand("801s!000\r", true);
}

bool ViewSonicLanControl::setPowerOn()
{
    // IFP70 Set Power: s ! 001 = on
        // Sleep-mode wake was physically verified with a full write and no reply.
    // Report sent_no_ack, not confirmed panel state. Do not retry.
    return sendSetCommand("801s!001\r", true);
}

bool ViewSonicLanControl::getPower(bool &on, String &rawValue)
{
    // Report protocol system power, not physical backlight state.
    if (!sendGetCommand("801gl000\r", 'l', rawValue)) return false;
    if (rawValue!="000" && rawValue!="001") return false;
    on=rawValue=="001";
    return true;
}

bool ViewSonicLanControl::setMute(bool muted)
{
    // IFP70 Set Mute: s 6 001 = mute, 000 = unmute
    return sendSetCommand(muted ? "801s6001\r" : "801s6000\r");
}

bool ViewSonicLanControl::setDisplayPort()
{
    // IFP70 Set Input Select: s " 009 = DisplayPort.
    return sendSetCommand("801s\"009\r");
}

bool ViewSonicLanControl::setHdmi1()
{
    // IFP70 Set Input Select: s " 004 = HDMI1.
    return sendSetCommand("801s\"004\r");
}

bool ViewSonicLanControl::getInput(
    String &source,
    bool &signalDetected,
    String &rawValue)
{
    // IFP70 Get Input Select: g j 000.
    //
    // Reply value's first digit is signal detection and the final two digits
    // identify the selected source. Examples:
    //   109 = signal present on DisplayPort
    //   009 = DisplayPort selected, no signal
    //   104 = signal present on HDMI1
    String value;
    if (!sendGetCommand("801gj000\r", 'j', value))
        return false;

    rawValue = value;
    signalDetected = value.length() == 3 && value[0] == '1';

    const String sourceCode =
        value.length() == 3
            ? value.substring(1)
            : String();

    if (sourceCode == "09")
        source = "dp";
    else if (sourceCode == "04")
        source = "hdmi1";
    else if (sourceCode == "14")
        source = "hdmi2";
    else if (sourceCode == "24")
        source = "hdmi3";
    else if (sourceCode == "34")
        source = "hdmi4";
    else if (sourceCode == "0A")
        source = "android";
    else
        source = "other";

    return true;
}

namespace {
constexpr uint32_t CONNECT_MS = 1000;
constexpr uint32_t WRITE_MS = 250;
constexpr size_t MAX_REPLY_BYTES = 64;
}

bool ViewSonicLanControl::sendSetCommand(const char *command, bool allowNoAck)
{
    String unused;
    return transact(command, '\0', unused, allowNoAck);
}

bool ViewSonicLanControl::sendGetCommand(const char *command, char expectedCode, String &value)
{
    return transact(command, expectedCode, value, false);
}

bool ViewSonicLanControl::transact(const char *command, char expectedCode,
                                 String &value, bool allowNoAck)
{
    _lastAttemptMs = millis();
    _lastConnectMs = _lastWriteMs = _lastReadMs = _lastTotalMs = 0;
    _lastCommand = command;
    _lastCommand.replace("\r", "<CR>");
    _lastReply = "none";
    _lastOk = false;
    _lastResult = "failed";
    value = "";
    WiFiClient client;
    auto finish = [&](bool ok, const char *result, const String &reply) {
        client.stop();
        _lastReply = reply;
        _lastReply.replace("\r", "<CR>");
        _lastOk = ok;
        _lastResult = result;
        _lastTotalMs = millis() - _lastAttemptMs;
        Serial.printf("ViewSonic %s result=%s connect=%lu write=%lu reply=%lu total=%lu ms\n",
                      _lastCommand.c_str(), result, (unsigned long)_lastConnectMs,
                      (unsigned long)_lastWriteMs, (unsigned long)_lastReadMs,
                      (unsigned long)_lastTotalMs);
        return ok;
    };
    if (WiFi.status() != WL_CONNECTED)
        return finish(false, "failed", "wifi_disconnected");

    uint32_t start = millis();
    bool connected = client.connect(_address, _port, CONNECT_MS);
    _lastConnectMs = millis() - start;
    if (!connected)
        return finish(false, "failed", "connect_failed");

    // One bounded TCP write. Do not replay a command or flush the receive buffer.
    start = millis();
    const size_t length = strlen(command);
    size_t written = 0;
    while (written < length && uint32_t(millis() - start) < WRITE_MS) {
        int n = ::send(client.fd(), command + written, length - written, MSG_DONTWAIT);
        if (n > 0) written += static_cast<size_t>(n);
        else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) break;
        else delay(1);
    }
    _lastWriteMs = millis() - start;
    if (written != length)
        return finish(false, "failed", written == 0 ? "write_failed" : "partial_write");

    start = millis();
    String reply;
    while (uint32_t(millis() - start) < _timeoutMs) {
        while (client.available() && uint32_t(millis() - start) < _timeoutMs) {
            int b = client.read();
            if (b < 0) break;
            reply += static_cast<char>(b);
            if (reply.length() > MAX_REPLY_BYTES) {
                _lastReadMs = millis() - start;
                return finish(false, "failed", "reply_too_long");
            }
            if (b == '\r') {
                _lastReadMs = millis() - start;
                if (expectedCode == '\0') {
                    bool ok = reply == "401+\r";
                    return finish(ok, ok ? "acknowledged" : "failed", reply);
                }
                bool ok = reply.length() == 9 && reply.startsWith("801r") &&
                          reply[4] == expectedCode;
                if (ok) value = reply.substring(5, 8);
                return finish(ok, ok ? "acknowledged" : "failed", reply);
            }
        }
        if (!client.connected()) break;
        delay(1);
    }
    _lastReadMs = millis() - start;
    // Existing IFP6570 standby policy: full write with no response may mean
    // the panel shut its TCP service down. Report this explicitly, not as ACK.
    if (allowNoAck && reply.isEmpty())
        return finish(true, "sent_no_ack", "sent_no_ack");
    return finish(false, "failed", reply.isEmpty() ? String("timeout") : reply);
}
