SDK ?= ../sdk/SDK-B288
CROSS := env LD_LIBRARY_PATH=$(abspath $(SDK))/usr/lib $(abspath $(SDK))/usr/bin/arm-linux-
ROOT := $(abspath $(SDK))/usr/arm-obreey-linux-gnueabi/sysroot
WARN := -Wall -Wextra -std=c++14 -pthread -Isrc -Ivendor/minizip
ARM := $(WARN) -Os -DPOCKETBOOK -Ibuild/https/include -I$(ROOT)/usr/local/include -I$(ROOT)/usr/include/libxml2
ARMLIBS := -Lbuild/https/lib -Wl,--exclude-libs,ALL -lcurl -lssl -lcrypto -ldl -lxml2 -lz
LINK := -L$(ROOT)/usr/local/lib -Wl,-rpath-link,$(ROOT)/usr/lib -Wl,-rpath-link,$(ROOT)/lib -Wl,-z,noexecstack -static-libstdc++ -static-libgcc
LIBS := -lcurl -lxml2 -lz
MUTE := env SDL_AUDIODRIVER=dummy AUDIODEV=null PULSE_SERVER=unix:/dev/null
OUT := build/applications
.PHONY: app
app: $(OUT)/BookFinder.app $(OUT)/BookFinder/ca.pem
.PHONY: package
package: app
	python3 tools/package.py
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
build/https/.ready: tools/build-https.sh
	SDK="$(SDK)" bash $<
$(OUT)/BookFinder.app: $(wildcard src/*.cpp src/*.hpp) $(ARMZIP) Makefile build/https/.ready
	mkdir -p $(@D)
	$(CROSS)g++ $(ARM) src/*.cpp $(ARMZIP) $(LINK) -linkview $(ARMLIBS) -s -o $@
CORE = $(filter-out src/main.cpp src/indexer.cpp,$(wildcard src/*.cpp))
build/tests: tests/test.cpp $(CORE) $(wildcard src/*.hpp) $(HOSTZIP) Makefile
	$(CXX) $(WARN) -I/usr/include/libxml2 $< $(CORE) $(HOSTZIP) $(LIBS) -o $@
.PHONY: test
build/test-scanner: tests/indexer.cpp src/indexer.cpp src/indexer.hpp
	mkdir -p $(@D)
	$(CXX) $(WARN) -DINDEXER_TEST tests/indexer.cpp src/indexer.cpp -o $@
test: build/tests build/test-scanner
	$(MUTE) python3 tests/fixtures.py
	$(MUTE) ./build/tests
	$(MUTE) timeout 8 ./build/test-scanner --check
.PHONY: live
live: test
	$(MUTE) ./build/tests --live
build/armtest: tests/test.cpp $(CORE) $(wildcard src/*.hpp) $(ARMZIP) Makefile build/https/.ready
	$(CROSS)g++ $(ARM) -DARM_TEST $< $(CORE) $(ARMZIP) $(LINK) $(ARMLIBS) -o $@
.PHONY: armtest
armtest: build/armtest
	$(MUTE) python3 tests/fixtures.py
	$(MUTE) qemu-arm -L $(ROOT) ./build/armtest $(ARGS)
build/uitest: tests/inkview.cpp src/main.cpp src/book.cpp src/catalog.cpp $(wildcard src/*.hpp) $(ARMZIP) Makefile
	$(CROSS)g++ $(ARM) -DUI_TEST $(filter %.cpp,$^) $(ARMZIP) $(LINK) -lxml2 -lz -o $@
.PHONY: uitest
uitest: build/uitest
	$(MUTE) python3 tests/fixtures.py
	$(MUTE) qemu-arm -L $(ROOT) ./build/uitest
