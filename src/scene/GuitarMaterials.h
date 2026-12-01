#pragma once
// Shaders and materials for the guitar scene: rosewood fretboard, satin maple neck, polished nickel frets, plain steel
// and nickel-wound strings, pearloid inlays, a bone nut; and for the notes: glossy coloured tiles with a little glow,
// the dark highway beyond the neck, lane lines, and soft glow sprites. One lighting model: ambient sky light, a
// directional key light with soft shadows (shadow map), a cool fill light, Blinn-Phong highlights and, for the metal,
// a simple studio reflection; tone-mapped to sRGB. Needs a current GL context.
#include <glm/glm.hpp>

#include <string>

namespace gs::scene {

enum class Material : int { Rosewood = 0, Maple, FretMetal, String, Pearl, Bone, Note, Highway, Line };

class GuitarMaterials {
public:
    bool init(std::string& err);
    void release();
    // Shadow-map pass: depth only, from the light
    void beginDepth(const glm::mat4& lightViewProj, float boardRadius);
    // Image pass. The shadow map must be bound to texture unit `shadowUnit`.
    void beginLit(const glm::mat4& viewProj, const glm::mat4& lightViewProj, const glm::vec3& camPos, const glm::vec3& lightDir,
                  int shadowUnit, float shadowTexel, float boardRadius);
    void setMaterial(Material m);
    // Strings that light up in their colour (0 = not at all); during the image pass
    // and strings dimmed (0 = not at all, 1 = fully)
    void setStringGlow(const float glow[6], const glm::vec3 colors[6], const float dim[6]);
    // Glow sprites: camera-facing, additive
    void beginGlow(const glm::mat4& viewProj, const glm::vec3& camRight, const glm::vec3& camUp);

private:
    unsigned lit_ = 0, depth_ = 0, glow_ = 0;
    int litViewProj_ = -1, litLightViewProj_ = -1, litRadius_ = -1, litMaterial_ = -1, litCamPos_ = -1, litLightDir_ = -1,
        litShadow_ = -1, litTexel_ = -1, litStringGlow_ = -1, litStringColor_ = -1, litStringDim_ = -1;
    int depthViewProj_ = -1, depthRadius_ = -1;
    int glowViewProj_ = -1, glowRight_ = -1, glowUp_ = -1;
};

}  // namespace gs::scene
