from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
rf = (ROOT / "src/ShopRf.cpp").read_text(encoding="utf-8")
page = (ROOT / "src/ShopRfPage.h").read_text(encoding="utf-8")
main = (ROOT / "src/main.cpp").read_text(encoding="utf-8")
driver = (ROOT / "lib/ShopCC1101/ELECHOUSE_CC1101_SRC_DRV.cpp").read_text(encoding="utf-8")
uu = (ROOT / "src/uu2022.h").read_text(encoding="utf-8")
fan = (ROOT / "src/wayne_fan32.h").read_text(encoding="utf-8")

assert "RF_SCK=18, RF_MISO=19, RF_MOSI=23, CS=22, DATA=4, GDO2=34" in rf
assert "RMT_CHANNEL_4" in rf and "cfg.mem_block_num=4" in rf
assert "RMT_CHANNEL_0" in (ROOT / "src/KlipschWired.cpp").read_text()
assert "MAX_ITEMS=660" in rf and "used+(n/2)*reps>MAX_ITEMS" in rf
assert "rmt_write_items(CH,wave,used,false)" in rf
assert '"/rf/send",HTTP_POST,sendCommand' in rf
assert 'web->header("X-Wayne-RF")!="1"' in rf
assert 'sent_unverified' in rf and 'fan_feedback' in rf
assert "shopRfBegin();" in main and "shopRfLoop();" in main
assert "ArduinoOTA.onStart(shopRfOtaStart);" in main
assert driver.count("if(!shopWaitReady())") == 8
assert ">=5000" in driver and "shopFault=true" in driver
assert "while(digitalRead(MISO_PIN));" not in driver
assert len(re.findall(r'\{"[a-z0-9_]+",0x[0-9A-F]+\}', uu)) == 14
shop_map = fan.split("constexpr Action shopActions[]=",1)[1].split("};",1)[0]
assert len(re.findall(r'\{"[a-z0-9_]+",', shop_map)) == 15
assert 'timer_4h",{12,1},{15,1},2' in shop_map
assert "localStorage" in page and "Export JSON" in page
assert "Physical pass" in page and "No response / fail" in page
print("PASS: two shop fan catalogs, pin/RMT separation, bounded SPI waits, explicit RF POST, observation log")

assert "ELECHOUSE_cc1101.SetRx(" not in rf
assert "ELECHOUSE_cc1101.goSleep();" in rf
assert "sleepCommanded=false;" in rf
assert 'd["radio_sleep_commanded"]=sleepCommanded' in rf
assert "if(responsive&&!shopCc1101Faulted())sleepRadio();" in rf
assert "uint32_t(micros()-t)<5000" in rf
assert "else if(ready&&!sleepCommanded)" in rf
print("PASS: TX on demand, sleep requested after configuration/TX, bounded wake probe, no RX")
