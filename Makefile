CXX      := g++
WINDRES  := windres

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj

TARGET      := $(BUILD_DIR)/NetSpeedTaskbar.exe
TEST_TARGET := $(BUILD_DIR)/netspeed_tests.exe

INCLUDES := -Iinclude -Iresources
DEFINES  := -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX
WARN     := -Wall -Wextra -Wpedantic
CXXFLAGS := -std=c++17 $(WARN) $(DEFINES) $(INCLUDES)

ifeq ($(BUILD),debug)
    CXXFLAGS += -g -O0
else
    CXXFLAGS += -O2 -DNDEBUG
endif

WIN_LIBS := -liphlpapi -ldwmapi -luser32 -lgdi32 -ladvapi32
LDFLAGS  := -static-libgcc -static-libstdc++

CORE_SRCS := \
	src/app/AppController.cpp \
	src/config/ConfigManager.cpp \
	src/taskbar/TaskbarDocker.cpp \
	src/telemetry/TelemetryEngine.cpp \
	src/ui/WidgetRenderer.cpp

APP_SRCS  := src/main.cpp
TEST_SRCS := tests/test_main.cpp tests/test_telemetry.cpp

CORE_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CORE_SRCS))
APP_OBJS  := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(APP_SRCS))
TEST_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(TEST_SRCS))
RES_OBJ   := $(OBJ_DIR)/resources/NetSpeedTaskbar.res.o

.PHONY: all release debug test clean

all: $(TARGET)

release:
	$(MAKE) BUILD=release all

debug:
	$(MAKE) BUILD=debug all

$(TARGET): $(CORE_OBJS) $(APP_OBJS) $(RES_OBJ)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -municode -mwindows $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(TEST_TARGET): $(CORE_OBJS) $(TEST_OBJS)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(OBJ_DIR)/%.o: %.cpp
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(RES_OBJ): resources/NetSpeedTaskbar.rc resources/NetSpeedTaskbar.manifest resources/resource.h
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(WINDRES) -Iresources resources/NetSpeedTaskbar.rc -O coff -o $@

test: $(TEST_TARGET)
	$(subst /,\,$(TEST_TARGET))

clean:
	@if exist "$(BUILD_DIR)" rmdir /s /q "$(BUILD_DIR)"
