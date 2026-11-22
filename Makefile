# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# RemoteStartEnabler - un-greys the iDrive remote start menu item on EntryNav2.
#   make                 NBT Evo: libRemoteStart.so                              (needs qcc; or build_nbt.bat)
#   make entrynav2-dist  EntryNav2: dist/remote-start-entrynav2.tar, ready to copy to the car
#   make db              RemoteStart.xml, src/enabler_ids.hpp and both zips (python3, no Pillow)
#   make check           host tests with the Linux g++
#
# The BMW libraries (libAppFramework.A.so, libCoreFramework.A.so) are the car's files, not part of this project:
# lib/Entry_Evo_libs (EntryNav2, /opt/hmi/lib) and lib/NBT_evo_libs (NBT Evo, /opt/hmi/ID5/lib).
# EntryNav2 builds in the image of toolchain/Dockerfile (the same one GaugeApp / CdsScan use):
#   docker build -t gauge-entrynav2-tc toolchain
#   bash toolchain/tc-entrynav2.sh make entrynav2-dist

QCC ?= qcc
RHMI_LIBDIR ?= ./lib/NBT_evo_libs
RHMI_LIBS = $(wildcard $(RHMI_LIBDIR)/libAppFramework.A.so $(RHMI_LIBDIR)/libCoreFramework.A.so)

EN2_CXX      ?= arm-linux-gnueabihf-g++
EN2_LIBDIR   ?= lib/Entry_Evo_libs
EN2_LIBS      = $(wildcard $(EN2_LIBDIR)/libAppFramework.A.so $(EN2_LIBDIR)/libCoreFramework.A.so)
EN2_CXXFLAGS  = -std=gnu++98 -O2 -Wall -Wextra -march=armv7-a -mfpu=neon -mfloat-abi=hard -fPIC \
                -fvisibility=hidden -fvisibility-inlines-hidden -DGAUGE_ENTRYNAV2 -I./src
EN2_LDFLAGS   = -Wl,--allow-shlib-undefined -L$(EN2_LIBDIR) -Wl,-rpath-link,$(EN2_LIBDIR)
EN2_OUT       = build/entrynav2
EN2_PLUGIN    = opt/hmi/data/ro/Plugins/RemoteStart
EN2_STAGE     = dist/entrynav2

SRC = src/remote_enabler.cpp src/enabler_ids.hpp
PLUGIN_FILES = RemoteStart.manifest RemoteStart.xml RemoteStart_ALL_Texts.zip RemoteStart_ALL_Images.zip

.PHONY: all lib db check clean entrynav2 entrynav2-dist
all: lib
lib: libRemoteStart.so

libRemoteStart.so: $(SRC)
	@test -n "$(RHMI_LIBS)" || { echo "put libAppFramework.A.so and libCoreFramework.A.so from the car into $(RHMI_LIBDIR)"; exit 1; }
	$(QCC) -Vgcc_ntoarmv7le_gpp -O2 -Wall -D_QNX_SOURCE -fPIC -I./src -shared -Wl,-soname,libRemoteStart.so -o $@ \
	    src/remote_enabler.cpp $(RHMI_LIBS) -Wl,--allow-shlib-undefined -lang-c++

entrynav2: $(EN2_OUT)/libRemoteStart.so

$(EN2_OUT)/libRemoteStart.so: $(SRC)
	@test -n "$(EN2_LIBS)" || { echo "put the EntryNav2 libAppFramework.A.so and libCoreFramework.A.so into $(EN2_LIBDIR)"; exit 1; }
	@mkdir -p $(EN2_OUT)
	$(EN2_CXX) $(EN2_CXXFLAGS) -shared -Wl,-soname,libRemoteStart.so -o $@ src/remote_enabler.cpp \
	    $(EN2_LDFLAGS) -l:libAppFramework.A.so -l:libCoreFramework.A.so -lpthread -ldl

entrynav2-dist: $(EN2_OUT)/libRemoteStart.so $(PLUGIN_FILES)
	rm -rf $(EN2_STAGE)
	mkdir -p $(EN2_STAGE)/$(EN2_PLUGIN)
	cp $(EN2_OUT)/libRemoteStart.so $(PLUGIN_FILES) $(EN2_STAGE)/$(EN2_PLUGIN)/
	chmod 755 $(EN2_STAGE)/$(EN2_PLUGIN)/libRemoteStart.so
	cd $(EN2_STAGE) && md5sum $(EN2_PLUGIN)/* > MD5SUMS
	tar -cf $(CURDIR)/dist/remote-start-entrynav2.tar -C $(EN2_STAGE) MD5SUMS opt
	@echo [DONE] dist/remote-start-entrynav2.tar

db:
	python3 make_db.py

check:
	$(MAKE) -C tests check

clean:
	rm -f libRemoteStart.so
	rm -rf build dist
	$(MAKE) -C tests clean
