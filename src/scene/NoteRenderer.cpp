#include "scene/NoteRenderer.h"

#include <algorithm>

#include "scene/GlFunctions.h"

namespace gs::scene {

void NoteRenderer::init() {
    boxes_ = uploadMesh(makeUnitRoundedBox(6, 0.35f), {});
    rings_ = uploadMesh(makeUnitRing(40, 0.74f), {});
    lines_ = uploadMesh(makeUnitQuad(), {});
    glows_ = uploadMesh(makeUnitQuad(), {});
}

void NoteRenderer::release() {
    for (GpuMesh* m : {&boxes_, &rings_, &lines_, &glows_}) destroyMesh(*m);
}

void NoteRenderer::update(const NoteFrame& frame, const glm::vec3& camPos) {
    sorted_ = frame.boxes;
    auto dist = [&](const Instance& in) { return glm::length(glm::vec3(in.model[3]) - camPos); };
    std::sort(sorted_.begin(), sorted_.end(), [&](const Instance& a, const Instance& b) { return dist(a) > dist(b); });
    setInstances(boxes_, sorted_);
    setInstances(rings_, frame.rings);
    setInstances(lines_, frame.lines);
    setInstances(glows_, frame.glows);
}

void NoteRenderer::drawShadowCasters() { drawMesh(boxes_); }

void NoteRenderer::drawLit(GuitarMaterials& mat) {
    glEnable(GL_BLEND);
    gl::BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);  // keep the image opaque
    glDepthMask(GL_FALSE);
    mat.setMaterial(Material::Line);
    drawMesh(lines_);
    mat.setMaterial(Material::Note);
    drawMesh(rings_);
    glDepthMask(GL_TRUE);
    drawMesh(boxes_);
    glDisable(GL_BLEND);
}

void NoteRenderer::drawGlows(GuitarMaterials& mat, const glm::mat4& viewProj, const glm::vec3& camRight, const glm::vec3& camUp) {
    if (!glows_.instanceCount) return;
    mat.beginGlow(viewProj, camRight, camUp);
    glEnable(GL_BLEND);
    gl::BlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);  // added light
    glDepthMask(GL_FALSE);
    drawMesh(glows_);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

}  // namespace gs::scene
