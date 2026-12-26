.DEFAULT_GOAL := all
CXX ?= g++
AR ?= ar

BUILD_DIR ?= build/linux
OBJ_DIR := $(BUILD_DIR)/obj
CORE_LIB := $(BUILD_DIR)/libiw3xo_core.a
APP := $(BUILD_DIR)/iw3xo-radiant
TEST_APP := $(BUILD_DIR)/iw3xo-tests

VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || printf native-development)
CPPFLAGS += -Ilinux/include
CXXFLAGS ?= -O2 -g
# The language standard and the warning set are not part of CXXFLAGS, so that
# overriding CXXFLAGS on the command line (for example for a sanitizer build)
# no longer silently drops -std=c++20 and the warnings.
STD_FLAGS := -std=c++20
WARNING_FLAGS := -Wall -Wextra -Wpedantic
PTHREAD_FLAGS := -pthread
VERSION_DEFINE := -DIW3XO_VERSION=\"$(VERSION)\"

CORE_SOURCES := \
	linux/src/text.cpp \
	linux/src/entities.cpp \
	linux/src/brushes.cpp \
	linux/src/geometry_edit.cpp \
	linux/src/prefabs.cpp \
	linux/src/surfaces.cpp \
	linux/src/bsp.cpp \
	linux/src/effects.cpp \
	linux/src/image.cpp \
	linux/src/iwi.cpp \
	linux/src/math.cpp \
	linux/src/platform.cpp \
	linux/src/process.cpp \
	linux/src/build.cpp
APP_SOURCES := linux/src/main.cpp
GUI_PKGS := Qt6OpenGLWidgets Qt6Widgets libzip
GUI ?= $(shell pkg-config --exists $(GUI_PKGS) 2>/dev/null && echo 1 || echo 0)
$(OBJ_DIR)/editor.o $(OBJ_DIR)/viewport.o $(OBJ_DIR)/materials.o $(OBJ_DIR)/tests/editor_test.o: CPPFLAGS += -fPIC $(shell pkg-config --cflags $(GUI_PKGS))
ifeq ($(GUI),1)
APP_SOURCES += linux/src/editor.cpp linux/src/viewport.cpp linux/src/materials.cpp
$(OBJ_DIR)/main.o: CPPFLAGS += -DIW3XO_GUI
APP_LIBS := $(shell pkg-config --libs $(GUI_PKGS))
endif
# Invalidate main when switching between desktop and CLI builds.
$(OBJ_DIR)/main.o: $(OBJ_DIR)/gui-$(GUI)
$(OBJ_DIR)/gui-$(GUI):
	@mkdir -p $(dir $@)
	@rm -f $(OBJ_DIR)/gui-0 $(OBJ_DIR)/gui-1
	@touch $@

.PHONY: check-gui
check-gui: $(BUILD_DIR)/iw3xo-editor-tests
	QT_QPA_PLATFORM=offscreen $<

$(BUILD_DIR)/iw3xo-editor-tests: $(OBJ_DIR)/tests/editor_test.o $(OBJ_DIR)/editor.o $(OBJ_DIR)/viewport.o $(OBJ_DIR)/materials.o $(CORE_LIB)
	$(CXX) $(CXXFLAGS) $(STD_FLAGS) $(PTHREAD_FLAGS) -o $@ $^ $(shell pkg-config --libs $(GUI_PKGS))

TEST_SOURCES := linux/tests/test_main.cpp

CORE_OBJECTS := $(patsubst linux/src/%.cpp,$(OBJ_DIR)/%.o,$(CORE_SOURCES))
APP_OBJECTS := $(patsubst linux/src/%.cpp,$(OBJ_DIR)/%.o,$(APP_SOURCES))
TEST_OBJECTS := $(patsubst linux/tests/%.cpp,$(OBJ_DIR)/tests/%.o,$(TEST_SOURCES))

.PHONY: all app core test check clean install

all: app

app: $(APP)

core: $(CORE_LIB)

$(APP): $(APP_OBJECTS) $(CORE_LIB)
	$(CXX) $(CXXFLAGS) $(STD_FLAGS) $(PTHREAD_FLAGS) -o $@ $(APP_OBJECTS) $(CORE_LIB) $(APP_LIBS)

$(TEST_APP): $(TEST_OBJECTS) $(CORE_LIB)
	$(CXX) $(CXXFLAGS) $(STD_FLAGS) $(PTHREAD_FLAGS) -o $@ $(TEST_OBJECTS) $(CORE_LIB)

$(CORE_LIB): $(CORE_OBJECTS)
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: linux/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(VERSION_DEFINE) $(CXXFLAGS) $(STD_FLAGS) $(WARNING_FLAGS) $(PTHREAD_FLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/tests/%.o: linux/tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(VERSION_DEFINE) $(CXXFLAGS) $(STD_FLAGS) $(WARNING_FLAGS) $(PTHREAD_FLAGS) -MMD -MP -c $< -o $@

test: $(TEST_APP)

check: test
	./$(TEST_APP)

clean:
	rm -rf $(BUILD_DIR)

install: app
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp $(APP) $(DESTDIR)$(PREFIX)/bin/iw3xo-radiant

PREFIX ?= /usr/local

-include $(CORE_OBJECTS:.o=.d) $(APP_OBJECTS:.o=.d) $(TEST_OBJECTS:.o=.d) $(OBJ_DIR)/tests/editor_test.d

# Optional IW3XO interface. Keep SDL and the ImGui submodule out of CLI/Qt builds.
IMGUI_DIR := deps/imgui
IMGUI_OBJ := $(OBJ_DIR)/imgui
IMGUI_SOURCES := imgui imgui_draw imgui_tables imgui_widgets backends/imgui_impl_opengl3
IMGUI_OBJECTS := $(addprefix $(IMGUI_OBJ)/,$(addsuffix .o,$(IMGUI_SOURCES)))
IMGUI_APP := $(BUILD_DIR)/iw3xo-imgui

.PHONY: imgui check-imgui
imgui: $(IMGUI_APP)

check-imgui: $(IMGUI_APP)
	$< --smoke-test

$(IMGUI_APP): $(OBJ_DIR)/imgui_camera.o $(IMGUI_OBJ)/fonts.o $(IMGUI_OBJ)/shell.o $(IMGUI_OBJECTS) $(CORE_LIB)
	$(CXX) $(CXXFLAGS) $(STD_FLAGS) -o $@ $^ $(shell pkg-config --libs sdl3 gl) -ldl

$(OBJ_DIR)/imgui_camera.o: CPPFLAGS += -I$(IMGUI_DIR) $(shell pkg-config --cflags sdl3 gl)

$(IMGUI_OBJ)/shell.o: linux/src/imgui_shell.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) -isystem $(IMGUI_DIR) $(shell pkg-config --cflags sdl3 gl) $(CXXFLAGS) $(STD_FLAGS) $(WARNING_FLAGS) -MD -MP -c $< -o $@

$(IMGUI_OBJ)/%.o: $(IMGUI_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) -I$(IMGUI_DIR) $(CXXFLAGS) $(STD_FLAGS) -MMD -MP -c $< -o $@

-include $(OBJ_DIR)/imgui_camera.d $(IMGUI_OBJECTS:.o=.d) $(IMGUI_OBJ)/shell.d $(IMGUI_OBJ)/fonts.d

$(IMGUI_OBJ)/fonts.o: src/components/fonts.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(STD_FLAGS) -MMD -MP -c $< -o $@
