#pragma once
#include <stddef.h>
#include <stdint.h>
struct SafeFile {
    SafeFile(const char *, bool) {}
    size_t write(const uint8_t *, size_t n) { return n; }
    bool close() { return true; }
};
