# XScript Compiler - Linux / macOS build
#
#   make                      build ./XScriptCompiler
#   make RAPIDXML_DIR=/opt/include   point at the directory that CONTAINS the "rapidxml" folder
#   make DEBUG=1              debug build (-O0 -g)
#   make clean
#   make install PREFIX=/usr/local
#
# Requirements: g++ or clang++ (C++17), zlib development files (zlib1g-dev / zlib-devel),
# and RapidXML 1.13 (Debian/Ubuntu: apt install librapidxml-dev).
#
# Note: the game archive reader (--gamedir / --gamemod) is part of libspk, which only exists
# as a Windows library. On Linux the compiler reads game data from an extracted Data folder.

CXX      ?= g++
PREFIX   ?= /usr/local
TARGET   := XScriptCompiler

# Directory that contains rapidxml/rapidxml.hpp
RAPIDXML_DIR ?= $(patsubst %/rapidxml/rapidxml.hpp,%,$(firstword $(wildcard /usr/include/rapidxml/rapidxml.hpp /usr/local/include/rapidxml/rapidxml.hpp /opt/homebrew/include/rapidxml/rapidxml.hpp third_party/rapidxml/rapidxml.hpp)))
ifeq ($(RAPIDXML_DIR),)
$(warning RapidXML not found. Install it (e.g. apt install librapidxml-dev) or pass RAPIDXML_DIR=<dir containing rapidxml/>)
endif

override CXXFLAGS += -std=c++17 -Wall -Wno-unknown-pragmas -Wno-sign-compare -Wno-reorder -Wno-switch \
            -DXSCRIPT_NO_VFS -IXScriptLib $(if $(RAPIDXML_DIR),-I$(RAPIDXML_DIR))
ifdef DEBUG
override CXXFLAGS += -O0 -g
else
override CXXFLAGS += -O2
endif
override LDLIBS += -lz

LIB_SRC  := $(filter-out XScriptLib/RARStubs.cpp,$(wildcard XScriptLib/*.cpp))
APP_SRC  := XScript/XScript.cpp
OBJDIR   := build
LIB_OBJ  := $(patsubst %.cpp,$(OBJDIR)/%.o,$(LIB_SRC))
APP_OBJ  := $(patsubst %.cpp,$(OBJDIR)/%.o,$(APP_SRC))

all: $(TARGET)

$(TARGET): $(APP_OBJ) $(OBJDIR)/libxscript.a
	$(CXX) $(LDFLAGS) -o $@ $(APP_OBJ) $(OBJDIR)/libxscript.a $(LDLIBS)

$(OBJDIR)/libxscript.a: $(LIB_OBJ)
	$(AR) rcs $@ $^

$(OBJDIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

install: $(TARGET)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)

clean:
	rm -rf $(OBJDIR) $(TARGET)

-include $(LIB_OBJ:.o=.d) $(APP_OBJ:.o=.d)

.PHONY: all install clean
