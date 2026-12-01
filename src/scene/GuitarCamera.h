#pragma once
// Perspective camera for the guitar scene (coordinates: see GuitarGeometry.h). Yaw 0 looks down the neck (+Z, from the
// nut toward the body); yaw 90 looks across it (+X, from the low E side). Negative pitch looks down.
#include <glm/glm.hpp>

namespace gs::scene {

struct GuitarCamera {
    glm::vec3 position{0.f, 3.5f, -2.f};  // cm
    float yawDeg = 0.f;
    float pitchDeg = -20.f;
    float fovDeg = 45.f;  // vertical
    float nearPlane = 0.1f, farPlane = 100.f;

    glm::vec3 forward() const;
    glm::mat4 view() const;
    glm::mat4 projection(float aspect) const;
    // Moves the camera back along its line of sight, keeping its angles, so it looks at `target` and a stretch `span`
    // (cm) wide there fills the view's width
    void frame(const glm::vec3& target, float span, float aspect);

    // Near the player end, a little above the fretboard, looking along the neck with a slight tilt
    static GuitarCamera alongNeck();
    // From the low E side, looking across the neck at a low angle (headstock on the left)
    static GuitarCamera acrossNeck();
};

}  // namespace gs::scene
