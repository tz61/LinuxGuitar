#pragma once
// Draws what NoteAnimator builds: rounded tiles, tails and open-string bars, finger rings, lane and beat lines, and soft
// glow sprites, each kind with one instanced draw call. The meshes are made once; the instance buffers are refilled
// every frame. Needs a current GL context.
#include "scene/GpuMesh.h"
#include "scene/GuitarMaterials.h"
#include "scene/NoteAnimator.h"

namespace gs::scene {

class NoteRenderer {
public:
    void init();
    void release();
    // Copies this frame's notes to the GPU; tiles sorted far to near from the camera, so see-through ones blend right
    void update(const NoteFrame& frame, const glm::vec3& camPos);
    void drawShadowCasters();  // depth pass: tiles cast shadows on the fretboard
    void drawLit(GuitarMaterials& mat);  // lines and rings (blended over the surface), then the tiles
    void drawGlows(GuitarMaterials& mat, const glm::mat4& viewProj, const glm::vec3& camRight, const glm::vec3& camUp);

private:
    GpuMesh boxes_, rings_, lines_, glows_;
    std::vector<Instance> sorted_;
};

}  // namespace gs::scene
