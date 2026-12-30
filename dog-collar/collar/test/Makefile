# Host checks for the collar. `make` runs the logic tests and compile-checks the Meshtastic module against stubs.
CXX ?= g++
FLAGS = -std=c++17 -Wall -Wextra -Werror
all: test modulecheck
test:
	$(CXX) $(FLAGS) -o /tmp/collar_tests test_core.cpp ../core/*.cpp && /tmp/collar_tests
CRYPTO ?= ../../shared/test/.deps/Crypto
# Dummy key and node numbers, only for the syntax check.
SEC = -DDOG_AUTH_KEY='"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"' -DDOG_BASE_NODE=0x11 -DDOG_COLLAR_NODE=0x22
modulecheck:
	$(MAKE) -C ../../shared/test $(CRYPTO:../../shared/test/%=%)/SHA256.cpp CRYPTO=$(CRYPTO:../../shared/test/%=%)
	$(CXX) $(FLAGS) -Istubs -I$(CRYPTO) $(SEC) -fsyntax-only ../module/CollarModule.cpp
	$(CXX) $(FLAGS) -Istubs -I$(CRYPTO) $(SEC) -fsyntax-only -DDOG_RX_DUTY ../module/CollarModule.cpp
	# real corners live in zones_private.h: the example must compile, a 2-corner fence must not, and Git must ignore the file
	@d=$$(mktemp -d) && cp -r .. $$d/collar && cp -r ../../shared $$d/shared && cd $$d/collar/test && \
	  cp ../module/zones_private.example.h ../module/zones_private.h && $(CXX) $(FLAGS) -Istubs -I$(abspath $(CRYPTO)) $(SEC) -fsyntax-only ../module/CollarModule.cpp && \
	  sed -i.bak '/corner 3/d' ../module/zones_private.h && ! $(CXX) $(FLAGS) -Istubs -I$(abspath $(CRYPTO)) $(SEC) -fsyntax-only ../module/CollarModule.cpp 2>/dev/null; \
	  r=$$?; rm -rf $$d; [ $$r = 0 ] && echo "private fence file ok"
	git check-ignore -q ../module/zones_private.h
	! $(CXX) $(FLAGS) -Istubs -I$(CRYPTO) -fsyntax-only ../module/CollarModule.cpp 2>/dev/null # no key = no build
.PHONY: all test modulecheck
