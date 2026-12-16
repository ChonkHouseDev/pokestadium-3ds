#pragma once
#include <cstdint>
#define CVAR_INTERNAL_RESOLUTION "gInternalResolution"
#define CVAR_MSAA_VALUE "gMsaaValue"
#define CVAR_Z_FIGHTING_MODE "gZFightingMode"
extern "C" int ps_cvar_int(const char* name, int fallback); // host: valores de Stadium
namespace Ship {
class ConsoleVariable {
  public:
    float GetFloat(const char*, float fallback) const { return fallback; }
    int32_t GetInteger(const char* name, int32_t fallback) const { return ps_cvar_int(name, fallback); }
};
using ConsoleVariableStore = ConsoleVariable;
}
