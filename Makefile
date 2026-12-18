CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2

# everything except main.cpp: the tests have their own main()
SOURCES := source/cache.cpp source/controller.cpp source/workload.cpp source/commandParser.cpp
HEADERS := header/cache.hpp header/controller.hpp header/workload.hpp header/commandParser.hpp

.PHONY: test run clean

# builds and runs the automated tests
test: tests/test_policies.cpp $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) -o run_tests tests/test_policies.cpp $(SOURCES)
	./run_tests

# builds and starts the interactive program
run: cache_engine
	./cache_engine

cache_engine: source/main.cpp $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) -o cache_engine source/main.cpp $(SOURCES)

clean:
	rm -f run_tests cache_engine
