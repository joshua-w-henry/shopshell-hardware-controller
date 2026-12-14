from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
VIEWSONIC = (ROOT / "src" / "ViewSonicLan.cpp").read_text(encoding="utf-8")
KLIPSCH = (ROOT / "src" / "KlipschWired.cpp").read_text(encoding="utf-8")

for command in (
    '801s!000\\r',
    '801s!001\\r',
    '801s6001\\r',
    '801s6000\\r',
    '801s\\\"009\\r',
    '801s\\\"004\\r',
    '801gj000\\r',
):
    assert command in VIEWSONIC, f"Missing ViewSonic command {command}"

for route in (
    "/viewsonic/status",
    "/viewsonic/mute/on",
    "/viewsonic/mute/off",
    "/viewsonic/power/on",
    "/viewsonic/standby",
    "/viewsonic/input/status",
    "/viewsonic/input/dp",
    "/viewsonic/input/hdmi1",
    "/system/audio/bootstrap",
    "/system/startup/status",
    "/system/shutdown",
):
    assert f'"{route}"' in MAIN, f"Missing route {route}"

assert "KLIPSCH_BOOT_MAX_STEPS = 35" in MAIN
assert "KLIPSCH_BOOT_QUEUE_WATERMARK = 20" in MAIN
assert "queueNextKlipschBootVolumeChunk(false)" in MAIN
assert "queueNextKlipschBootVolumeChunk(true)" in MAIN
assert "KLIPSCH_BOOT_DOWN_STEPS = 25" in MAIN
assert "KLIPSCH_BOOT_INTERVAL_MS = 250" in MAIN
assert 'findKlipschCommand("input/optical")' in MAIN
assert "SelectingKlipschOptical" in MAIN
assert "WaitingForKlipschOptical" in MAIN
assert "MAX_QUEUE = 96" in KLIPSCH
assert "viewSonic.setStandby()" in MAIN
assert "if (allowNoAck && reply.isEmpty())" in VIEWSONIC
assert '"sent_no_ack"' in VIEWSONIC
assert "FIRMWARE_ID" in MAIN
assert "ShopShell_ViewSonic_Klipsch_v3.8-rc3-panel-wake" in (ROOT / "src" / "ControllerConfig.h").read_text(encoding="utf-8")

# Cold-boot invariant: automatic audio bootstrap must not touch the
# ViewSonic mute state. Manual mute routes remain available for diagnostics.
bootstrap_start = MAIN.index("void processAudioBootstrap()")
bootstrap_end = MAIN.index("void configureHttpRoutes()", bootstrap_start)
bootstrap = MAIN[bootstrap_start:bootstrap_end]
assert "setMute(" not in bootstrap
assert "MutingViewSonic" not in bootstrap
assert "UnmutingViewSonic" not in bootstrap
assert "WaitingForStartDelay" in bootstrap

queue_pos = bootstrap.index("queueNextKlipschBootVolumeChunk(false)")
optical_pos = bootstrap.index("queueKlipschBootOptical()")
assert queue_pos < bootstrap.index("queueNextKlipschBootVolumeChunk(true)") < optical_pos

# Queue-capacity invariant: the two-phase ramp is fed in bounded chunks and
# Optical is not selected until the volume queue has drained.
assert "remaining > 10 ? 10" in MAIN
assert "klipschQueueDepth() >= KLIPSCH_BOOT_QUEUE_WATERMARK" in MAIN
assert 'audioBootstrapStage = AudioBootstrapStage::SelectingKlipschOptical' in MAIN

print("PASS: ViewSonic + appliance boot/shutdown contract")
print("  ViewSonic mute state untouched -> 35 up + 25 down at >=250ms -> Optical")
print("  ViewSonic standby exposed for coordinated shutdown")
print("  ViewSonic DP/HDMI1 set + input readback exposed")

assert 'shopAvPowerBegin(esp_reset_reason()==ESP_RST_POWERON)' in MAIN
assert '"/system/audio/ensure"' in MAIN
assert 'p.takeRequest()' in MAIN and 'klipschCancelPending()' in MAIN
assert 'if(!audioBootstrapInProgress()) ArduinoOTA.handle();' in MAIN
power = (ROOT / "src/ShopAvPower.cpp").read_text(encoding="utf-8")
assert 'stat/s31-06/POWER' in power and 'stat/s31-06/STATUS11' in power
assert 'publish(QUERY,"11",false)' in power and 'cmnd/s31-06/STATUS' in power
assert 'cmnd/s31-06/POWER' not in power
print("PASS: power-aware startup contract, read-only relay observation, cancellation, no OTA during ramp")

assert 'sendSetCommand("801s!001\\r", true)' in VIEWSONIC
assert 'sendGetCommand("801gl000\\r"' in VIEWSONIC
assert '"/viewsonic/power/status"' in MAIN
assert 'doc["backlight_state"]="unknown"' in MAIN
assert 'doc["acknowledged"]' in MAIN
print("PASS: ViewSonic wake sent-no-ack handling and separate system power readback")
