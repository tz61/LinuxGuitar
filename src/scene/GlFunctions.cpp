#include "scene/GlFunctions.h"

#include <SDL.h>

namespace gs::gl {

#define GS_GL_DEFINE(type, name) type name = nullptr;
GS_GL_FUNCTIONS(GS_GL_DEFINE)
#undef GS_GL_DEFINE

bool load() {
    bool ok = true;
#define GS_GL_LOAD(type, name)                                              \
    name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name));       \
    if (!name) ok = false;
    GS_GL_FUNCTIONS(GS_GL_LOAD)
#undef GS_GL_LOAD
    return ok;
}

}  // namespace gs::gl
