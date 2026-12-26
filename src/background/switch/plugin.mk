# The background player, a program of its own that kaiHEN runs as a plugin.
# third_party/libkaihen is newer than the devkit's.
BG := $B/background
KAIHEN := third_party/libkaihen
BG_FLAGS := $(ARCH) -O2 -g -Wall -Wextra -Wno-missing-field-initializers -ffunction-sections -fdata-sections -MMD -MP -D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE \
	-fno-exceptions -fno-rtti -I$(KAIHEN)/include -I$(LIBNX)/include
BG_OBJECTS := $(patsubst src/background/%.cc,$(BG)/%.o,$(wildcard src/background/*.cc src/background/switch/*.cc)) $(BG)/plugin_runtime.o $(BG)/plugin_server.o
$(BG)/%.o: src/background/%.cc Makefile src/background/switch/plugin.mk
	@mkdir -p $(dir $@)
	@$(CXX) -std=gnu++17 $(BG_FLAGS) -Isrc/background -isystem $(FFMPEG)/include -DCURL_STATICLIB -DVERSION='"$(VERSION)"' -idirafter $(DEVKITPRO)/portlibs/switch/include -c $< -o $@
$(BG)/switch/main.o: build/version
$(BG)/plugin_%.o: $(KAIHEN)/source/plugin_%.cpp
	@mkdir -p $(dir $@)
	@$(CXX) -std=gnu++20 $(BG_FLAGS) -c $< -o $@
$(BG)/ouncetube.elf: $(BG_OBJECTS)
	@$(CXX) -specs=$(DEVKITPRO)/libounce/switch.specs $(ARCH) -g -Wl,--gc-sections $^ -L$(FFMPEG)/lib -L$(LIBNX)/lib -lavcodec -lavutil \
		$(DEVKITPRO)/portlibs/switch/lib/libcurl.a $(DEVKITPRO)/portlibs/switch/lib/libz.a -lounce_core -lm -o $@
$(BG)/ouncetube.nso: $(BG)/ouncetube.elf
	elf2nso $< $@
-include $(BG_OBJECTS:.o=.d)
