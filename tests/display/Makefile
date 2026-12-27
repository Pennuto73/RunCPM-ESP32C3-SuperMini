CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g

test: test_display_core
	./test_display_core

test_display_core: test_display_core.cpp ../../RunCPM/vterm_core.h ../../RunCPM/joystick_core.h ../../RunCPM/display_colour.h
	$(CXX) $(CXXFLAGS) -o $@ test_display_core.cpp

# Optional image preview of the LCD console (needs the U8g2 sources and Pillow)
U8G2_SRC ?= $(HOME)/Arduino/libraries/U8g2/src
preview: preview.cpp ../../RunCPM/display_render.h ../../RunCPM/vterm_core.h ../../RunCPM/u8g2_canvas.h ../../RunCPM/display_colour.h
	rm -rf u8g2obj && mkdir u8g2obj
	cd u8g2obj && $(CC) -c -O1 -w -I$(U8G2_SRC)/clib $(U8G2_SRC)/clib/*.c
	$(CXX) -std=c++11 -Wall -Wextra -O1 -I$(U8G2_SRC)/clib -o preview preview.cpp u8g2obj/*.o
	./preview | python3 preview_sheet.py preview.png
	./preview cp437 | python3 preview_sheet.py preview_cp437.png
	./preview colours | python3 preview_sheet.py preview_colours.png
	./preview fonts | python3 preview_sheet.py preview_fonts.png
	rm -rf u8g2obj

clean:
	rm -f test_display_core preview preview.png preview_cp437.png preview_colours.png preview_fonts.png
	rm -rf u8g2obj

.PHONY: test clean preview
