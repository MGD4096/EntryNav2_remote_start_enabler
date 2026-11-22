# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Host tests (Linux g++). From the project root: `make check`.
OUT := build
CXX ?= g++
WARN := -Wall -Wextra
NBT_DATA := $(abspath $(OUT))/nbt-data
EN2_DATA := $(abspath $(OUT))/entrynav2-data
SRC := ../src/remote_enabler.cpp ../src/enabler_ids.hpp

.PHONY: check clean
check: $(OUT)/app_host_test $(OUT)/libRemoteStart.so $(OUT)/libRemoteStart-entrynav2.so
	rm -rf $(NBT_DATA)
	$(OUT)/app_host_test $(OUT)/libRemoteStart.so $(NBT_DATA) 2> $(OUT)/nbt.log
	rm -rf $(EN2_DATA)
	$(OUT)/app_host_test $(OUT)/libRemoteStart-entrynav2.so $(EN2_DATA) 2> $(OUT)/entrynav2.log
	grep -q "policy-8 greying disabled in HMI RAM" $(EN2_DATA)/remote-start.log

$(OUT):
	mkdir -p $(OUT)

# C++98 like the car builds (QNX SDP 6.5 / GCC 4.4-4.6).
$(OUT)/libRemoteStart.so: $(SRC) | $(OUT)
	$(CXX) -std=gnu++98 $(WARN) -fPIC -shared -I../src -DRSE_DATA_DIR='"$(NBT_DATA)"' -DRSE_PLUGIN_DIR='"$(NBT_DATA)"' \
	    -o $@ ../src/remote_enabler.cpp -ldl -lpthread

$(OUT)/libRemoteStart-entrynav2.so: $(SRC) | $(OUT)
	$(CXX) -std=gnu++98 $(WARN) -fPIC -shared -I../src -DGAUGE_ENTRYNAV2 -DRSE_DATA_DIR='"$(EN2_DATA)"' \
	    -DRSE_PLUGIN_DIR='"$(EN2_DATA)"' -o $@ ../src/remote_enabler.cpp -ldl -lpthread

$(OUT)/app_host_test: app_host_test.cpp fake_appframework.cpp fake_appframework.hpp ../src/enabler_ids.hpp | $(OUT)
	$(CXX) -std=gnu++11 $(WARN) -rdynamic -I../src -o $@ app_host_test.cpp fake_appframework.cpp -ldl

clean:
	rm -rf $(OUT)
