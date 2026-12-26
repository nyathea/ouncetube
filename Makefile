# make PLATFORM=linux    the test bed (in an arm64 Linux container)
# make PLATFORM=switch   the NRO
PLATFORM ?= switch
VERSION := $(shell cat VERSION)
# Whether V8 compiles JavaScript: on or off.
JIT := $(or $(JIT),on)
ifeq ($(filter on off,$(JIT)),)
$(error JIT must be on or off, not "$(JIT)")
endif
SB := third_party/cobalt25
S := $(SB)/starboard
B := build/$(PLATFORM)

# Cobalt's own Starboard code. A name listed here is not taken from the stubs.
COMMON := $(filter-out %test.cc %test_main.cc %/new.cc %/common/process.cc %/benchmark_main.cc,$(wildcard $S/common/*.cc $S/common/metrics/stats_tracker.cc))
SHARED := $(addprefix $S/shared/starboard/,application.cc command_line.cc event_cancel.cc event_schedule.cc \
	file_mode_string_to_flags.cc log_message.cc log_mutex.cc log_raw_dump_stack.cc log_raw_format.cc memory.cc \
	queue_application.cc system_get_random_uint64.cc system_request_blur.cc \
	system_request_conceal.cc system_request_focus.cc system_request_freeze.cc system_request_reveal.cc \
	system_request_stop.cc system_supports_resume.cc window_set_default_options.cc directory_can_open.cc \
	file_atomic_replace_write_file.cc) \
	$(wildcard $S/shared/starboard/microphone/*.cc) \
	$(filter-out %_open_record.cc %_write_record.cc,$(wildcard $S/shared/starboard/file_storage/*.cc))
ISO := $(wildcard $S/shared/iso/*.cc)
POSIX := $(filter-out %/storage_write_record.cc %/log.cc %/log_flush.cc %/log_format.cc %/log_is_tty.cc %/log_raw.cc %_multi_msg.cc \
	%_multi_msg_internal.cc %/memory_flush.cc %/free_space.cc %/memory_mapped_file.cc,$(wildcard $S/shared/posix/*.cc))
PTHREAD := $(filter-out %local_key.cc %local_value.cc %/thread_create.cc %/thread_priority.cc \
	%/thread_context_get_pointer.cc %/thread_context_internal.cc $(wildcard $S/shared/pthread/thread_sampler*.cc),$(wildcard $S/shared/pthread/*.cc))
PLAYER := $(filter-out %test.cc %test_internal.cc %/player_get_preferred_output_mode_prefer_punchout.cc \
	%/video_dmp_common.cc %/video_dmp_reader.cc %/video_dmp_writer.cc %/file_cache_reader.cc \
	%/stub_player_components_factory.cc %/audio_sink_get_max_channels_5_1.cc \
	%/audio_sink_get_nearest_supported_sample_frequency.cc %_stereo_only.cc %_5_1.cc \
	%/media_is_audio_supported_aac_and_opus.cc %/media_is_audio_supported_aac_only.cc, \
	$(wildcard $(addprefix $S/shared/starboard/,audio_sink/*.cc media/*.cc player/*.cc player/filter/*.cc))) \
	$S/shared/opus/opus_audio_decoder.cc
# The lists of the libraries' own build files.
OPUS := $(addprefix third_party/opus/,$(shell sed -n '/^static_library("opus")/,/^  \]/s/^ *"\(src.*\.c\)",/\1/p' third_party/opus/BUILD.gn)) $(wildcard third_party/opus/src/silk/float/*.c)
OWN := $(wildcard src/loader/*.cc src/sb/*.cc src/$(PLATFORM)/*.cc)
# On the console the background player is a program of its own.
OWN += $(if $(filter linux,$(PLATFORM)),$(wildcard src/background/*.cc),src/background/switch/client.cc)
OTHER := $S/shared/gles/system_gles3.cc $S/stub/application_stub.cc $S/stub/configuration_constants.cc $(addprefix $S/shared/nouser/,user_get_current.cc user_internal.cc)

ifeq ($(PLATFORM),linux)
LINUX := $(addprefix $S/shared/linux/,socket_get_interface_address.cc system_get_random_data.cc \
	system_get_stack.cc system_get_total_cpu_memory.cc system_get_used_cpu_memory.cc system_is_debugger_attached.cc \
	thread_get_id.cc thread_get_name.cc thread_set_name.cc time_zone_get_name.cc)
CXX := g++
MESA := build/mesa
FLAGS := -I$(MESA)/include -DEGL_NO_PLATFORM_SPECIFIC_TYPES
LIBS := -L$(MESA)/lib -Wl,-rpath,/w/$(MESA)/lib -lEGL -lGLESv2 -lpthread -ldl -l:libz.so.1  # Its headers are in src/linux/include.
FLAGS += -Isrc/linux -Isrc/linux/include -Ithird_party/libvpx/source/libvpx
VPX := $(shell sed -n '/^libvpx_srcs_generic = /,/^]/s/^ *"\/\/\(.*\.c\)",/\1/p' third_party/libvpx/libvpx_srcs.gni) \
	third_party/libvpx/source/config/linux/generic/vpx_config.c
POSIX := $(filter-out %/memory_map.cc %/memory_protect.cc %/memory_unmap.cc,$(POSIX))
GOAL := $B/cobalt
else
DEVKITPRO ?= /opt/devkitpro
include $(DEVKITPRO)/libounce/switch2_rules
ARCH := $(SWITCH2_CPU) -mtp=soft -fPIE
LINUX :=
SWITCH_REPLACES := file_atomic_replace.cc memory_map.cc memory_protect.cc memory_unmap.cc page_internal.cc \
	socket_is_ipv6_supported.cc system_break_into_debugger.cc system_get_locale_id.cc \
	system_get_number_of_processors.cc time_get_monotonic_thread_now.cc time_zone_get_current.cc
POSIX := $(filter-out $(addprefix %/,$(SWITCH_REPLACES)),$(POSIX))
FLAGS := $(ARCH) -D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE -DSSIZE_MAX=__PTRDIFF_MAX__ -DSOL_TCP=IPPROTO_TCP -I$(DEVKITPRO)/portlibs/switch2/include -I$(LIBNX)/include -Isrc/switch/include -ffunction-sections
LIBS := -specs=$(DEVKITPRO)/libounce/switch.specs $(ARCH) -L$(DEVKITPRO)/portlibs/switch2/lib -L$(LIBNX)/lib -lEGL -lkaihen $(DEVKITPRO)/portlibs/switch/lib/libcurl.a $(DEVKITPRO)/portlibs/switch/lib/libz.a -lnx -Wl,--gc-sections -Wl,--wrap=pthread_create -Wl,--wrap=__nx_win_exit
GOAL := $B/ouncetube.nro
include src/background/switch/plugin.mk
include src/overlay/overlay.mk
$B/$S/shared/posix/socket_send_to.o: CXXFLAGS += -include src/switch/send_to.h -Dsendto=SendTo
endif

REAL := $(COMMON) $(SHARED) $(ISO) $(POSIX) $(PTHREAD) $(LINUX) $(PLAYER) $(OWN) $(OTHER)
# Stubs go in an archive, so that a stub counts only where nothing else is.
STUBS := $(filter-out %/once.cc,$(wildcard $S/shared/stub/*.cc))

DEFINES := -DSB_API_VERSION=15 -DSTARBOARD -DSTARBOARD_IMPLEMENTATION -DCOBALT_BUILD_TYPE_QA \
	'-DSTARBOARD_CONFIGURATION_INCLUDE="starboard/evergreen/arm64/configuration_public.h"' \
	'-DSTARBOARD_ATOMIC_INCLUDE="starboard/linux/shared/atomic_public.h"' \
	-DSB_IS_ARCH_ARM64=1 -DSB_IS_64_BIT=1 -DSB_IS_LITTLE_ENDIAN=1 -DSB_IS_BIG_ENDIAN=0 -DSB_HAS_AARCH64_CALLING=1 \
	-DSB_HAS_SIGNED_CHAR=1 -DSB_HAS_SIGNED_ENUM=1 -DSB_SIZE_OF_POINTER=8 -DSB_SIZE_OF_LONG=8 '-DSB_SABI_TARGET_ARCH="arm64"' \
	$(foreach t,CHAR:1 DOUBLE:8 FLOAT:4 INT:4 LLONG:8 LONG:8 POINTER:8 SHORT:2,-DSB_ALIGNMENT_OF_$(subst :,=,$t)) \
	$(foreach t,CHAR:1 DOUBLE:8 ENUM:4 FLOAT:4 INT:4 LLONG:8 SHORT:2,-DSB_SIZE_OF_$(subst :,=,$t))
CXXFLAGS := -std=gnu++17 -O2 -g -fsigned-char -include time.h -MMD -MP $(FLAGS) $(DEFINES) -I$(SB) -I. -Isrc/loader -Isrc/sb
$B/src/%.o: CXXFLAGS += -Wall
# Before the devkit's, which is older.
$B/src/switch/background.o $B/src/background/switch/client.o: CXXFLAGS := -I$(KAIHEN)/include $(CXXFLAGS)
VERSIONED := $(addprefix $B/src/,switch/platform.o switch/fetch.o loader/update.o)
$(VERSIONED): CXXFLAGS += -DVERSION='"$(VERSION)"'
$(VERSIONED) $B/ouncetube.nacp: build/version
# Only these two, as the folder also has other versions of what the devkit has.
$B/src/switch/fetch.o: CXXFLAGS += -DCURL_STATICLIB -idirafter $(DEVKITPRO)/portlibs/switch/include
$B/src/loader/unzip.o: CXXFLAGS += $(if $(DEVKITPRO),-idirafter $(DEVKITPRO)/portlibs/switch/include)
build/version: FORCE
	@mkdir -p build
	@echo $(VERSION) | cmp -s - $@ || echo $(VERSION) > $@
$B/src/switch/code_memory.o: CXXFLAGS += -DJIT='"$(JIT)"'
$B/src/switch/platform.o $B/src/switch/code_memory.o: $B/jit
$B/jit: FORCE
	@mkdir -p $B
	@echo $(JIT) | cmp -s - $@ || echo $(JIT) > $@
$(patsubst %.cc,$B/%.o,$(PLAYER)): CXXFLAGS += -include src/sb/player_thread.h -DPLAYER_THREADS
$B/$S/shared/starboard/player/filter/audio_renderer_internal_pcm.o: CXXFLAGS += -include src/sb/refill.h
$B/$S/shared/gles/system_gles3.o: CXXFLAGS += -DSbGetGlesInterface=SystemGlesInterface
$B/$S/shared/pthread/condition_variable_wait.o: CXXFLAGS += -DSbConditionVariableWait=RawConditionVariableWait
$B/$S/shared/pthread/condition_variable_wait_timed.o: CXXFLAGS += -DSbConditionVariableWaitTimed=RawConditionVariableWaitTimed

OBJECTS := $(patsubst %.cc,$B/%.o,$(REAL)) $B/imports.o $(patsubst %.c,$B/%.o,$(OPUS) $(VPX))
STUB_OBJECTS := $(patsubst %.cc,$B/%.o,$(STUBS))

all: $(GOAL)
$B/imports.cc: tools/imports.txt tools/make_imports.py
	@mkdir -p $B
	python3 tools/make_imports.py $< > $@
$B/imports.o: $B/imports.cc
	$(CXX) $(CXXFLAGS) -c $< -o $@
$B/%.o: %.cc Makefile
	@mkdir -p $(dir $@)
	@$(CXX) $(CXXFLAGS) -c $< -o $@
CFLAGS := -O2 -g -MMD -MP -ffunction-sections $(ARCH)
$B/third_party/opus/%.o: CFLAGS += -DOPUS_BUILD -DUSE_ALLOCA -DHAVE_ALLOCA_H -DHAVE_LRINT -DHAVE_LRINTF -DENABLE_HARDENING \
	$(addprefix -Ithird_party/opus/src/,include celt silk silk/float) -Ithird_party/opus/src
$B/third_party/libvpx/%.o: CFLAGS += -Ithird_party/libvpx/source/config/linux/generic -Ithird_party/libvpx/source/config -Ithird_party/libvpx/source/libvpx
$B/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
# From tools/build-ffmpeg.sh. After -lm's users, before the platform's libraries.
FFMPEG := build/ffmpeg-$(PLATFORM)/out
LIBS := -L$(FFMPEG)/lib -lavcodec -lavutil $(LIBS) -lm
# For src/sb/rom_files.cc.
LIBS += -Wl,--wrap=open -Wl,--wrap=stat -Wl,--wrap=opendir
$B/src/sb/aac_decoder.o $B/src/background/aac.o: CXXFLAGS += -isystem $(FFMPEG)/include
$B/libstubs.a: $(STUB_OBJECTS)
	@rm -f $@
	@$(or $(AR),ar) rcs $@ $^
$B/cobalt $B/ouncetube.elf: $(OBJECTS) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) $(OBJECTS) $B/libstubs.a $(LIBS) -o $@
$B/ouncetube.nacp: Makefile
	nacptool --create "OunceTube" "nyathea, The Cobalt Authors, reisxd (TizenTube) and contributors" $(VERSION) $@
$B/ouncetube.nro: $B/ouncetube.elf $B/ouncetube.nacp assets/icon.jpg build/romfs.done
	elf2nro $< $@ --nacp=$B/ouncetube.nacp --icon=assets/icon.jpg --romfsdir=build/romfs
clean:
	rm -rf $B
.PHONY: all clean dist test zip FORCE
.DEFAULT_GOAL := all
-include $(OBJECTS:.o=.d) $(STUB_OBJECTS:.o=.d)

# Tests, on the test bed.
$B/memory_test: tests/memory_test.cc src/switch/memory.cc $(filter-out %/loader/main.o %/linux/platform.o,$(OBJECTS)) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) -Itests/fake tests/memory_test.cc src/switch/memory.cc $(wildcard $B/$S/common/log.o) tests/fake/platform.cc \
		$(filter-out %/loader/main.o %/linux/platform.o %/linux/memory.o %/common/log.o,$(OBJECTS)) $B/libstubs.a $(LIBS) -o $@
$B/waiter_test: tests/waiter_test.cc $(OBJECTS) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) tests/waiter_test.cc tests/fake/platform.cc $(filter-out %/loader/main.o %/linux/platform.o,$(OBJECTS)) $B/libstubs.a $(LIBS) -o $@
# The files inside the NRO. RELEASE is the unpacked official build.
RELEASE ?= deps/cobalt
# The "standard" set of Cobalt's build.
FONTS := sans-serif=4 serif=3 fcc-captions=2 fallback-lang-non-cjk=2 \
	fallback-lang-cjk=1 fallback-historic=1 fallback-color-emoji=1 fallback-symbols=1
# Cobalt goes through these two for each new symbol. Unpacking them each time
# took half a second on a computer, and longer on the console.
UNPACKED := NotoSansCJK-Regular NotoColorEmoji
# Run in each page. tizentube.js is built on this computer, not in the container.
PAGE_SCRIPTS := src/loader/screen.js src/loader/keyboard.js src/loader/drm.js build/tizentube/tizentube.js
INJECTOR := third_party/OunceTube-Injector
build/tizentube/tizentube.js: tools/build-tizentube.sh $(shell find $(INJECTOR)/mods -type f -not -path '*/node_modules/*')
	tools/build-tizentube.sh
R := build/romfs
# Those that GitHub's servers use now, and their likely next ones: Sectigo and
# USERTrust, ISRG (Let's Encrypt) and DigiCert.
UPDATE_CERTIFICATES := da0cfd1d 9046744a f30dd6ad fc5a8f99 4042bcee 0b9bc432 607986c7
# Google's own, and GlobalSign's, which also vouches for them.
BACKGROUND_CERTIFICATES := 1001acf7 626dceaf 0a775a30 a3418fda 5ad8a5d6 b0e59380
BACKGROUND := build/switch/background/ouncetube.nso build/switch/overlay/ouncetube.ovl
SPLASH := content/web/cobalt/browser/splash_screen
# SOURCES.txt names the submodule's commit.
build/romfs.done: Makefile build/version $(PAGE_SCRIPTS) src/loader/offline.js tools/make_splash.py tools/make_sources.py tools/unpack_font.js tools/deps.sh $(BACKGROUND)
	rm -rf $R
	mkdir -p $R/licenses $R/background
	cp $(BACKGROUND) $R/background/
	cat $(BACKGROUND_CERTIFICATES:%=$(RELEASE)/content/ssl/certs/%.0) > $R/background/google.pem
	cp -Rf $(RELEASE)/content $R/
	cp $(RELEASE)/manifest.json $R/  # Has the version, for the user agent.
	cat $(UPDATE_CERTIFICATES:%=$(RELEASE)/content/ssl/certs/%.0) > $R/update.pem
	chmod -R u+w $R
	rm -rf $R/content/web/debug_remote
	find $R -name .DS_Store -delete
	cp $$(PYTHONDONTWRITEBYTECODE=1 python3 $S/content/fonts/scripts/filter_fonts.py -i $S/content/fonts/config/common/fonts.xml \
		-o build/fonts.xml -f $S/content/fonts/font_files $(FONTS) | tr ' ' '\n' | grep -v $(UNPACKED:%=-e /%.woff2)) $R/content/fonts/
	node tools/unpack_font.js $S/content/fonts/font_files/NotoSansCJK-Regular.woff2 $R/content/fonts/NotoSansCJK-Regular.ttc
	node tools/unpack_font.js $S/content/fonts/font_files/NotoColorEmoji.woff2 $R/content/fonts/NotoColorEmoji.ttf
	sed 's/NotoSansCJK-Regular.woff2/NotoSansCJK-Regular.ttc/; s/NotoColorEmoji.woff2/NotoColorEmoji.ttf/' build/fonts.xml > $R/content/fonts/fonts.xml
	cp $(PAGE_SCRIPTS) $R/content/web/debug_backend/
	python3 -I tools/make_splash.py $R/$(SPLASH)/youtube_splash_screen.html src/loader/offline.js > $R/$(SPLASH)/ouncetube_splash_screen.html
	cp LICENSE $R/licenses/OunceTube.txt
	cp build/tizentube/LICENSE $R/licenses/TizenTube.txt
	cp $(SB)/LICENSE $R/licenses/Cobalt.txt
	cp $S/content/fonts/LICENSES.txt $R/licenses/Fonts.txt
	cp third_party/opus/src/COPYING $R/licenses/Opus.txt
	cp third_party/curl/COPYING $R/licenses/curl.txt
	sed -n '/^  Copyright/,/^\*\//p' src/linux/include/zlib.h | sed '$$d' > $R/licenses/zlib.txt
	cp $(or $(FFMPEG_SOURCE),deps/FFmpeg)/COPYING.LGPLv2.1 $R/licenses/FFmpeg.txt
	cp $(KAIHEN)/LICENSE $R/licenses/libkaihen.txt
	cat $(ULTRA)/LICENSE $(ULTRA)/SUB_LICENSE > $R/licenses/libultrahand.txt
	sed -n '/^ALTERNATIVE A/,/^SOFTWARE/p' third_party/stb/stb_image.h > $R/licenses/stb_image.txt
	python3 -I tools/make_sources.py $(VERSION) > $R/licenses/SOURCES.txt
	touch $@
# Everything for the SD card.
dist: $(GOAL)
	mkdir -p dist/ouncetube
	python3 -I tools/make_image.py $(RELEASE)/lib/libcobalt.so dist/ouncetube/libcobalt.img
	cp $(GOAL) dist/ouncetube/
# The same, from nothing, to unpack onto the SD card.
zip:
	rm -rf dist/ouncetube
	$(MAKE) dist PLATFORM=switch
	python3 -I tools/make_zip.py dist/ouncetube dist/ouncetube-$(VERSION).zip
$B/root_test: tests/root_test.cc $(OBJECTS) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) tests/root_test.cc tests/fake/platform.cc $(filter-out %/loader/main.o %/linux/platform.o,$(OBJECTS)) $B/libstubs.a $(LIBS) -o $@
$B/egl_test $B/input_test $B/redact_test $B/quiet_test $B/forwarder_test $B/update_test $B/size_test $B/storage_test $B/sound_test $B/aac_test $B/clock_test $B/jit_test $B/leave_test $B/microphone_test $B/keyboard_test $B/platform_error_test $B/rom_files_test $B/settings_test: $B/%: tests/%.cc $(OBJECTS) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) $< tests/fake/platform.cc $(filter-out %/loader/main.o %/linux/platform.o,$(OBJECTS)) $B/libstubs.a $(LIBS) -o $@
# With a decoder of its own.
$B/video_test: tests/video_test.cc $(OBJECTS) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) $< tests/fake/platform.cc $(filter-out %/loader/main.o %/linux/platform.o %/linux/video_decoder.o,$(OBJECTS)) $B/libstubs.a $(LIBS) -o $@
# It has a background player of its own.
$B/background_test: tests/background_test.cc $(OBJECTS) $B/libstubs.a
	@$(CXX) $(CXXFLAGS) $< tests/fake/platform.cc $(filter-out %/loader/main.o %/linux/platform.o %/linux/background.o,$(OBJECTS)) $B/libstubs.a $(LIBS) -o $@
test: $B/background_test $B/settings_test $B/rom_files_test $B/platform_error_test $B/keyboard_test $B/microphone_test $B/leave_test $B/jit_test $B/egl_test $B/clock_test $B/aac_test $B/sound_test $B/video_test $B/memory_test $B/waiter_test $B/root_test $B/input_test $B/redact_test $B/quiet_test $B/forwarder_test $B/update_test $B/size_test $B/storage_test
	$B/background_test
	$B/settings_test
	$B/rom_files_test
	$B/platform_error_test
	$B/keyboard_test
	$B/microphone_test
	$B/leave_test
	$B/jit_test
	$B/egl_test
	$B/clock_test
	$B/aac_test
	$B/sound_test
	$B/video_test
	$B/input_test
	$B/redact_test
	$B/quiet_test
	$B/forwarder_test
	$B/update_test
	$B/size_test
	$B/storage_test
	$B/root_test
	$B/memory_test
	$B/waiter_test
