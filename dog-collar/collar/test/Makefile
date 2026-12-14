# Host checks for the collar. `make` runs the logic tests and compile-checks the Meshtastic module against stubs.
CXX ?= g++
FLAGS = -std=c++17 -Wall -Wextra -Werror
all: test modulecheck
test:
	$(CXX) $(FLAGS) -o /tmp/collar_tests test_core.cpp ../core/*.cpp && /tmp/collar_tests
modulecheck:
	$(CXX) $(FLAGS) -Istubs -fsyntax-only ../module/CollarModule.cpp
	$(CXX) $(FLAGS) -Istubs -fsyntax-only -DDOG_RX_DUTY ../module/CollarModule.cpp
.PHONY: all test modulecheck
