CXX      := g++
WINDRES  := windres

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj

TARGET      := $(BUILD_DIR)/NetSpeedTaskbar.exe
CLI_TARGET  := $(BUILD_DIR)/netspeed-ctl.exe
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

WIN_LIBS := -liphlpapi -lws2_32 -ldwmapi -luser32 -lgdi32 -ladvapi32
LDFLAGS  := -static-libgcc -static-libstdc++

CORE_SRCS := \
	src/app/AppController.cpp \
	src/cli/DashboardStats.cpp \
	src/config/ConfigManager.cpp \
	src/taskbar/TaskbarDocker.cpp \
	src/telemetry/HostLookupStore.cpp \
	src/telemetry/NetworkActivityMonitor.cpp \
	src/telemetry/TelemetryEngine.cpp \
	src/todo/TodoStore.cpp \
	src/ui/FlyoutMenu.cpp \
	src/ui/WidgetRenderer.cpp

CLI_CORE_SRCS := \
	src/cli/SparklineRenderer.cpp \
	src/cli/ConsoleSession.cpp \
	src/cli/CommandCenter.cpp

APP_SRCS  := src/main.cpp
CLI_SRCS  := src/cli/main_cli.cpp
TEST_SRCS := tests/test_main.cpp tests/test_telemetry.cpp tests/test_host_lookup.cpp tests/test_network_activity.cpp tests/test_cli.cpp tests/test_taskbar.cpp tests/test_renderer.cpp tests/test_flyout.cpp tests/test_todo.cpp tests/test_config.cpp tests/test_app.cpp

CORE_OBJS     := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CORE_SRCS))
CLI_CORE_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CLI_CORE_SRCS))
APP_OBJS      := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(APP_SRCS))
CLI_OBJS      := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CLI_SRCS))
TEST_OBJS     := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(TEST_SRCS))
RES_OBJ       := $(OBJ_DIR)/resources/NetSpeedTaskbar.res.o
CLI_RES_OBJ   := $(OBJ_DIR)/resources/netspeed-ctl.res.o

.PHONY: all cli release debug test clean

all: $(TARGET) $(CLI_TARGET)

cli: $(CLI_TARGET)

release:
	$(MAKE) BUILD=release all

debug:
	$(MAKE) BUILD=debug all

$(TARGET): $(CORE_OBJS) $(APP_OBJS) $(RES_OBJ)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -municode -mwindows $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(CLI_TARGET): $(CORE_OBJS) $(CLI_CORE_OBJS) $(CLI_OBJS) $(CLI_RES_OBJ)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -municode $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(TEST_TARGET): $(CORE_OBJS) $(CLI_CORE_OBJS) $(TEST_OBJS)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(OBJ_DIR)/%.o: %.cpp
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(RES_OBJ): resources/NetSpeedTaskbar.rc resources/NetSpeedTaskbar.manifest resources/resource.h
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(WINDRES) -Iresources -D $(if $(filter debug,$(BUILD)),_DEBUG,NDEBUG) resources/NetSpeedTaskbar.rc -O coff -o $@

$(CLI_RES_OBJ): resources/netspeed-ctl.rc resources/resource.h
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(WINDRES) -Iresources -D $(if $(filter debug,$(BUILD)),_DEBUG,NDEBUG) resources/netspeed-ctl.rc -O coff -o $@

test: $(TEST_TARGET)
	$(subst /,\,$(TEST_TARGET))

clean:
	@if exist "$(BUILD_DIR)" rmdir /s /q "$(BUILD_DIR)"
