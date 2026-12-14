# ViewSonic IFP6570 — debug menu field reference

Observed on ShopShell panel, 192.168.86.81, December 14, 2026.
Entry sequence verified physically: INPUT, 9, 9, 1 on infrared remote.

Purpose: document the menu hierarchy and original values before changes; investigate AC recovery and autonomous sensor behavior. Do not change unrelated service settings. Menu labels are transcribed from photographs, not inferred functions.

## Top-level DEBUG MENU
| Label | Inspection status |
|---|---|
| Init TV | Not inspected; avoid reset/initialization |
| Upgrade | Not inspected; avoid firmware changes |
| Burn Mode | Not inspected |
| Burn Video | Not inspected |
| Player Setting | Pending |
| System Debug | Pending |
| Remote Control | Pending |
| Other Setting | Pending |
| HDMI Setting | Pending |
| Software Information | Pending |
| Human identification | Pending |
| Exit | Exit menu |

## Current normal settings (user confirmed changes)
- Standby Mode: Sleep; WCD sensor hub disabled.
- Startup channel: default DP; no signal action: turn off panel backlight; Black screen after startup: OFF.
- Wake on active source ON, auto search OFF, channel auto switch OFF, no signal power off OFF. HDMI CEC left enabled.

## Observed behavior
- With AC uninterrupted, remote standby makes screen black/red LED, TCP remains available, system power 000; remote wake lights display, system power 001. Full write may receive no ACK.
- After S31 cutoff/restoration, panel stays black/red LED and TCP unavailable; one Wake-on-LAN attempt using reported MAC D4:9E:3B:EC:C7:04 did not illuminate display. Normal settings changes did not resolve cold start.
- RF and audio power cycle validated twice; second shutdown succeeded on first attempt after Windows identity retry update (ESP32 4908 ms, S31 5090 ms). Network latency cause remains unknown.
- No service menu values changed at this checkpoint.

## Submenus
Append actual observed labels, original values, any authorized changes, and verification results here as inspected.

### Other Setting
Photographed December 14, 2026; original values before service changes:
| Parameter | Value |
|---|---|
| Force startup source | DP |
| Power | ON (semantics not established) |
| Wake on active source | ON |
| Channel auto switch | OFF |
| Side USB Switch | WithChannel |
| Max Back Light | 65 |
| MAC Input | d4:9e:3b:ec:c7:04 |
| SN Input | VQY202010013 (displayed) |
| USB Disk Enable | ON |
| Combination Key | OFF |
| Combination Key PW | Submenu, not opened |
| Entry Debug Menu code | Submenu, not opened |
| Button Lock | OFF |
| Menu Lock | OFF |
| Power Lock | OFF |
| Touch Lock | OFF |
| Cast Apps Forbidden | OFF |
| Dynamic Contrast | OFF |
| Back | Navigation |

Power Lock is independently configurable. Investigate documented AC recovery and remote standby interactions before enabling. No service settings changed.

### Human identification
Photographed December 14, 2026, after disabling WCD sensor hub in normal settings.
- Orange indicator: Not detected.
- Green indicator: Detected.
- Exit: only visible navigation control.
Both states observed physically. The diagnostic continues to report detection with WCD disabled. This establishes that sensor diagnostic functionality remains available, not that presence-based power management remains enabled. No configuration controls visible and no changes made.

### Player Setting
Photographed December 14, 2026. Original values:
| Parameter | Value |
|---|---|
| Replace Logo and Animation | Submenu, not opened |
| Unknown sources | ON |
| System Toolbar | ON |
| Swift TouchMenu | ON |
| ScreenLock Display | ON |
| Usb Key Lock | OFF |
| Forbidden lock | OFF |
| No signal poweroff | OFF |
| Embd Player | ON |
| Settings Enable | ON |
| High Contrast Ratio | OFF |
| Back | Navigation |

No dedicated AC recovery setting visible. Custom startup logo/animation is a potential future cosmetic project; capabilities not tested. No changes made.

### System Debug
Photographed December 14, 2026. Original values:
| Parameter | Value |
|---|---|
| ADB switch | OFF |
| UART switch | ON |
| Export Log | Grayed out |
| Grep Log | OFF |
| Touch source switch | Android |
| Show Debug Log | OFF |
| Upload Last Log | OFF |
| Automatic Cycle Aging Mode | OFF |
| Loudspeaker Test | Submenu, not opened |
| Export Xbug | Submenu, not opened |
| Location Map | Submenu, not opened |
| Hdmi out repeater | ON |
| EQ Switch | OFF |
| Back | Navigation |

ADB may provide future embedded OS diagnostics; transport and authentication unverified. UART enabled, but relationship to external RS-232 control unverified. No explicit AC recovery parameter visible. No changes made.

### Remote Control
Photographed December 14, 2026. Original values:
| Parameter | Value |
|---|---|
| Wake on LAN | OFF |
| Player Remote | OFF |
| IIP Remote | OFF |
| Back | Navigation |

Important discovery: Wake on LAN was disabled when the earlier magic-packet test failed. Recommended isolated change: enable Wake on LAN only, retain other settings and Power Lock OFF. Change not yet confirmed. Test persistence and wake after complete AC removal/restoration; verify screen, LED, and TCP response. Cold AC recovery remains unverified.

### Wake-on-LAN cold-start test
User enabled Wake on LAN in Remote Control, leaving Power Lock OFF. Coordinated shutdown and AC restoration completed. ViewSonic remained black with solid red LED. Unicorn sent a 102-byte UDP magic packet to 192.168.86.255:9 for MAC D4:9E:3B:EC:C7:04. No ping before or five seconds after; user confirmed no screen response. Cold-start wake unsuccessful under tested conditions; persistence and wired-interface wake support not independently verified. ESP32 reported AV cycle 3, audio complete, 35 up/25 down/1 Optical, min gap 250976 us.

### Next candidate: Power Lock
Official IFP70 protocol https://manuals.viewsonic.com/IFP70_RS-232_Protocols documents automatic AC power-on in Power Lock, disabled front/remote power keys, continued serial SET_POWER on/off, and suppression of signal-loss power saving. OSD reset does not unlock Power Lock. Proposed isolated change: enable Power Lock through Other Setting, keep other values unchanged; verify LAN standby and wake before another full shutdown. If LAN behavior is incompatible, restore Power Lock OFF via debug menu while display is accessible. LAN equivalence and cold recovery not yet tested. No Power Lock change confirmed yet.

### Other Setting: Power choices and Power Lock experiment
Photograph shows Power selector OFF / ON / LAST, original selection ON. User reports leaving Power unchanged and subsequently enabling Power Lock. Photograph predates Power Lock change (shows OFF). Three choices suggest AC startup policy, but exact semantics remain unverified; previous cold-start tests failed with Power ON.
User reports having disabled and physically removed the proximity sensor from this particular panel. Exact hardware removed and timing relative to earlier live Human identification diagnostic not independently established. Possible relationship to cold-start behavior is a hypothesis, not a proven cause.
Current intended experiment: Power ON unchanged, Power Lock ON, Wake on LAN previously enabled. Verify actual Power Lock value and control recovery before attempting standby or AC cutoff. No other service changes authorized.

### Power Lock cold-start and delayed TCP wake observations
AC cycle 4: user enabled Power Lock, Power ON unchanged. After AC restoration panel black/red LED, TCP connect failed. A 126-byte UDP broadcast magic packet (standard 102 bytes plus 24 zero bytes) did not restore TCP within five seconds. User pressed physical power button; panel briefly illuminated then went black again. Another 126-byte wake packet was sent; TCP power query then returned 000 (OFF). Causality of WOL vs prior button press not established. One ESP32 POST /viewsonic/power/on returned HTTP 200, acknowledged=false, sent_no_ack. Readback roughly two seconds later still returned 000; user subsequently confirmed complete illumination. Photo verifies Power Lock ON persisted, Power ON and Force startup source DP unchanged. Remote wake works with Power Lock enabled in this state; autonomous cold startup without physical button intervention remains unverified. Do not treat early OFF readback as definitive wake failure. Next controlled experiment: after normal coordinated AC cycle, no physical power button, send wake packet, poll read-only TCP state within bounded window, send a single explicit power-on when service reachable, allow longer transition before judging result.

### Controlled AC cycle 5 (no physical wake)
Panel remained black/red following AC restoration. Power Lock ON, Power ON and Wake on LAN previously enabled. From Unicorn sent one 126-byte broadcast wake packet; nine subsequent TCP probes through ESP32 failed over 34 seconds. No TCP power-on issued because service unreachable. Klipsch cycle 5 completed once (35 up, 25 down, 1 Optical, min gap 250988 us). Combined LAN cold wake not validated; prior recovery followed physical button press. Next isolate network interface (wired versus Wi-Fi, Ethernet link after AC restore), then test dedicated RS-232 or IR wake. No new settings changed.

### Native display startup isolation
User confirmed panel network uses Wi-Fi, not wired Ethernet. User intends to reinstall environmental sensor and re-enable WCD. Review of live source: ESP32 power-restoration path calibrates Klipsch only; no automatic ViewSonic wake. Windows startup previously polled TCP input status for up to 60 s, selected DP when another input reported, then sent mute OFF even after timeout. Power ON command only in failed-shutdown restoration or explicit request. Added local NativeDisplayStartupTest option (default false) to WayneShell and enabled on ShopDell. It skips all automatic ViewSonic TCP startup calls, keeps idempotent audio ensure, Windows audio setup, manual controls and coordinated shutdown unchanged. Build/test pass; deployed DLL SHA256 3E4B4C5D68133A5800F2CA927322DA5E7F7D7DB0BAED158C5C24739222A8C261. Prior app and config preserved. Test cold AC recovery with no manual or network display commands; sensor restoration and setting changes must be recorded separately if confirmed. Do not infer causal attribution if changed simultaneously.

### Accepted working configuration — December 14
User reports multiple satisfactory native cold boots after sensor restoration/WCD work, Power Lock disabled as intended and NativeDisplayStartupTest enabled. Exact final sensor and service settings not independently read back; do not claim which change fixed startup. Keep native startup mode. Live RC3 confirmed AV cycle 8, calibration complete 35/25/1 with 250976 us minimum gap, MQTT online, uninterrupted uptime, radio sleep commanded. Latest Windows startup log confirms 80% IFP6570 audio and already_complete. Latest panel TCP reads returned 502 despite user reporting native startup success; one earlier shutdown attempt safely aborted at panel standby before cutoff, then another standby was sent successfully. Intermittent Wi-Fi/TCP and sensor behavior remain follow-up issues, not grounds for more disruptive experiments today. Preserve hardware and software baseline; no new firmware flash.
