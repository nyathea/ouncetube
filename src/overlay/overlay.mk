# The overlay for Ultrahand, a program of its own (GPL 2 or later, as its library).
# The library's build files expect to own the project, so this does what they do.
OV := $B/overlay
ULTRA ?= deps/libultrahand
OV_FLAGS := $(ARCH) -O2 -g -w -ffunction-sections -fdata-sections -fomit-frame-pointer -fno-strict-aliasing -flto=auto -fuse-linker-plugin -MMD -MP \
	-D__SWITCH__ -D__SWITCH2__ -D_FORTIFY_SOURCE=2 -DAPP_VERSION='"$(VERSION)"' -DVERSION='"$(VERSION)"' -DULTRAHAND_OUNCE_BACKEND=1 -DULTRAHAND_NO_CURL=1 \
	-DUSE_EXCEPTION_WRAP=1 -I$(ULTRA)/common -I$(ULTRA)/libultra/include -I$(ULTRA)/libtesla/include -I$(KAIHEN)/include -isystem $(LIBNX)/include \
	-isystem $(DEVKITPRO)/portlibs/switch/include -Isrc/background -Ithird_party/stb
OV_CXXFLAGS := -std=c++23 -ffast-math -fno-finite-math-only -fno-exceptions -fno-rtti -fno-unwind-tables -fno-asynchronous-unwind-tables
OV_SOURCES := $(wildcard $(ULTRA)/common/*.c $(ULTRA)/libultra/source/*.cpp $(ULTRA)/libtesla/source/*.cpp)
OV_OWN := $(OV)/main.o $(OV)/icons.o $(OV)/client.o
OV_OBJECTS := $(patsubst $(ULTRA)/%,$(OV)/lib/%.o,$(OV_SOURCES)) $(OV_OWN)
$(OV)/lib/%.c.o: $(ULTRA)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(OV_FLAGS) -c $< -o $@
$(OV)/lib/%.cpp.o: $(ULTRA)/%.cpp
	@mkdir -p $(dir $@)
	@$(CXX) $(OV_FLAGS) $(OV_CXXFLAGS) -c $< -o $@
$(OV)/%.o: src/overlay/%.cpp
	@mkdir -p $(dir $@)
	@$(CXX) $(OV_FLAGS) $(OV_CXXFLAGS) -c $< -o $@
$(OV)/client.o: src/background/switch/client.cc
	@mkdir -p $(dir $@)
	@$(CXX) $(OV_FLAGS) $(OV_CXXFLAGS) -c $< -o $@
$(OV_OBJECTS): src/overlay/overlay.mk
$(OV)/main.o: build/version
$(OV)/ouncetube.elf: $(OV_OBJECTS)
	@$(CXX) -specs=$(DEVKITPRO)/libounce/switch.specs $(ARCH) -g -O2 -flto=auto -Wl,--as-needed -Wl,--gc-sections -Wl,-wrap,__cxa_throw -Wl,-wrap,_Unwind_Resume \
		-Wl,-wrap,__gxx_personality_v0 $^ -L$(DEVKITPRO)/portlibs/switch/lib -L$(LIBNX)/lib -lminizip -lz -lounce_core -lm -o $@
$(OV)/ouncetube.ovl: $(OV)/ouncetube.elf
	nacptool --create "OunceTube" "nyathea" $(VERSION) $(OV)/ouncetube.nacp
	elf2nro $< $@ --nacp=$(OV)/ouncetube.nacp
	@printf ULTR2 >> $@
-include $(OV_OBJECTS:.o=.d)
