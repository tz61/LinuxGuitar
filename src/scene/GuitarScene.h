#pragma once
// The 3D guitar scene: neck geometry, materials, lighting and camera, rendered with OpenGL 3.3 into an offscreen
// texture that the UI shows as an image; optionally with this frame's notes (NoteAnimator / NoteRenderer). Knows
// nothing about songs or practice. init(), render() and release() need the application's GL context to be current;
// render() leaves the GL state (framebuffer, viewport, program, bindings, switches) as it found it.
#include <string>

#include "scene/GpuMesh.h"
#include "scene/GuitarCamera.h"
#include "scene/GuitarGeometry.h"
#include "scene/GuitarMaterials.h"
#include "scene/NoteRenderer.h"

namespace gs::scene {

class GuitarScene {
public:
    GuitarScene();
    ~GuitarScene();
    bool init(std::string& err);
    void release();
    bool ready() const { return ready_; }

    GuitarCamera& camera() { return camera_; }
    const GuitarSpec& spec() const { return spec_; }

    // Renders a width x height image (pixels), with the notes if given; returns the GL texture holding it, 0 on failure
    unsigned render(int width, int height, const NoteFrame* notes = nullptr);
    // Where a point lands in the last rendered image (pixels from its top-left); false if behind the camera
    bool projectToImage(const glm::vec3& world, glm::vec2& px) const;

private:
    void drawAll(bool lit);
    bool ensureTargets(int w, int h);
    void releaseTargets();
    glm::mat4 lightViewProj(const glm::vec3& toLight) const;

    GuitarSpec spec_;
    GuitarCamera camera_;
    GuitarMaterials materials_;
    NoteRenderer noteRenderer_;
    GpuMesh board_, neck_, nut_, frets_, strings_, inlays_, highway_;
    GpuMesh headstock_, truss_, tunerCyl_, tunerDiscs_, tunerKeys_;
    unsigned shadowFbo_ = 0, shadowTex_ = 0;
    unsigned msFbo_ = 0, msColor_ = 0, msDepth_ = 0, resolveFbo_ = 0, resolveTex_ = 0;
    int targetW_ = 0, targetH_ = 0, samples_ = 0;
    glm::mat4 lastViewProj_{1.f};
    int lastW_ = 0, lastH_ = 0;
    bool ready_ = false;
};

}  // namespace gs::scene
