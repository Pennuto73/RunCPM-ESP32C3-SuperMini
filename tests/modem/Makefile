CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g

test: test_modem
	./test_modem

test_modem: test_modem.cpp ../../RunCPM/modem_core.h ../../RunCPM/net_config.h
	$(CXX) $(CXXFLAGS) -o $@ test_modem.cpp

clean:
	rm -f test_modem

.PHONY: test clean
