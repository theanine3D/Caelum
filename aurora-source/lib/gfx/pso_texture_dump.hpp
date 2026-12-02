#pragma once
struct GXTexObj_;
struct GXTlutObj_;
namespace aurora::gfx::pso_texture_dump {
// Called on the FIFO thread before replacement/cache lookup, including cache hits.
void loaded(const GXTexObj_& texture, const GXTlutObj_* palette = nullptr);
void shutdown();
}
extern "C" void aurora_pso_set_dump_textures(int enabled);
extern "C" int aurora_pso_get_dump_textures();
