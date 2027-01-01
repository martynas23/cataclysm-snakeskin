# Snakeskin on Linux (and other Unix-likes): the SDL2 backend.
#
# Fedora:         sudo dnf install gcc-c++ make SDL2-devel SDL2_image-devel
# Debian/Ubuntu:  sudo apt install g++ make libsdl2-dev libsdl2-image-dev
#
#   make            build ./snakeskin
#   make run        build and start it
#   make clean
#
# OTHERS: extra compiler flags (e.g. make OTHERS=-O0 for debugging)

TARGET = snakeskin
ODIR = objsdl
OTHERS = -O2

CXX ?= g++
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 SDL2_image)
SDL_LIBS := $(shell pkg-config --libs sdl2 SDL2_image)

WARNINGS = -Wno-write-strings -Wno-unused-result
# -fsigned-char: box-drawing characters are stored as negative chars
CFLAGS = -std=gnu++17 $(OTHERS) $(WARNINGS) -fsigned-char -DSNAKESKIN_SDL $(SDL_CFLAGS) -pthread -MMD -MP
LDFLAGS = $(SDL_LIBS) -pthread

# catacurse.cpp is the Windows backend; cuss_editor/cusstest are side tools
SOURCES = $(filter-out cuss_editor.cpp cusstest.cpp catacurse.cpp, $(notdir $(wildcard src/*.cpp)))
OBJS = $(patsubst %.cpp,$(ODIR)/%.o,$(SOURCES))

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) -o $@ $(OBJS) $(LDFLAGS)

$(ODIR)/%.o: src/%.cpp | $(ODIR)
	$(CXX) $(CFLAGS) -c $< -o $@

$(ODIR):
	mkdir -p $(ODIR)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf $(ODIR) $(TARGET)

.PHONY: all run clean

-include $(OBJS:.o=.d)
