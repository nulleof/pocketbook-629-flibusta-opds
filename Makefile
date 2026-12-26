SDK ?= ../sdk/SDK-B288
CROSS := env LD_LIBRARY_PATH=$(abspath $(SDK))/usr/lib $(abspath $(SDK))/usr/bin/arm-linux-
ROOT := $(abspath $(SDK))/usr/arm-obreey-linux-gnueabi/sysroot
WARN := -Wall -Wextra -std=c++14 -pthread -Isrc -Ivendor/minizip
ARM := $(WARN) -Os -DPOCKETBOOK -I$(ROOT)/usr/local/include -I$(ROOT)/usr/include/libxml2
LINK := -L$(ROOT)/usr/local/lib -Wl,-rpath-link,$(ROOT)/usr/lib -Wl,-rpath-link,$(ROOT)/lib -Wl,-z,noexecstack -static-libstdc++ -static-libgcc
LIBS := -lcurl -lxml2 -lz
MUTE := env SDL_AUDIODRIVER=dummy AUDIODEV=null PULSE_SERVER=unix:/dev/null
OUT := build/applications
.PHONY: app
app: $(OUT)/BookFinder.app $(OUT)/BookFinder/ca.pem
$(OUT)/BookFinder/ca.pem: /etc/ssl/certs/ca-certificates.crt
	mkdir -p $(@D)
	cp $< $@
ZIP := unzip ioapi
ARMZIP := $(ZIP:%=build/arm/%.o)
HOSTZIP := $(ZIP:%=build/host/%.o)
build/arm/%.o: vendor/minizip/%.c
	mkdir -p $(@D)
	$(CROSS)gcc -Os -c $< -o $@
build/host/%.o: vendor/minizip/%.c
	mkdir -p $(@D)
	$(CC) -O2 -c $< -o $@
$(OUT)/BookFinder.app: $(wildcard src/*.cpp src/*.hpp) $(ARMZIP) Makefile
	mkdir -p $(@D)
	$(CROSS)g++ $(ARM) src/*.cpp $(ARMZIP) $(LINK) -linkview $(LIBS) -s -o $@
CORE = $(filter-out src/main.cpp,$(wildcard src/*.cpp))
build/tests: tests/test.cpp $(CORE) $(wildcard src/*.hpp) $(HOSTZIP) Makefile
	$(CXX) $(WARN) -I/usr/include/libxml2 $< $(CORE) $(HOSTZIP) $(LIBS) -o $@
.PHONY: test
test: build/tests
	$(MUTE) python3 tests/fixtures.py
	$(MUTE) ./build/tests
