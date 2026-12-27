CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g

test: test_userio
	./test_userio

test_userio: test_userio.cpp ../../RunCPM/userio_core.h
	$(CXX) $(CXXFLAGS) -o $@ test_userio.cpp

clean:
	rm -f test_userio
