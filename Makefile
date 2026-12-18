CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2

SOURCES := source/cache.cpp source/controller.cpp source/workload.cpp

.PHONY: test clean

# builds and runs the automated tests
test: tests/test_policies.cpp $(SOURCES) header/cache.hpp header/controller.hpp header/workload.hpp
	$(CXX) $(CXXFLAGS) -o run_tests tests/test_policies.cpp $(SOURCES)
	./run_tests

clean:
	rm -f run_tests
