# ZOMBI SS Multi-Effect 2.x
#   make                      native build (Linux .so, no custom editor)
#   make CXX=x86_64-w64-mingw32-g++-posix   Windows x64 VST3 (with editor)
CXXFLAGS += -std=c++17 -O3 -fno-fast-math -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += -Ivendor -Isrc
TARGET := $(shell $(CXX) -dumpmachine)
BUILD := build/$(TARGET)
BUNDLE := $(BUILD)/ZombiSS_MultiEffect.vst3/Contents
ifneq (,$(findstring mingw,$(TARGET)))
PLUGIN := $(BUNDLE)/x86_64-win/ZombiSS_MultiEffect.vst3
CXXFLAGS += -msse2
LIBS := -static -static-libgcc -static-libstdc++ -lgdi32 -luser32 -lcomdlg32 -Wl,--exclude-all-symbols
else
PLUGIN := $(BUNDLE)/x86_64-linux/ZombiSS_MultiEffect.so
CXXFLAGS += -fPIC
LIBS := -lpthread
endif
SRC := src/Processor.cpp src/Editor.cpp src/Factory.cpp
OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(SRC))
all: $(PLUGIN)
$(PLUGIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CXX) -shared -o $@ $^ $(LIBS)
$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@
-include $(OBJS:.o=.d)

# tools (native)
tools: $(BUILD)/render $(BUILD)/ui_snapshot
$(BUILD)/render: tools/render.cpp src/dsp/*.hpp src/Params.hpp
	@mkdir -p $(dir $@); $(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
$(BUILD)/ui_snapshot: tools/ui_snapshot.cpp src/ui/*.hpp src/ui/FontData.inc src/Params.hpp
	@mkdir -p $(dir $@); $(CXX) $(CPPFLAGS) $(CXXFLAGS) -pthread $< -o $@

# VST3 ABI test host: loads the built module through GetPluginFactory
ifneq (,$(findstring mingw,$(TARGET)))
HOST := $(BUILD)/vsthost.exe
HOSTLIBS := -static -lgdi32 -luser32
else
HOST := $(BUILD)/vsthost
HOSTLIBS := -ldl
endif
host: $(HOST)
$(HOST): tests/vsthost.cpp src/Common.hpp src/Params.hpp
	@mkdir -p $(dir $@); $(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(HOSTLIBS)
# headless editor-scene checks (native)
uitest: $(BUILD)/ui_test
	$(BUILD)/ui_test
$(BUILD)/ui_test: tests/ui_test.cpp src/ui/*.hpp src/ui/FontData.inc src/Params.hpp
	@mkdir -p $(dir $@); $(CXX) $(CPPFLAGS) $(CXXFLAGS) -pthread $< -o $@
.PHONY: all tools host uitest
