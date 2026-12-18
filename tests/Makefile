THIS_DIR := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
TOP := $(if $(filter .,$(THIS_DIR)),..,.)
DEFAULT_AURA_CORE_DIR := $(if $(filter .,$(THIS_DIR)),../../aura-core,../aura-core)
AURA_CORE_DIR ?= $(DEFAULT_AURA_CORE_DIR)

CXX      ?= clang++
CC       ?= clang
CXXFLAGS := -std=c++20 -Wall -Wextra -Wno-unknown-pragmas -Wno-unused-parameter -Wno-deprecated-copy -Wno-shift-count-overflow -Wno-shift-count-negative -Wno-mismatched-tags -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -MMD -MP -include $(THIS_DIR)/shims/common.h
CFLAGS   := -std=c11 -Wall -Wextra -Wno-unused-parameter -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -MMD -MP
INCLUDES := -I$(THIS_DIR)/shims -I$(TOP)/arm9/source -I$(TOP)/common -I$(AURA_CORE_DIR)/include

SRCS := \
	$(THIS_DIR)/test_main.cpp \
	$(THIS_DIR)/test_kinetic_and_animation.cpp \
	$(THIS_DIR)/test_input_pipeline.cpp \
	$(THIS_DIR)/test_settings_and_metadata.cpp \
	$(THIS_DIR)/test_folder_sort_search_clean.cpp \
	$(THIS_DIR)/test_cheats.cpp \
	$(THIS_DIR)/test_state_machine_and_themes.cpp \
	$(THIS_DIR)/test_user_journeys.cpp \
	$(THIS_DIR)/test_v02_hardening.cpp \
	$(THIS_DIR)/test_p0_08_and_p1_03.cpp \
	$(THIS_DIR)/test_p1_09.cpp \
	$(THIS_DIR)/test_wave4_p0_p1.cpp \
	$(THIS_DIR)/test_wave5_p2_01_p2_02.cpp \
	$(THIS_DIR)/test_wave6_p2_09_p2_10.cpp \
	$(THIS_DIR)/test_r2_fixes.cpp \
	$(THIS_DIR)/shims/host_fs.cpp \
	$(THIS_DIR)/shims/host_stubs.cpp \
	$(TOP)/arm9/source/core/StringUtil.cpp \
	$(TOP)/arm9/source/fat/AtomicFatFile.cpp \
	$(TOP)/arm9/source/viewer/GameNotesStorage.cpp \
	$(TOP)/arm9/source/animation/KineticScroller.cpp \
	$(TOP)/arm9/source/animation/Animator.cpp \
	$(TOP)/arm9/source/gui/input/SampledInputProvider.cpp \
	$(TOP)/arm9/source/gui/input/InputRepeater.cpp \
	$(TOP)/arm9/source/services/settings/JsonAppSettingsSerializer.thumb.cpp \
	$(TOP)/arm9/source/services/settings/JsonAppSettingsService.cpp \
	$(TOP)/arm9/source/services/settings/BackdropFxCatalog.cpp \
	$(TOP)/arm9/source/services/settings/ProfilePortrait.cpp \
	$(TOP)/arm9/source/services/settings/ProfileService.cpp \
	$(TOP)/arm9/source/services/process/ProcessManager.cpp \
	$(TOP)/arm9/source/PicoLoaderProcess.cpp \
	$(TOP)/arm9/source/romBrowser/FileInfo.cpp \
	$(TOP)/arm9/source/romBrowser/SaveSlotManager.cpp \
	$(TOP)/arm9/source/romBrowser/SdFolder.cpp \
	$(TOP)/arm9/source/romBrowser/SdFolderFactory.cpp \
	$(TOP)/arm9/source/romBrowser/RomBrowserStateMachine.cpp \
	$(TOP)/arm9/source/cheats/UsrCheatRepository.cpp \
	$(TOP)/arm9/source/cheats/UsrCheatRepositoryFactory.cpp \
	$(TOP)/arm9/source/cheats/PicoLoaderCheatDataFactory.cpp \
	$(TOP)/arm9/source/themes/ThemeRepository.cpp \
	$(TOP)/arm9/source/themes/ThemeInfoFactory.thumb.cpp \
	$(TOP)/arm9/source/services/loader/LoaderCaps.cpp

OBJ_DIR := $(THIS_DIR)/build/obj
OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SRCS))
EXTRA_OBJS := $(OBJ_DIR)/host_posix.o $(OBJ_DIR)/diskio.o

TARGET := $(THIS_DIR)/build/sakura_tests
FF_TARGET := $(THIS_DIR)/build/ff_host_tests
FF_OBJS := $(OBJ_DIR)/ff_host/ff.o $(OBJ_DIR)/ff_host/ffunicode.o $(OBJ_DIR)/ff_host/test_ff_r2_02.o

DEPS := $(OBJS:.o=.d) $(EXTRA_OBJS:.o=.d) $(FF_OBJS:.o=.d)

.PHONY: run test clean

test: run visual

run: $(TARGET) $(FF_TARGET)
	./$(TARGET)
	./$(FF_TARGET)

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/host_posix.o: $(THIS_DIR)/shims/host_posix.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -MMD -MP -c $< -o $@

$(OBJ_DIR)/diskio.o: $(TOP)/arm9/source/fat/diskio.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -Wall -Wextra -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-c++11-narrowing -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -MMD -MP -I$(THIS_DIR)/shims/diskio_env -I$(THIS_DIR)/shims -I$(TOP)/arm9/source -c $< -o $@

$(TARGET): $(OBJS) $(EXTRA_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) -fsanitize=address,undefined $(OBJS) $(EXTRA_OBJS) -o $@

$(OBJ_DIR)/ff_host/ff.o: $(TOP)/arm9/source/fat/ff.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -I$(TOP)/arm9/source/fat -c $< -o $@

$(OBJ_DIR)/ff_host/ffunicode.o: $(TOP)/arm9/source/fat/ffunicode.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -I$(TOP)/arm9/source/fat -c $< -o $@

$(OBJ_DIR)/ff_host/test_ff_r2_02.o: $(THIS_DIR)/test_ff_r2_02.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -MMD -MP -I$(TOP)/arm9/source/fat -c $< -o $@

$(FF_TARGET): $(FF_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) -fsanitize=address,undefined $(FF_OBJS) -o $@

clean:
	rm -rf $(THIS_DIR)/build

-include $(DEPS)

VISUAL := $(THIS_DIR)/build/visual
.PHONY: visual
visual:
	@mkdir -p $(VISUAL)
	python3 $(THIS_DIR)/visual/native.py $(VISUAL)/native.inc
	$(CC) $(CFLAGS) -c $(TOP)/common/core/mini-printf.c -o $(VISUAL)/mini-printf.o
	$(CXX) $(filter-out -MMD -MP,$(CXXFLAGS)) $(INCLUDES) -I$(VISUAL) -Wno-unused-function $(THIS_DIR)/visual/screens.cpp $(TOP)/arm9/source/core/StringUtil.cpp $(VISUAL)/mini-printf.o -o $(VISUAL)/screens
	cd $(VISUAL) && rm -f ./*.rgb && UBSAN_OPTIONS=halt_on_error=1 ./screens
	python3 $(THIS_DIR)/visual/check.py $(VISUAL_ARGS)
