test: test_base_logic
	./test_base_logic

test_base_logic: test_base_logic.cpp ../core/base_logic.cpp ../core/base_logic.h ../core/frame.h ../../shared/collar_proto.h
	$(CXX) -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -o $@ test_base_logic.cpp ../core/base_logic.cpp

clean:
	rm -f test_base_logic

.PHONY: test clean
