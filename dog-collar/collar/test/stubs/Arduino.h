#pragma once
#include <stdint.h>
#define OUTPUT 1
#define HIGH 1
#define LOW 0
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline uint32_t millis() { return 0; }
