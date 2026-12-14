#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <stdlib.h>
#include <IRrecv.h>
#include <IRutils.h>

#include "secrets.h"
#include "KlipschWired.h"
#include "ViewSonicLan.h"
#include "ControllerConfig.h"
#include "ShopRf.h"
#include "ShopRfMqtt.h"
#include "ShopAvPower.h"
#include <esp_system.h>
#include <WayneEsp32Telemetry.h>

static constexpr char HOSTNAME[] = "esp32-shopshell";
static constexpr uint16_t TCP_PORT = 2323;
static constexpr uint16_t HTTP_PORT = 80;
static constexpr uint32_t WIFI_DIAG_INTERVAL_MS = 10000;

#ifdef LED_BUILTIN
static constexpr int WIFI_STATUS_LED_PIN = LED_BUILTIN;
static constexpr bool WIFI_STATUS_LED_AVAILABLE = true;
#else
static constexpr int WIFI_STATUS_LED_PIN = -1;
static constexpr bool WIFI_STATUS_LED_AVAILABLE = false;
#endif

// Extron SIS via existing UART2/MAX3232; raw bridge for diagnostics.
static constexpr int SERIAL_RX = 16;
static constexpr int SERIAL_TX = 17;
static constexpr uint32_t SERIAL_BAUD = 9600;

static constexpr uint16_t IR_RX_PIN = 26; // optional optical receiver diagnostic

// Appliance boot audio policy:
// 1) leave ViewSonic / Windows mute state completely untouched,
// 2) saturate Klipsch gain with 35 up presses, then 25 down,
// 3) select Optical after the gain ramp has drained.
//
// ViewSonic mute/unmute is intentionally excluded from automatic boot because
// it can interact with the Windows audio endpoint/mixer state.
static constexpr uint16_t KLIPSCH_BOOT_MAX_STEPS = 35;
static constexpr uint16_t KLIPSCH_BOOT_DOWN_STEPS = 25;
static constexpr uint16_t KLIPSCH_BOOT_INTERVAL_MS = 250;
static constexpr uint8_t KLIPSCH_BOOT_QUEUE_WATERMARK = 20;
static constexpr uint32_t AUDIO_BOOT_NOT_BEFORE_MS = 7000;

HardwareSerial SerialBridge(2);
WiFiServer tcpServer(TCP_PORT);
WiFiClient tcpClient;
WebServer httpServer(HTTP_PORT);
ViewSonicLanControl viewSonic(VIEWSONIC_IP, VIEWSONIC_TCP_PORT);
WayneEsp32Telemetry telemetry;
uint32_t telemetryLoopLastMs = 0, telemetryLoopMaxMs = 0;

const WayneEsp32Telemetry::Sensor SHOP_TELEMETRY[] = {
    {"viewsonic_last_result", "ViewSonic Last Command Result", nullptr, nullptr, nullptr},
    {"klipsch_queue_depth", "Klipsch Command Queue", nullptr, nullptr, "measurement"},
    {"audio_stage", "Audio Bootstrap Stage", nullptr, nullptr, nullptr},
    {"av_power", "Switched AV Power", nullptr, nullptr, nullptr},
    {"audio_trigger", "Audio Baseline Trigger", nullptr, nullptr, nullptr}
};

void writeShopTelemetry(JsonObject state);

// Optional optical IR receive diagnostic, independent of wired GPIO25 output.
IRrecv irReceiver(IR_RX_PIN);
decode_results irResults;
uint32_t irReceiveCount = 0;
uint32_t irLastSeenMs = 0;
String irLastProtocol = "none";
String irLastCode = "none";
String irLastAddress = "none";
String irLastCommand = "none";
uint16_t irLastBits = 0;

void processIrReceiver()
{
    if (!irReceiver.decode(&irResults)) return;

    irReceiveCount++;
    irLastSeenMs = millis();
    irLastProtocol = typeToString(irResults.decode_type);
    irLastBits = irResults.bits;

    char hex[20];
    if (irResults.bits <= 32)
        snprintf(hex, sizeof(hex), "0x%08lX",
                 static_cast<unsigned long>(irResults.value & 0xFFFFFFFFULL));
    else
        snprintf(hex, sizeof(hex), "0x%08lX%08lX",
                 static_cast<unsigned long>(irResults.value >> 32),
                 static_cast<unsigned long>(irResults.value & 0xFFFFFFFFULL));
    irLastCode = hex;
    if (irResults.decode_type == NEC && irResults.bits == 32) {
        char addrBuf[12], cmdBuf[12];
        snprintf(addrBuf, sizeof(addrBuf), "0x%04X", static_cast<unsigned>(irResults.address));
        snprintf(cmdBuf, sizeof(cmdBuf), "0x%02X", static_cast<unsigned>(irResults.command));
        irLastAddress = addrBuf;
        irLastCommand = cmdBuf;
    } else {
        irLastAddress = "none";
        irLastCommand = "none";
    }

    Serial.printf("IR RECEIVED: protocol=%s bits=%u code=%s count=%lu\n",
                  irLastProtocol.c_str(), irLastBits, irLastCode.c_str(),
                  static_cast<unsigned long>(irReceiveCount));
    irReceiver.resume();
}

bool networkServicesStarted = false;
int lastWiFiStatus = -1;
uint32_t lastWiFiDiagMs = 0;

const char *wifiStatusName(wl_status_t status)
{
    switch (status)
    {
        case WL_IDLE_STATUS: return "idle";
        case WL_NO_SSID_AVAIL: return "no_ssid_available";
        case WL_SCAN_COMPLETED: return "scan_completed";
        case WL_CONNECTED: return "connected";
        case WL_CONNECT_FAILED: return "connect_failed";
        case WL_CONNECTION_LOST: return "connection_lost";
        case WL_DISCONNECTED: return "disconnected";
        default: return "unknown";
    }
}

void setWiFiStatusLed(bool connected)
{
    if (!WIFI_STATUS_LED_AVAILABLE)
        return;

    digitalWrite(WIFI_STATUS_LED_PIN, connected ? HIGH : LOW);
}

void sendJson(int status, const JsonDocument &doc)
{
    String json;
    serializeJson(doc, json);
    httpServer.send(status, "application/json", json);
}

void sendJsonOk(const char *action)
{
    StaticJsonDocument<256> doc;
    doc["ok"] = true;
    doc["action"] = action;
    doc["acknowledged"] = String(viewSonic.lastResult())=="acknowledged";
    sendJson(200, doc);
}

void jsonError(int status, const char *error)
{
    StaticJsonDocument<512> doc;
    doc["ok"] = false;
    doc["error"] = error;
    sendJson(status, doc);
}

void addViewSonicDiagnostics(JsonObject doc)
{
    doc["last_ok"] = viewSonic.lastOk();
    doc["last_command"] = viewSonic.lastCommand();
    doc["last_reply"] = viewSonic.lastReply();
    doc["last_attempt_ms"] = viewSonic.lastAttemptMs();
    doc["last_result"] = viewSonic.lastResult();
    doc["connect_ms"] = viewSonic.lastConnectMs();
    doc["write_ms"] = viewSonic.lastWriteMs();
    doc["reply_ms"] = viewSonic.lastReadMs();
    doc["total_ms"] = viewSonic.lastTotalMs();
}

void sendViewSonicResult(bool ok, const char *action)
{
    StaticJsonDocument<768> doc;
    doc["ok"] = ok;
    doc["action"] = action;
    doc["acknowledged"] = String(viewSonic.lastResult())=="acknowledged";
    if (!ok) doc["error"] = "ViewSonic transaction failed";
    addViewSonicDiagnostics(doc.as<JsonObject>());
    sendJson(ok ? 200 : 502, doc);
}

String hexCommand(uint8_t command)
{
    char buffer[8];
    snprintf(buffer, sizeof(buffer), "0x%02X", command);
    return String(buffer);
}

String hexRaw(uint8_t command)
{
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "0x%08lX",
             static_cast<unsigned long>(klipschRawNEC(command)));
    return String(buffer);
}

bool parseUInt(const String &text, uint32_t maxAllowed, uint32_t &out)
{
    if (text.isEmpty() || text.startsWith("-") || text.startsWith("+")) return false;
    char *end = nullptr;
    const int base = text.startsWith("0x") || text.startsWith("0X") ? 16 : 10;
    unsigned long v = strtoul(text.c_str(), &end, base);
    if (end == text.c_str() || *end != '\0' || v > maxAllowed) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

void handleKlipschCommands()
{
    DynamicJsonDocument doc(8192);
    doc["model"] = "R-15PM";
    doc["transport"] = "wired_demodulated_nec";
    doc["encoding"] = "NEC address 0x02, active-low pulse envelope";
    JsonArray commands = doc.createNestedArray("commands");
    for (size_t i = 0; i < klipschCommandCount(); i++) {
        const KlipschCommand *c = klipschCommandAt(i);
        JsonObject entry = commands.createNestedObject();
        entry["path"] = String("/klipsch/") + c->path;
        entry["label"] = c->label;
        entry["command"] = hexCommand(c->command);
        entry["raw"] = hexRaw(c->command);
        entry["repeatable"] = c->repeatable;
        entry["source"] = c->source;
    }
    doc.createNestedArray("missing").add("media/next: original remote supports it, exact code unverified");
    if (doc.overflowed()) { jsonError(500, "Command catalog too large"); return; }
    sendJson(200, doc);
}

void handleKlipschRemote()
{
    String page = "<!doctype html><html><head><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
    page += "<title>Shop Klipsch Remote</title><style>body{font:16px system-ui;background:#141820;color:#eee;margin:24px;max-width:700px;}";
    page += "h1{font-size:24px}a{display:inline-block;background:#303c50;color:white;text-decoration:none;padding:12px 14px;margin:5px;border-radius:9px}";
    page += "a:active{background:#5776a3}small{color:#b6c0d0}hr{border:1px solid #303c50;margin-top:20px}</style></head><body>";
    page += "<h1>Klipsch R-15PM Wired Control</h1><p>WIRED NEC, demodulated active-low output; logical addr 0x02</p>";
    for (size_t i = 0; i < klipschCommandCount(); ++i) {
        const KlipschCommand *c = klipschCommandAt(i);
        if (i == 2 || i == 4 || i == 7 || i == 8 || i == 10) page += "<hr>";
        page += "<a href=\"/klipsch/" + String(c->path) + "\">" + String(c->label) + "</a>";
    }
    page += "<hr><p><small>Volume control example: /klipsch/volume/up?count=3. ";
    page += "Next Track code not yet verified. All operations are toggles/relative controls; no amplifier-volume readback.</small></p>";
    page += "<p><a href=\"/klipsch/commands\">JSON command catalog</a><a href=\"/klipsch/status\">Status</a></p></body></html>";
    httpServer.send(200, "text/html", page);
}

void handleKlipschStatus()
{
    StaticJsonDocument<768> doc;
    doc["ok"] = true;
    doc["tx_gpio"] = 25;
    doc["rx_gpio"] = 26;
    doc["address"] = "0x02";
    doc["transport"] = "wired_demodulated_nec";
    doc["active_low_at_speaker"] = true;
    doc["carrier_enabled"] = false;
    doc["output_ready"] = klipschTxReady();
    doc["encoding"] = "bit_reversed_logical_nec";
    doc["queue_depth"] = klipschQueueDepth();
    doc["commands_sent"] = klipschTotalSent();
    doc["repeat_frames_sent"] = klipschRepeatFramesSent();
    doc["last_sent_cmd"] = hexCommand(klipschLastSentCommand());
    doc["last_sent_ms"] = klipschLastSentMillis();
    sendJson(200, doc);
}

bool audioBootstrapInProgress();
bool audioPowerKnownOff();
void handleKlipschRequest()
{
    if (httpServer.method() != HTTP_GET && httpServer.method() != HTTP_POST) {
        jsonError(405, "Use GET or POST"); return;
    }
    const String uri = httpServer.uri();
    if (uri == "/klipsch/commands") { handleKlipschCommands(); return; }
    if (uri == "/klipsch/remote") { handleKlipschRemote(); return; }
    if (uri == "/klipsch/status") { handleKlipschStatus(); return; }
    if (uri == "/klipsch/media/next" || uri == "/klipsch/next") {
        jsonError(501, "R-15PM next-track code not verified; use /klipsch/nec?cmd=0xNN for manual tests");
        return;
    }
    if (audioPowerKnownOff()) { jsonError(409, "Switched AV power is off"); return; }
 if (audioBootstrapInProgress()) { jsonError(409, "Audio baseline in progress; wait for completion"); return; }
    uint8_t logicalCmd = 0;
    const KlipschCommand *matched = nullptr;
    bool manual = false;
    String key;
    if (uri == "/klipsch/nec") {
        if (!httpServer.hasArg("cmd")) { jsonError(400, "Missing cmd; e.g. 0x1C"); return; }
        uint32_t parsed = 0;
        if (!parseUInt(httpServer.arg("cmd"), 255, parsed)) { jsonError(400, "cmd must be 0..255 or 0x00..0xFF"); return; }
        logicalCmd = static_cast<uint8_t>(parsed);
        key = "nec";
        manual = true;
    } else {
        if (uri == "/klipsch/send" || uri == "/klipsch/steps" || uri == "/klipsch/hold") {
            if (!httpServer.hasArg("cmd")) { jsonError(400, "Missing cmd name"); return; }
            key = httpServer.arg("cmd");
        } else if (uri.startsWith("/klipsch/")) {
            key = uri.substring(9);
        } else {
            jsonError(404, "not found"); return;
        }
        matched = findKlipschCommand(key);
        if (!matched) { jsonError(404, "Unknown Klipsch command. GET /klipsch/commands"); return; }
        logicalCmd = matched->command;
    }

    uint32_t count = 1, repeats = 0;
    if (httpServer.hasArg("count") && !parseUInt(httpServer.arg("count"), 10, count)) {
        jsonError(400, "count must be 1..10"); return;
    }
    if (httpServer.hasArg("repeats") && !parseUInt(httpServer.arg("repeats"), 5, repeats)) {
        jsonError(400, "repeats must be 0..5"); return;
    }
    if (!count || ((count > 1 || repeats) && matched && !matched->repeatable)) {
        jsonError(400, "Multiple presses/repeats permitted only on volume, sub-level, previous-track");
        return;
    }
    if (manual && (count > 3 || repeats > 2)) {
        jsonError(400, "Manual NEC experiments limited to count<=3, repeats<=2"); return;
    }
    if (!klipschTxReady()) { jsonError(503, "Wired NEC output not initialized"); return; }
    if (!queueKlipschWired(logicalCmd, static_cast<uint8_t>(count), static_cast<uint8_t>(repeats))) {
        jsonError(429, "Wired NEC queue full or invalid request"); return;
    }
    String json = "{\"ok\":true,\"action\":\"klipsch/";
    json += manual ? "nec" : String(matched->path);
    json += "\",\"command\":\"" + hexCommand(logicalCmd) + "\",";
    json += "\"raw\":\"" + hexRaw(logicalCmd) + "\",";
    json += "\"queued\":" + String(count) + ",\"repeats\":" + String(repeats) + ",";
    json += "\"queue_depth\":" + String(klipschQueueDepth()) + "}";
    httpServer.send(200, "application/json", json);
}

bool deadlineReached(uint32_t deadline);

enum class AudioBootstrapStage
{
    Idle,
    WaitingForStartDelay,
    WaitingForKlipschIdle,
    QueueingKlipschNormalization,
    WaitingForKlipschNormalization,
    QueueingKlipschAttenuation,
    WaitingForKlipschAttenuation,
    SelectingKlipschOptical,
    WaitingForKlipschOptical,
    Complete,
    Failed
};

AudioBootstrapStage audioBootstrapStage = AudioBootstrapStage::Idle;
uint32_t audioBootstrapDeadlineMs = 0;
uint16_t audioBootstrapKlipschStepsQueued = 0;
String audioBootstrapError = "none";
const char* audioTrigger = "none";
uint32_t audioCycle=0,calibratedCycle=0,audioStartedMs=0,audioFinishedMs=0;
bool calibrated=false;
AvPowerPolicy::State lastProcessedAvPower=AvPowerPolicy::State::Unknown;
bool audioPowerKnownOff(){return shopAvPowerPolicy().lastConfirmed()==AvPowerPolicy::State::Off;}

const char *audioBootstrapStageName()
{
    switch (audioBootstrapStage)
    {
        case AudioBootstrapStage::Idle: return "idle";
        case AudioBootstrapStage::WaitingForStartDelay: return "waiting_for_start_delay";
        case AudioBootstrapStage::WaitingForKlipschIdle: return "waiting_for_klipsch_idle";
        case AudioBootstrapStage::QueueingKlipschNormalization: return "queueing_klipsch_normalization";
        case AudioBootstrapStage::WaitingForKlipschNormalization: return "waiting_for_klipsch_normalization";
        case AudioBootstrapStage::QueueingKlipschAttenuation: return "queueing_klipsch_attenuation";
        case AudioBootstrapStage::WaitingForKlipschAttenuation: return "waiting_for_klipsch_attenuation";
        case AudioBootstrapStage::SelectingKlipschOptical: return "selecting_klipsch_optical";
        case AudioBootstrapStage::WaitingForKlipschOptical: return "waiting_for_klipsch_optical";
        case AudioBootstrapStage::Complete: return "complete";
        case AudioBootstrapStage::Failed: return "failed";
    }
    return "unknown";
}

bool audioBootstrapInProgress()
{
    return audioBootstrapStage != AudioBootstrapStage::Idle &&
           audioBootstrapStage != AudioBootstrapStage::Complete &&
           audioBootstrapStage != AudioBootstrapStage::Failed;
}

void beginAudioBootstrap(const char* trigger, bool immediate = false)
{
    audioTrigger=trigger;
    audioCycle=shopAvPowerPolicy().cycleNumber();
    calibrated=false;
    audioStartedMs=millis();audioFinishedMs=0;
    audioBootstrapStage = AudioBootstrapStage::WaitingForStartDelay;
    audioBootstrapDeadlineMs = millis() + (immediate ? 0 : AUDIO_BOOT_NOT_BEFORE_MS);
    audioBootstrapKlipschStepsQueued = 0;
    audioBootstrapError = "none";
}

void failAudioBootstrap(const char *reason)
{
    klipschCancelPending();
    calibrated=false;
    audioFinishedMs=millis();
    audioBootstrapError = reason;
    audioBootstrapStage = AudioBootstrapStage::Failed;
    Serial.printf("Audio bootstrap FAILED SAFE: %s\n", reason);
}

bool queueNextKlipschBootVolumeChunk(bool down)
{
    const KlipschCommand *volumeUp = findKlipschCommand(down ? "volume/down" : "volume/up");
    const uint16_t target = down ? KLIPSCH_BOOT_DOWN_STEPS : KLIPSCH_BOOT_MAX_STEPS;
    if (!volumeUp || !klipschTxReady())
        return false;

    if (audioBootstrapKlipschStepsQueued >= target)
        return true;

    // Feed the existing NEC queue incrementally instead of assuming a specific
    // queue capacity. This keeps the bootstrap nonblocking and leaves headroom
    // for the transmitter state machine while the paced ramp is in progress.
    if (klipschQueueDepth() >= KLIPSCH_BOOT_QUEUE_WATERMARK)
        return true;

    const uint16_t remaining =
        target - audioBootstrapKlipschStepsQueued;
    const uint8_t chunk =
        remaining > 10 ? 10 : static_cast<uint8_t>(remaining);

    if (!queueKlipschWired(volumeUp->command, chunk, 0, KLIPSCH_BOOT_INTERVAL_MS))
        return true; // Queue may be temporarily busy; retry on the next loop.

    audioBootstrapKlipschStepsQueued += chunk;
    Serial.printf("Audio bootstrap: queued %u/%u volume presses\n",
                  audioBootstrapKlipschStepsQueued,
                  target);
    return true;
}

bool queueKlipschBootOptical()
{
    const KlipschCommand *optical = findKlipschCommand("input/optical");
    return optical &&
           klipschTxReady() &&
           queueKlipschWired(optical->command, 1, 0, KLIPSCH_BOOT_INTERVAL_MS);
}

void processAudioPower()
{
    auto& p=shopAvPowerPolicy();
    if(p.state()==AvPowerPolicy::State::Off){
        if(lastProcessedAvPower!=AvPowerPolicy::State::Off){
            klipschCancelPending();
            calibrated=false;
            audioBootstrapStage=AudioBootstrapStage::Idle;
            audioBootstrapError="av_power_off";
            audioFinishedMs=millis();
        }
    } else if(p.state()==AvPowerPolicy::State::On && p.hasRequest()){
        if(audioBootstrapInProgress() && audioCycle!=p.cycleNumber()){
            klipschCancelPending();
            audioBootstrapStage=AudioBootstrapStage::Idle;
        }
        if(!audioBootstrapInProgress() && p.takeRequest())
            beginAudioBootstrap(p.requestReason());
    }
    lastProcessedAvPower=p.state();
}
void processAudioBootstrap()
{
    // A missing relay reply must not indefinitely block OTA or manual control
    // before the first gain press. Once a ramp starts, finish attenuation if
    // only the network is lost; confirmed OFF always cancels queued presses.
    if ((audioBootstrapStage==AudioBootstrapStage::WaitingForStartDelay ||
         audioBootstrapStage==AudioBootstrapStage::WaitingForKlipschIdle) &&
        uint32_t(millis()-audioStartedMs)>30000){
        failAudioBootstrap("av_power_confirmation_timeout");
        return;
    }
    switch (audioBootstrapStage)
    {
        case AudioBootstrapStage::WaitingForStartDelay:
            // Do not start a gain ramp while the relay state is unknown.
            if (shopAvPowerPolicy().state()!=AvPowerPolicy::State::On) return;
            if (!deadlineReached(audioBootstrapDeadlineMs))
                return;
            audioBootstrapStage = AudioBootstrapStage::WaitingForKlipschIdle;
            break;

        case AudioBootstrapStage::WaitingForKlipschIdle:
            if (shopAvPowerPolicy().state()!=AvPowerPolicy::State::On) return;
            if (!klipschTxReady()) { failAudioBootstrap("klipsch_output_unavailable"); return; }
            if (!klipschIsIdle()) return;
            klipschResetBootStats();
            audioBootstrapStage = AudioBootstrapStage::QueueingKlipschNormalization;
            break;

        case AudioBootstrapStage::QueueingKlipschNormalization:
            if (!klipschTxReady() ||
                findKlipschCommand("volume/up") == nullptr)
            {
                failAudioBootstrap("klipsch_volume_command_unavailable");
                return;
            }

            if (!queueNextKlipschBootVolumeChunk(false))
            {
                failAudioBootstrap("klipsch_volume_queue_unavailable");
                return;
            }

            if (audioBootstrapKlipschStepsQueued >= KLIPSCH_BOOT_MAX_STEPS)
                audioBootstrapStage = AudioBootstrapStage::WaitingForKlipschNormalization;
            return;

        case AudioBootstrapStage::WaitingForKlipschNormalization:
            if (!klipschIsIdle()) return;
            if (klipschBootUpSent()!=KLIPSCH_BOOT_MAX_STEPS) { failAudioBootstrap("volume_up_count_mismatch"); return; }
            audioBootstrapKlipschStepsQueued=0;
            audioBootstrapStage = AudioBootstrapStage::QueueingKlipschAttenuation;
            break;

        case AudioBootstrapStage::QueueingKlipschAttenuation:
            if (!queueNextKlipschBootVolumeChunk(true)) { failAudioBootstrap("klipsch_volume_down_unavailable"); return; }
            if (audioBootstrapKlipschStepsQueued >= KLIPSCH_BOOT_DOWN_STEPS)
                audioBootstrapStage = AudioBootstrapStage::WaitingForKlipschAttenuation;
            return;

        case AudioBootstrapStage::WaitingForKlipschAttenuation:
            if (!klipschIsIdle()) return;
            if (klipschBootDownSent()!=KLIPSCH_BOOT_DOWN_STEPS || klipschBootMinGapUs()<250000) { failAudioBootstrap("volume_baseline_count_or_timing_mismatch"); return; }
            audioBootstrapStage = AudioBootstrapStage::SelectingKlipschOptical;
            break;

        case AudioBootstrapStage::SelectingKlipschOptical:
            if (!queueKlipschBootOptical())
            {
                if (!klipschTxReady() ||
                    findKlipschCommand("input/optical") == nullptr)
                {
                    failAudioBootstrap("klipsch_optical_command_unavailable");
                }
                return;
            }
            Serial.println("Audio bootstrap: Klipsch Optical queued");
            audioBootstrapStage = AudioBootstrapStage::WaitingForKlipschOptical;
            return;

        case AudioBootstrapStage::WaitingForKlipschOptical:
            if (!klipschIsIdle()) return;
            if (klipschBootOpticalSent()!=1) { failAudioBootstrap("optical_count_mismatch"); return; }
            calibrated=true;calibratedCycle=audioCycle;audioFinishedMs=millis();
            audioBootstrapStage = AudioBootstrapStage::Complete;
            audioBootstrapError = "none";
            Serial.println("Audio bootstrap complete: Klipsch 35 up / 25 down + Optical; ViewSonic audio state untouched");
            return;

        case AudioBootstrapStage::Idle:
        case AudioBootstrapStage::Complete:
        case AudioBootstrapStage::Failed:
            return;
    }
}

bool deadlineReached(uint32_t deadline)
{
    return static_cast<int32_t>(millis() - deadline) >= 0;
}

void writeShopTelemetry(JsonObject state)
{
    // This is last-command history, not an active recurring TCP probe.
    state["viewsonic_last_result"] = viewSonic.lastCommand() == "none"
        ? "not_tested" : (viewSonic.lastOk() ? "ok" : "failed");
    state["klipsch_queue_depth"] = klipschQueueDepth();
    state["audio_stage"] = audioBootstrapStageName();
    state["av_power"] = shopAvPowerPolicy().stateName();
    state["audio_trigger"] = audioTrigger;
    state["av_power_cycle"] = shopAvPowerPolicy().cycleNumber();
    state["audio_baseline_dispatched"] = calibrated;
}

// A bounded SIS transaction owns UART2; raw TCP clients must disconnect first.
void handleExtron(int requested)
{
    if (tcpClient && tcpClient.connected()) {
        jsonError(409, "Disconnect raw TCP bridge before Extron HTTP");
        return;
    }
    while (SerialBridge.available()) SerialBridge.read();
    if (requested >= 1) SerialBridge.print(requested);
    SerialBridge.print('!');
    String line;
    bool overflow = false;
    const uint32_t start = millis();
    while (millis() - start < 750) {
        while (SerialBridge.available() && millis() - start < 750) {
            char c = static_cast<char>(SerialBridge.read());
            Serial.write(c);
            if (c == '\r' || c == '\n') {
                if (!overflow) {
                    line.trim();
                    int actual = -1;
                    bool ack = false;
                    for (int i = 0; i <= 2; ++i) {
                        if (line == String(i)) actual = i;
                        if (line.equalsIgnoreCase("In" + String(i) + " All")) {
                            actual = i;
                            ack = true;
                        }
                    }
                    if (actual >= 0 && (requested < 0 || (ack && actual == requested))) {
                        String json = "{\"ok\":true,\"confirmed\":true,\"input\":";
                        json += actual;
                        json += "}";
                        httpServer.send(200, "application/json", json);
                        return;
                    }
                    if (line.length() == 3 && line[0] == 'E' &&
                        isDigit(line[1]) && isDigit(line[2])) {
                        jsonError(502, "Extron rejected SIS command");
                        return;
                    }
                }
                line = "";
                overflow = false;
            } else if (line.length() < 96 && !overflow) {
                line += c;
            } else {
                overflow = true;
            }
        }
        processKlipschWired();
        processAudioBootstrap();
        delay(1);
    }
    jsonError(504, "No matching Extron response; input unconfirmed");
}

void configureHttpRoutes()
{
    shopRfRoutes(httpServer);
    httpServer.on("/extron/input/1", HTTP_POST, []() { handleExtron(1); });
    httpServer.on("/extron/input/2", HTTP_POST, []() { handleExtron(2); });
    httpServer.on("/extron/status", HTTP_GET, []() { handleExtron(-1); });

    httpServer.on("/health", HTTP_GET, []()
    {
        StaticJsonDocument<1536> doc;
        doc["ok"] = true;
        doc["device"] = HOSTNAME;
        doc["role"] = "shopshell-hardware-controller";
        doc["ip"] = WiFi.localIP().toString();
        doc["wifi_status"] = wifiStatusName(WiFi.status());
        doc["rssi"] = WiFi.RSSI();
        doc["wifi_led_gpio"] = WIFI_STATUS_LED_PIN;
        doc["wifi_led_on"] = WiFi.status() == WL_CONNECTED;
        doc["uptime_ms"] = millis();
        doc["viewsonic_ip"] = VIEWSONIC_IP.toString();
        doc["viewsonic_port"] = VIEWSONIC_TCP_PORT;
        doc["serial_bridge_baud"] = SERIAL_BAUD;
        doc["firmware"] = FIRMWARE_ID;
        doc["mqtt_connected"] = telemetry.connected();
        doc["mqtt_device_id"] = telemetry.deviceId();
        doc["mqtt_state_topic"] = telemetry.stateTopic();
        doc["audio_bootstrap"] = audioBootstrapStageName();
        doc["av_power"] = shopAvPowerPolicy().stateName();
        doc["audio_trigger"] = audioTrigger;
        doc["mqtt_loop_last_ms"] = telemetryLoopLastMs;
        doc["mqtt_loop_max_ms"] = telemetryLoopMaxMs;
        sendJson(200, doc);
    });

    httpServer.on("/viewsonic/status", HTTP_GET, []()
    {
        StaticJsonDocument<768> doc;
        doc["ok"] = true;
        doc["address"] = VIEWSONIC_IP.toString() + ":" + String(VIEWSONIC_TCP_PORT);
        addViewSonicDiagnostics(doc.as<JsonObject>());
        sendJson(200, doc);
    });

    httpServer.on("/viewsonic/power/status", HTTP_GET, []()
    {
        bool on=false;
        String raw;
        bool ok=viewSonic.getPower(on,raw);
        StaticJsonDocument<1024> doc;
        doc["ok"]=ok;
        doc["system_power"]=ok?(on?"on":"off"):"unknown";
        doc["raw_value"]=raw;
        doc["backlight_state"]="unknown";
        addViewSonicDiagnostics(doc.as<JsonObject>());
        sendJson(ok?200:502,doc);
    });

    httpServer.on("/viewsonic/input/status", HTTP_GET, []()
    {
        String source, rawValue;
        bool signalDetected = false;
        bool ok = viewSonic.getInput(source, signalDetected, rawValue);
        StaticJsonDocument<1024> doc;
        doc["ok"] = ok;
        if (ok) {
            doc["source"] = source;
            doc["signal_detected"] = signalDetected;
            doc["raw_value"] = rawValue;
        } else doc["error"] = "ViewSonic input query failed";
        addViewSonicDiagnostics(doc.as<JsonObject>());
        sendJson(ok ? 200 : 502, doc);
    });

    httpServer.on("/viewsonic/input/dp", HTTP_POST, []()
    {
        sendViewSonicResult(viewSonic.setDisplayPort(), "viewsonic/input/dp");
    });

    httpServer.on("/viewsonic/input/hdmi1", HTTP_POST, []()
    {
        sendViewSonicResult(viewSonic.setHdmi1(), "viewsonic/input/hdmi1");
    });

    httpServer.on("/viewsonic/mute/on", HTTP_POST, []()
    {
        sendViewSonicResult(viewSonic.setMute(true), "viewsonic/mute/on");
    });

    httpServer.on("/viewsonic/mute/off", HTTP_POST, []()
    {
        sendViewSonicResult(viewSonic.setMute(false), "viewsonic/mute/off");
    });

    httpServer.on("/viewsonic/power/on", HTTP_POST, []()
    {
        sendViewSonicResult(viewSonic.setPowerOn(), "viewsonic/power/on");
    });

    httpServer.on("/viewsonic/standby", HTTP_POST, []()
    {
        sendViewSonicResult(viewSonic.setStandby(), "viewsonic/standby");
    });

    httpServer.on("/system/audio/bootstrap", HTTP_POST, []()
    {
        if (audioBootstrapInProgress())
        {
            jsonError(409, "Audio bootstrap already in progress");
            return;
        }
        if(shopAvPowerPolicy().state()!=AvPowerPolicy::State::On){
            jsonError(409,"Confirm switched AV power before baseline");
            return;
        }
        beginAudioBootstrap("manual",true);
        sendJsonOk("system/audio/bootstrap");
    });

    // A request from ShopDell is idempotent and cannot invent a power cycle.
    httpServer.on("/system/audio/ensure", HTTP_POST, []()
    {
        processAudioPower();
        StaticJsonDocument<256> doc;
        doc["ok"]=true;
        doc["av_power"]=shopAvPowerPolicy().stateName();
        doc["audio_stage"]=audioBootstrapStageName();
        doc["result"]=audioBootstrapInProgress()?"in_progress":
            (shopAvPowerPolicy().state()==AvPowerPolicy::State::On&&calibrated&&calibratedCycle==shopAvPowerPolicy().cycleNumber())?
            "already_complete":"no_confirmed_cycle";
        sendJson(200,doc);
    });

    httpServer.on("/system/startup/status", HTTP_GET, []()
    {
        StaticJsonDocument<1536> doc;
        doc["ok"] = true;
        doc["audio_stage"] = audioBootstrapStageName();
        doc["audio_error"] = audioBootstrapError;
        doc["av_power"] = shopAvPowerPolicy().stateName();
        doc["av_power_age_ms"] = shopAvPowerAgeMs();
        doc["av_power_cycle"] = shopAvPowerPolicy().cycleNumber();
        doc["audio_cycle"] = audioCycle;
        doc["audio_trigger"] = audioTrigger;
        doc["audio_baseline_dispatched"] = calibrated;
        doc["audio_started_ms"] = audioStartedMs;
        doc["audio_finished_ms"] = audioFinishedMs;
        doc["volume_up_sent"] = klipschBootUpSent();
        doc["volume_down_sent"] = klipschBootDownSent();
        doc["optical_sent"] = klipschBootOpticalSent();
        doc["min_press_gap_us"] = klipschBootMinGapUs();
        doc["target_press_gap_ms"] = KLIPSCH_BOOT_INTERVAL_MS;
        doc["klipsch_queue_depth"] = klipschQueueDepth();
        doc["viewsonic_last_ok"] = viewSonic.lastOk();
        doc["viewsonic_last_command"] = viewSonic.lastCommand();
        doc["viewsonic_last_reply"] = viewSonic.lastReply();
        doc["viewsonic_last_result"] = viewSonic.lastResult();
        sendJson(200, doc);
    });

    httpServer.on("/system/shutdown", HTTP_POST, []()
    {
        // CEC "display off -> player off" is enabled on the ViewSonic. Putting
        // the panel into standby therefore gives attached CEC-capable sources
        // a clean appliance-style shutdown signal before station AC is removed.
        sendViewSonicResult(viewSonic.setStandby(), "system/shutdown");
    });

    httpServer.on("/ir/last", HTTP_GET, []()
    {
        StaticJsonDocument<768> doc;
        doc["rx_gpio"] = IR_RX_PIN;
        doc["count"] = irReceiveCount;
        doc["protocol"] = irLastProtocol;
        doc["code"] = irLastCode;
        doc["address"] = irLastAddress;
        doc["command"] = irLastCommand;
        doc["bits"] = irLastBits;
        doc["last_seen_ms"] = irLastSeenMs;
        sendJson(200, doc);
    });

    httpServer.onNotFound([]()
    {
        if (httpServer.uri().startsWith("/klipsch/")) handleKlipschRequest();
        else jsonError(404, "not found");
    });
}

void beginWiFi()
{
    if (WIFI_STATUS_LED_AVAILABLE)
    {
        pinMode(WIFI_STATUS_LED_PIN, OUTPUT);
        setWiFiStatusLed(false);
        Serial.printf("WiFi status LED: GPIO%d (solid ON when connected)\n", WIFI_STATUS_LED_PIN);
    }
    else
    {
        Serial.println("WiFi status LED: no LED_BUILTIN defined for this board");
    }

    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false); // Mains-powered controller: prioritize responsiveness.
    WiFi.setHostname(HOSTNAME);
    WiFi.setAutoReconnect(true);

    Serial.printf("WiFi: connecting to SSID \"%s\" as %s\n", WIFI_SSID, HOSTNAME);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastWiFiDiagMs = millis();
}

void processNetworkState()
{
    const wl_status_t status = WiFi.status();
    setWiFiStatusLed(status == WL_CONNECTED);

    if (static_cast<int>(status) != lastWiFiStatus)
    {
        Serial.printf("WiFi status: %s (%d)\n",
                      wifiStatusName(status),
                      static_cast<int>(status));
        lastWiFiStatus = static_cast<int>(status);
    }

    if (status != WL_CONNECTED)
    {
        const uint32_t now = millis();
        if (now - lastWiFiDiagMs >= WIFI_DIAG_INTERVAL_MS)
        {
            Serial.printf("WiFi: still waiting for \"%s\"; status=%s (%d)\n",
                          WIFI_SSID,
                          wifiStatusName(status),
                          static_cast<int>(status));
            lastWiFiDiagMs = now;
        }
        return;
    }

    if (!networkServicesStarted)
    {
        ArduinoOTA.setHostname(HOSTNAME);
        ArduinoOTA.onStart(shopRfOtaStart);
        ArduinoOTA.onError([](ota_error_t){shopRfOtaError();});
        ArduinoOTA.begin();

        tcpServer.begin();
        tcpServer.setNoDelay(true);
        httpServer.begin();
        networkServicesStarted = true;

        Serial.printf("Hostname: %s\n", HOSTNAME);
        Serial.printf("IP: %s\n", WiFi.localIP().toString().c_str());
        Serial.printf("WiFi RSSI: %d dBm, channel %d\n", WiFi.RSSI(), WiFi.channel());
        Serial.println("Arduino OTA ready");
        Serial.printf("RS-232 TCP bridge listening on port %u\n", TCP_PORT);
        Serial.printf("HTTP API listening on port %u\n", HTTP_PORT);
    }
}

void processTcpBridge()
{
    if (!networkServicesStarted)
        return;

    if (!tcpClient || !tcpClient.connected())
    {
        if (tcpClient)
            tcpClient.stop();

        WiFiClient incoming = tcpServer.available();
        if (incoming)
        {
            tcpClient = incoming;
            tcpClient.setNoDelay(true);
        }
    }

    if (tcpClient && tcpClient.connected())
    {
        while (tcpClient.available())
            SerialBridge.write(static_cast<uint8_t>(tcpClient.read()));
    }
}

void processUsbPassthrough()
{
    while (Serial.available())
        SerialBridge.write(static_cast<uint8_t>(Serial.read()));
}

void processSerialResponses()
{
    while (SerialBridge.available())
    {
        uint8_t value = static_cast<uint8_t>(SerialBridge.read());
        Serial.write(value);

        if (tcpClient && tcpClient.connected())
            tcpClient.write(value);
    }
}

void setup()
{
    Serial.begin(115200);
    delay(100);

    SerialBridge.begin(SERIAL_BAUD, SERIAL_8N1, SERIAL_RX, SERIAL_TX);
    beginKlipschWired(); // GPIO25 via 2N2222; active-low demodulated NEC on Klipsch data wire.
    // External HDMI switch GPIO21/27/32/33 are not driven by this firmware.
    irReceiver.enableIRIn(); // GPIO26 optional optical 38 kHz receiver OUT (not wire loopback).
    Serial.println("Optional OPTICAL diagnostic receiver on GPIO26 (independent of wired TX)");

    Serial.println();
    Serial.printf("ShopShell ViewSonic + Klipsch (%s)\n", FIRMWARE_ID);

    // Only a real cold power-on reset is eligible for a first-ON ramp.
    // Software resets (including OTA) do not invent a switched AV cycle.
    shopAvPowerBegin(esp_reset_reason()==ESP_RST_POWERON);

    shopRfBegin();
    configureHttpRoutes();
    beginWiFi();
    // Shared telemetry self-identifies using the ESP32 Wi-Fi MAC address.
    telemetry.begin(
        {"ShopShell ViewSonic + Klipsch", HOSTNAME, FIRMWARE_ID,
         MQTT_HOST, MQTT_PORT, MQTT_USERNAME, MQTT_PASSWORD},
        writeShopTelemetry, SHOP_TELEMETRY,
        sizeof(SHOP_TELEMETRY) / sizeof(SHOP_TELEMETRY[0]));
}

void loop()
{
    shopRfLoop();
    processNetworkState();
    const uint32_t telemetryStart = millis();
    telemetry.loop(networkServicesStarted && WiFi.status() == WL_CONNECTED);
    shopRfMqttLoop(telemetry);
    shopAvPowerLoop(telemetry);
    processAudioPower();
    processAudioBootstrap();
    telemetryLoopLastMs = millis() - telemetryStart;
    if (telemetryLoopLastMs > telemetryLoopMaxMs) telemetryLoopMaxMs = telemetryLoopLastMs;
    if (telemetryLoopLastMs > 100)
        Serial.printf("MQTT telemetry blocked loop for %lu ms\n", (unsigned long)telemetryLoopLastMs);

    if (networkServicesStarted)
    {
        if(!audioBootstrapInProgress()) ArduinoOTA.handle();
        httpServer.handleClient();
    }

    processTcpBridge();
    processUsbPassthrough();
    processSerialResponses();
    processIrReceiver();
    processKlipschWired(); // ESP32 RMT: carrier-free demodulated pulse envelope

    delay(1);
}
