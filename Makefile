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
# Game archive support (--gamedir / --gamemod, .cat/.dat) comes from libspk. Point SPK_DIR at the
# libspk "src" directory (the one containing Makefile.linux) to build and link it:
#
#   make SPK_DIR=../libspk/src
#
# Without SPK_DIR the compiler is built without it and reads game data from an extracted
# Data folder (--gamedir / --gamemod print a warning). zlib (-lz) is then used for .pck files;
# with SPK_DIR, libspk's bundled zlib is used instead.

CXX      ?= g++
PREFIX   ?= /usr/local
TARGET   := XScriptCompiler

# Directory that contains rapidxml/rapidxml.hpp
RAPIDXML_DIR ?= $(patsubst %/rapidxml/rapidxml.hpp,%,$(firstword $(wildcard /usr/include/rapidxml/rapidxml.hpp /usr/local/include/rapidxml/rapidxml.hpp /opt/homebrew/include/rapidxml/rapidxml.hpp third_party/rapidxml/rapidxml.hpp)))
ifeq ($(RAPIDXML_DIR),)
$(warning RapidXML not found. Install it (e.g. apt install librapidxml-dev) or pass RAPIDXML_DIR=<dir containing rapidxml/>)
endif

override CXXFLAGS += -std=c++17 -Wall -Wno-unknown-pragmas -Wno-sign-compare -Wno-reorder -Wno-switch \
            -IXScriptLib $(if $(RAPIDXML_DIR),-I$(RAPIDXML_DIR))
ifdef SPK_DIR
override CXXFLAGS += -D_USEWIDECHAR -DSPK_NO_X2BC -I$(SPK_DIR)
SPK_LIB := $(SPK_DIR)/libspk.a
else
override CXXFLAGS += -DXSCRIPT_NO_VFS
endif
ifdef DEBUG
override CXXFLAGS += -O0 -g
else
override CXXFLAGS += -O2
endif
ifndef SPK_DIR
override LDLIBS += -lz
endif

LIB_SRC  := $(filter-out XScriptLib/RARStubs.cpp,$(wildcard XScriptLib/*.cpp))
APP_SRC  := XScript/XScript.cpp
OBJDIR   := build
LIB_OBJ  := $(patsubst %.cpp,$(OBJDIR)/%.o,$(LIB_SRC))
APP_OBJ  := $(patsubst %.cpp,$(OBJDIR)/%.o,$(APP_SRC))

all: $(TARGET)

$(TARGET): $(APP_OBJ) $(OBJDIR)/libxscript.a $(SPK_LIB)
	$(CXX) $(LDFLAGS) -o $@ $(APP_OBJ) $(OBJDIR)/libxscript.a $(SPK_LIB) $(LDLIBS)

ifdef SPK_DIR
$(SPK_LIB):
	$(MAKE) -C $(SPK_DIR) -f Makefile.linux
endif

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
