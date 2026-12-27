CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g

test: test_sound
	./test_sound

test_sound: test_sound.cpp ../../RunCPM/sound_core.h
	$(CXX) $(CXXFLAGS) -o $@ test_sound.cpp

clean:
	rm -f test_sound
