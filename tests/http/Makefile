CXX ?= g++
CXXFLAGS ?= -std=c++11 -Wall -Wextra -Werror -O1 -g
# http_files.h has helpers that some of the builds do not use
OPSFLAGS = -Ifake -Wno-unused-function

test: test_http_path test_http_ops test_http_ops_ro test_http_ops_disp test_http_ops_disp_ro
	./test_http_path
	./test_http_ops
	./test_http_ops_ro
	./test_http_ops_disp
	./test_http_ops_disp_ro

test_http_path: test_http_path.cpp ../../RunCPM/http_path.h
	$(CXX) $(CXXFLAGS) -o $@ test_http_path.cpp

test_http_ops: test_http_ops.cpp fake/WebServer.h ../../RunCPM/http_files.h ../../RunCPM/http_path.h
	$(CXX) $(CXXFLAGS) $(OPSFLAGS) -o $@ test_http_ops.cpp

test_http_ops_ro: test_http_ops.cpp fake/WebServer.h ../../RunCPM/http_files.h ../../RunCPM/http_path.h
	$(CXX) $(CXXFLAGS) $(OPSFLAGS) -DHTTP_READ_ONLY -o $@ test_http_ops.cpp

test_http_ops_disp: test_http_ops.cpp fake/WebServer.h ../../RunCPM/http_files.h ../../RunCPM/http_path.h ../../RunCPM/net_config.h
	$(CXX) $(CXXFLAGS) $(OPSFLAGS) -DDISPLAY_CONSOLE -o $@ test_http_ops.cpp

test_http_ops_disp_ro: test_http_ops.cpp fake/WebServer.h ../../RunCPM/http_files.h ../../RunCPM/http_path.h ../../RunCPM/net_config.h
	$(CXX) $(CXXFLAGS) $(OPSFLAGS) -DDISPLAY_CONSOLE -DHTTP_READ_ONLY -o $@ test_http_ops.cpp

clean:
	rm -f test_http_path test_http_ops test_http_ops_ro test_http_ops_disp test_http_ops_disp_ro

.PHONY: test clean
