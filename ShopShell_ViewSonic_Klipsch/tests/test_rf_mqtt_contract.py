from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
m=(ROOT/"src/ShopRfMqtt.cpp").read_text()
rf=(ROOT/"src/ShopRf.cpp").read_text()
page=(ROOT/"src/ShopRfPage.h").read_text()
assert "nShop==14 && nLight==15" in m
assert 'homeassistant/button/' in m and '["unique_id"]=uid' in m
assert '["retain"]=false' in m and '["qos"]=0' in m
assert 'esp_random()' in m and 'connectionGeneration()' in m
assert '["availability_mode"]="all"' in m
assert 'memcmp(payload,"PRESS",5)' in m
assert 'shopRfMqttSend(device,cmd,why)' in m
assert 'startCommand(device,cmd,8,0,counter,why)' in rf
assert 'startCommand(device,cmd,reps,power,seq,why)' in rf
assert "sent_unverified" in rf and '["fan_feedback"]=false' in m
assert "'/klipsch/commands'" in page and "'/klipsch/status'" in page
assert 'c.repeatable?' in page and 'Send manual NEC once' in page
print("PASS: full 29-button discovery, session-scoped nonretained commands, shared RF engine, all speaker catalog controls")
