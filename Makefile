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
CXXFLAGS += -std=c++20 -Wall -Wextra -Wpedantic -pthread
VERSION_DEFINE := -DIW3XO_VERSION=\"$(VERSION)\"

CORE_SOURCES := \
	linux/src/text.cpp \
	linux/src/entities.cpp \
	linux/src/brushes.cpp \
	linux/src/effects.cpp \
	linux/src/image.cpp \
	linux/src/math.cpp \
	linux/src/platform.cpp \
	linux/src/process.cpp
APP_SOURCES := linux/src/main.cpp
TEST_SOURCES := linux/tests/test_main.cpp

CORE_OBJECTS := $(patsubst linux/src/%.cpp,$(OBJ_DIR)/%.o,$(CORE_SOURCES))
APP_OBJECTS := $(patsubst linux/src/%.cpp,$(OBJ_DIR)/%.o,$(APP_SOURCES))
TEST_OBJECTS := $(patsubst linux/tests/%.cpp,$(OBJ_DIR)/tests/%.o,$(TEST_SOURCES))

.PHONY: all app core test check clean install

all: app

app: $(APP)

core: $(CORE_LIB)

$(APP): $(APP_OBJECTS) $(CORE_LIB)
	$(CXX) $(CXXFLAGS) -o $@ $(APP_OBJECTS) $(CORE_LIB) -pthread

$(TEST_APP): $(TEST_OBJECTS) $(CORE_LIB)
	$(CXX) $(CXXFLAGS) -o $@ $(TEST_OBJECTS) $(CORE_LIB) -pthread

$(CORE_LIB): $(CORE_OBJECTS)
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: linux/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(VERSION_DEFINE) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/tests/%.o: linux/tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(VERSION_DEFINE) $(CXXFLAGS) -MMD -MP -c $< -o $@

test: $(TEST_APP)

check: test
	./$(TEST_APP)

clean:
	rm -rf $(BUILD_DIR)

install: app
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp $(APP) $(DESTDIR)$(PREFIX)/bin/iw3xo-radiant

PREFIX ?= /usr/local

-include $(CORE_OBJECTS:.o=.d) $(APP_OBJECTS:.o=.d) $(TEST_OBJECTS:.o=.d)
