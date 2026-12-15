CXX      := clang++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wno-unknown-pragmas -Wno-unused-parameter -Wno-deprecated-copy -Wno-shift-count-overflow -Wno-shift-count-negative -Wno-mismatched-tags -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -include tests/shims/common.h
INCLUDES := -Itests/shims -Iarm9/source -Icommon -I../aura-core/include

SRCS := \
	tests/test_main.cpp \
	tests/test_kinetic_and_animation.cpp \
	tests/test_input_pipeline.cpp \
	tests/test_settings_and_metadata.cpp \
	tests/test_folder_sort_search_clean.cpp \
	tests/test_cheats.cpp \
	tests/test_state_machine_and_themes.cpp \
	tests/test_user_journeys.cpp \
	tests/test_v02_hardening.cpp \
	tests/test_p0_08_and_p1_03.cpp \
	tests/test_p1_09.cpp \
	tests/test_wave4_p0_p1.cpp \
	tests/test_wave5_p2_01_p2_02.cpp \
	tests/test_wave6_p2_09_p2_10.cpp \
	tests/shims/host_fs.cpp \
	tests/shims/host_stubs.cpp \
	arm9/source/core/StringUtil.cpp \
	arm9/source/fat/AtomicFatFile.cpp \
	arm9/source/viewer/GameNotesStorage.cpp \
	arm9/source/animation/KineticScroller.cpp \
	arm9/source/animation/Animator.cpp \
	arm9/source/gui/input/SampledInputProvider.cpp \
	arm9/source/gui/input/InputRepeater.cpp \
	arm9/source/services/settings/JsonAppSettingsSerializer.thumb.cpp \
	arm9/source/services/settings/JsonAppSettingsService.cpp \
	arm9/source/services/settings/BackdropFxCatalog.cpp \
	arm9/source/services/settings/ProfileService.cpp \
	arm9/source/romBrowser/FileInfo.cpp \
	arm9/source/romBrowser/SaveSlotManager.cpp \
	arm9/source/romBrowser/SdFolder.cpp \
	arm9/source/romBrowser/SdFolderFactory.cpp \
	arm9/source/romBrowser/RomBrowserStateMachine.cpp \
	arm9/source/cheats/UsrCheatRepository.cpp \
	arm9/source/cheats/UsrCheatRepositoryFactory.cpp \
	arm9/source/cheats/PicoLoaderCheatDataFactory.cpp \
	arm9/source/themes/ThemeRepository.cpp \
	arm9/source/themes/ThemeInfoFactory.thumb.cpp \
	arm9/source/services/loader/LoaderCaps.cpp

TARGET := tests/build/sakura_tests

.PHONY: run clean

run: $(TARGET)
	./$(TARGET)

$(TARGET): $(SRCS) tests/shims/host_posix.cpp arm9/source/fat/diskio.cpp
	@mkdir -p tests/build
	$(CXX) -std=c++20 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -c tests/shims/host_posix.cpp -o tests/build/host_posix.o
	$(CXX) -std=c++20 -Wall -Wextra -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-c++11-narrowing -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -Itests/shims/diskio_env -Itests/shims -Iarm9/source -c arm9/source/fat/diskio.cpp -o tests/build/diskio.o
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SRCS) tests/build/host_posix.o tests/build/diskio.o -o $(TARGET)

clean:
	rm -rf tests/build
