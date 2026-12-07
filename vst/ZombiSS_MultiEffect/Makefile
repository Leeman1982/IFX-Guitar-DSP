CXXFLAGS += -std=c++17 -O2 -ffp-contract=off -fno-fast-math -fvisibility=hidden
CFLAGS += -std=gnu11 -O2 -ffp-contract=off -fno-fast-math -fvisibility=hidden
CPPFLAGS += -Ivendor -Idsp -Icompat -Isrc
TARGET := $(shell $(CC) -dumpmachine)
BUILD := build/$(TARGET)
BUNDLE := $(BUILD)/ZombiSS_MultiEffect.vst3/Contents
ifneq (,$(findstring mingw,$(TARGET)))
PLUGIN := $(BUNDLE)/x86_64-win/ZombiSS_MultiEffect.vst3
LIBS := -static -lcomctl32 -lgdi32 -luser32
else
PLUGIN := $(BUNDLE)/x86_64-linux/ZombiSS_MultiEffect.so
CXXFLAGS += -fPIC
CFLAGS += -fPIC
LIBS := -lpthread -lm
endif
CSRC := $(wildcard dsp/*.c)
CPPSRC := $(wildcard src/*.cpp)
OBJS := $(patsubst %.c,$(BUILD)/%.o,$(CSRC)) $(patsubst %.cpp,$(BUILD)/%.o,$(CPPSRC))
all: $(PLUGIN)
$(PLUGIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CXX) -shared -o $@ $^ $(LIBS)
$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
-include $(OBJS:.o=.d)

# Optional ABI / digital-null test host. It links a separate reference engine.
ifneq (,$(findstring mingw,$(TARGET)))
VERIFY_HOST := $(BUILD)/verify.exe
VERIFY_LIBS := -static -lcomctl32 -luser32
else
VERIFY_HOST := $(BUILD)/verify
VERIFY_LIBS := -ldl -lm
endif
verify-host: $(VERIFY_HOST)
$(VERIFY_HOST): tests/verify.cpp $(patsubst %.c,$(BUILD)/%.o,$(CSRC)) src/Common.hpp src/Engine.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< $(patsubst %.c,$(BUILD)/%.o,$(CSRC)) -o $@ $(VERIFY_LIBS)
