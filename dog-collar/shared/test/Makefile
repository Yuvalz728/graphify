# Host tests for collar_auth. Fetches the same Crypto library Meshtastic pins.
CXX ?= g++
CRYPTO ?= .deps/Crypto
CRYPTO_REF = 9ceb213b3967246ade4394a8ba8895dddffb4366
test: $(CRYPTO)/SHA256.cpp
	$(CXX) -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -I$(CRYPTO) -o /tmp/auth_tests test_auth.cpp $(CRYPTO)/SHA256.cpp $(CRYPTO)/Hash.cpp $(CRYPTO)/Crypto.cpp && /tmp/auth_tests
$(CRYPTO)/SHA256.cpp:
	git clone -q https://github.com/meshtastic/Crypto.git $(CRYPTO) && git -C $(CRYPTO) checkout -q $(CRYPTO_REF)
.PHONY: test
