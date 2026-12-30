#pragma once
#include <memory>
struct GPS { void enable() {} int32_t disable() { return 0; } bool isEnabled() { return false; } };
extern std::unique_ptr<GPS> gps;
