CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g

test: test_telnet_proto
	./test_telnet_proto

test_telnet_proto: test_telnet_proto.cpp ../../RunCPM/telnet_proto.h ../../RunCPM/cp437.h
	$(CXX) $(CXXFLAGS) -o $@ test_telnet_proto.cpp

clean:
	rm -f test_telnet_proto

.PHONY: test clean
