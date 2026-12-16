#pragma once
#include <string.h>
struct ImGui_ImplGX2_Texture { struct GX2Texture* Texture; struct GX2Sampler* Sampler; ImGui_ImplGX2_Texture() { memset(this, 0, sizeof(*this)); } };
