// Lo que el backend GX2 de utsnik/libultraship espera del resto de su port (WiiUImpl, el perro guardian de
// diagnostico) y que Stadium no usa.
#include <cstdint>
namespace Ship::WiiU {
void Exit() {}
namespace Watchdog {
volatile uint32_t gTexCount, gTextureCacheSize, gFreeTextureIdsSize, gShaderProgramPoolSize, gFlipCount, gDrawBufferHighWaterBytes;
}
}
extern "C" void wiiu_get_perf_big_heap(uint32_t* free_bytes, uint32_t* largest_free_bytes) { *free_bytes = 0; *largest_free_bytes = 0; }
