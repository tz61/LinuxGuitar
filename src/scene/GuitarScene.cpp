#include "scene/GuitarScene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

#include "scene/GlFunctions.h"

namespace gs::scene {

namespace {

constexpr int kShadowSize = 2048;
constexpr int kShadowUnit = 1;  // texture unit for the shadow map (unit 0 belongs to the UI)

// The GL state the UI renderer relies on, saved before drawing the scene and put back afterwards
struct SavedState {
    GLint drawFbo = 0, readFbo = 0, program = 0, vao = 0, arrayBuffer = 0, activeTex = 0, tex1 = 0;
    GLint blendSrcRgb = 0, blendDstRgb = 0, blendSrcA = 0, blendDstA = 0;
    GLint viewport[4] = {0, 0, 0, 0};
    GLfloat clear[4] = {0, 0, 0, 0};
    GLboolean depth = 0, blend = 0, cull = 0, scissor = 0, polyOffset = 0, depthMask = 1;
    void save() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
        gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex1);
        gl::ActiveTexture((GLenum)activeTex);
        glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        depth = glIsEnabled(GL_DEPTH_TEST);
        blend = glIsEnabled(GL_BLEND);
        cull = glIsEnabled(GL_CULL_FACE);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        polyOffset = glIsEnabled(GL_POLYGON_OFFSET_FILL);
    }
    void restore() const {
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)drawFbo);
        gl::BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)readFbo);
        gl::UseProgram((GLuint)program);
        gl::BindVertexArray((GLuint)vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, (GLuint)arrayBuffer);
        gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
        glBindTexture(GL_TEXTURE_2D, (GLuint)tex1);
        gl::ActiveTexture((GLenum)activeTex);
        gl::BlendFuncSeparate((GLenum)blendSrcRgb, (GLenum)blendDstRgb, (GLenum)blendSrcA, (GLenum)blendDstA);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        glDepthMask(depthMask);
        auto set = [](GLenum cap, GLboolean on) { on ? glEnable(cap) : glDisable(cap); };
        set(GL_DEPTH_TEST, depth);
        set(GL_BLEND, blend);
        set(GL_CULL_FACE, cull);
        set(GL_SCISSOR_TEST, scissor);
        set(GL_POLYGON_OFFSET_FILL, polyOffset);
    }
};

}  // namespace

GuitarScene::GuitarScene() : camera_(GuitarCamera::alongNeck()) {}

GuitarScene::~GuitarScene() = default;  // release() is called by the owner while the GL context is current

bool GuitarScene::init(std::string& err) {
    if (ready_) return true;
    if (!gl::load()) {
        err = "OpenGL 3.3 functions are missing";
        return false;
    }
    SavedState saved;
    saved.save();
    if (!materials_.init(err)) {
        saved.restore();
        return false;
    }
    const Instance one;  // static parts: drawn once, where they were built
    board_ = uploadMesh(makeFretboard(spec_), {one});
    neck_ = uploadMesh(makeNeck(spec_), {one});
    nut_ = uploadMesh(makeNut(spec_), {one});
    frets_ = uploadMesh(makeUnitFret(12, 48), fretInstances(spec_));
    strings_ = uploadMesh(makeUnitCylinder(16), stringInstances(spec_));
    inlays_ = uploadMesh(makeUnitDisc(32), inlayInstances(spec_));
    {
        Instance gloss;  // params.x = 1: the headstock's glossy amber finish
        gloss.params = {1.f, 0.f, 0.f, 0.f};
        headstock_ = uploadMesh(makeHeadstock(spec_), {gloss});
    }
    {
        Instance dark;  // the truss rod cover: black plastic
        dark.color = {0.012f, 0.012f, 0.014f, 1.f};
        truss_ = uploadMesh(makeTrussCover(spec_), {dark});
    }
    tunerCyl_ = uploadMesh(makeUnitCylinder(20), tunerCylinderInstances(spec_));
    tunerDiscs_ = uploadMesh(makeUnitDisc(32), tunerDiscInstances(spec_));
    tunerKeys_ = uploadMesh(makeUnitRoundedBox(6, 0.5f), tunerKeyInstances(spec_));
    {  // the highway: a dark surface beyond the fretboard's treble edge, a little below its face, from the nut on
        Instance h;
        const float x0 = 1.f, x1 = 300.f, z0 = -0.5f, z1 = boardEndZ(spec_) + 150.f;  // fades out with distance
        h.model = glm::scale(glm::translate(glm::mat4(1.f), {0.5f * (x0 + x1), NoteAnimator::kHighwayY - 0.01f, 0.5f * (z0 + z1)}),
                             {0.5f * (x1 - x0), 1.f, 0.5f * (z1 - z0)});
        highway_ = uploadMesh(makeUnitQuad(), {h});
    }
    noteRenderer_.init();

    // Shadow map: a depth texture the light's view is rendered into
    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl::GenFramebuffers(1, &shadowFbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool shadowOk = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    samples_ = std::clamp((int)maxSamples, 0, 4);
    saved.restore();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (!shadowOk) {
        err = "the shadow map framebuffer is incomplete";
        release();
        return false;
    }
    ready_ = true;
    return true;
}

void GuitarScene::release() {
    for (GpuMesh* m : {&board_, &neck_, &nut_, &frets_, &strings_, &inlays_, &highway_, &headstock_, &truss_, &tunerCyl_, &tunerDiscs_, &tunerKeys_})
        destroyMesh(*m);
    noteRenderer_.release();
    if (shadowFbo_) gl::DeleteFramebuffers(1, &shadowFbo_);
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    shadowFbo_ = shadowTex_ = 0;
    releaseTargets();
    materials_.release();
    ready_ = false;
}

void GuitarScene::drawAll(bool lit) {
    auto with = [&](Material mat, const GpuMesh& m) {
        if (lit) materials_.setMaterial(mat);
        drawMesh(m);
    };
    with(Material::Maple, neck_);
    if (lit) materials_.setMaterial(Material::Maple);
    drawMesh(headstock_);
    with(Material::Rosewood, board_);
    with(Material::Pearl, inlays_);
    with(Material::Bone, nut_);
    with(Material::Note, truss_);
    with(Material::FretMetal, frets_);
    drawMesh(tunerCyl_);
    drawMesh(tunerDiscs_);
    drawMesh(tunerKeys_);
    with(Material::String, strings_);
}

bool GuitarScene::ensureTargets(int w, int h) {
    if (w == targetW_ && h == targetH_ && msFbo_) return true;
    releaseTargets();
    gl::GenRenderbuffers(1, &msColor_);
    gl::BindRenderbuffer(GL_RENDERBUFFER, msColor_);
    gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_RGBA8, w, h);
    gl::GenRenderbuffers(1, &msDepth_);
    gl::BindRenderbuffer(GL_RENDERBUFFER, msDepth_);
    gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_DEPTH_COMPONENT24, w, h);
    gl::GenFramebuffers(1, &msFbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, msFbo_);
    gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColor_);
    gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msDepth_);
    bool ok = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenTextures(1, &resolveTex_);
    glBindTexture(GL_TEXTURE_2D, resolveTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl::GenFramebuffers(1, &resolveFbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTex_, 0);
    ok = ok && gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gl::BindRenderbuffer(GL_RENDERBUFFER, 0);
    if (!ok) {
        releaseTargets();
        return false;
    }
    targetW_ = w;
    targetH_ = h;
    return true;
}

void GuitarScene::releaseTargets() {
    if (msFbo_) gl::DeleteFramebuffers(1, &msFbo_);
    if (resolveFbo_) gl::DeleteFramebuffers(1, &resolveFbo_);
    if (msColor_) gl::DeleteRenderbuffers(1, &msColor_);
    if (msDepth_) gl::DeleteRenderbuffers(1, &msDepth_);
    if (resolveTex_) glDeleteTextures(1, &resolveTex_);
    msFbo_ = resolveFbo_ = msColor_ = msDepth_ = resolveTex_ = 0;
    targetW_ = targetH_ = 0;
}

// Orthographic view from the light that just covers the neck
glm::mat4 GuitarScene::lightViewProj(const glm::vec3& toLight) const {
    const glm::vec3 lo(-8.f, -8.f, -24.f), hi(8.f, 2.f, boardEndZ(spec_) + 3.f);  // the neck and the headstock
    const glm::vec3 c = 0.5f * (lo + hi);
    const glm::vec3 up = std::fabs(toLight.y) > 0.95f ? glm::vec3(0.f, 0.f, 1.f) : glm::vec3(0.f, 1.f, 0.f);
    const glm::mat4 view = glm::lookAt(c + toLight * 80.f, c, up);
    glm::vec3 mn(1e9f), mx(-1e9f);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 corner((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
        const glm::vec3 v(view * glm::vec4(corner, 1.f));
        mn = glm::min(mn, v);
        mx = glm::max(mx, v);
    }
    return glm::ortho(mn.x, mx.x, mn.y, mx.y, -mx.z - 1.f, -mn.z + 1.f) * view;
}

unsigned GuitarScene::render(int width, int height, const NoteFrame* notes) {
    if (!ready_ || width < 8 || height < 8) return 0;
    SavedState saved;
    saved.save();
    if (!ensureTargets(width, height)) {
        saved.restore();
        return 0;
    }
    const glm::vec3 toLight = glm::normalize(glm::vec3(-0.45f, 1.f, -0.35f));  // above, from the player's side
    const glm::mat4 lightVP = lightViewProj(toLight);
    const glm::mat4 view = camera_.view();
    const glm::mat4 viewProj = camera_.projection((float)width / (float)height) * view;
    if (notes) noteRenderer_.update(*notes, camera_.position);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);

    // 1. Shadow map
    gl::BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, kShadowSize, kShadowSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.f);
    materials_.beginDepth(lightVP, spec_.boardRadius);
    drawAll(false);
    if (notes) noteRenderer_.drawShadowCasters();
    glDisable(GL_POLYGON_OFFSET_FILL);

    // 2. The image, multisampled
    gl::BindFramebuffer(GL_FRAMEBUFFER, msFbo_);
    glViewport(0, 0, width, height);
    glClearColor(0.055f, 0.058f, 0.07f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl::ActiveTexture(GL_TEXTURE0 + kShadowUnit);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    materials_.beginLit(viewProj, lightVP, camera_.position, toLight, kShadowUnit, 1.f / kShadowSize, spec_.boardRadius);
    static const float kNoGlow[6] = {0, 0, 0, 0, 0, 0};
    static const glm::vec3 kNoColour[6] = {};
    materials_.setStringGlow(notes ? notes->stringGlow : kNoGlow, notes ? notes->stringColor : kNoColour, notes ? notes->stringDim : kNoGlow);
    drawAll(true);
    if (notes) {
        materials_.setMaterial(Material::Highway);
        drawMesh(highway_);
        noteRenderer_.drawLit(materials_);
        const glm::vec3 right(view[0][0], view[1][0], view[2][0]), up(view[0][1], view[1][1], view[2][1]);
        noteRenderer_.drawGlows(materials_, viewProj, right, up);
    }

    // 3. Resolve into the texture the UI shows
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER, msFbo_);
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    gl::BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    saved.restore();
    lastViewProj_ = viewProj;
    lastW_ = width;
    lastH_ = height;
    return resolveTex_;
}

bool GuitarScene::projectToImage(const glm::vec3& world, glm::vec2& px) const {
    if (lastW_ <= 0) return false;
    const glm::vec4 c = lastViewProj_ * glm::vec4(world, 1.f);
    if (c.w <= 1e-4f) return false;
    px = {(c.x / c.w * 0.5f + 0.5f) * (float)lastW_, (0.5f - c.y / c.w * 0.5f) * (float)lastH_};
    return true;
}

}  // namespace gs::scene
