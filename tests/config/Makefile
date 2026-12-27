CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g

test: test_net_config
	./test_net_config

test_net_config: test_net_config.cpp ../../RunCPM/net_config.h
	$(CXX) $(CXXFLAGS) -o $@ test_net_config.cpp

clean:
	rm -f test_net_config

.PHONY: test clean
