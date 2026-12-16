#pragma once
#include <stddef.h>
#include <stdint.h>
#define FILE_O_READ "r"
struct File {
    explicit operator bool() const { return false; }
    size_t read(uint8_t *, size_t) { return 0; }
    void close() {}
};
struct FSStub { File open(const char *, const char *) { return File(); } };
static FSStub FSCom;
