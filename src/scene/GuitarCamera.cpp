#include "scene/GuitarCamera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace gs::scene {

glm::vec3 GuitarCamera::forward() const {
    const float yaw = glm::radians(yawDeg), pitch = glm::radians(std::clamp(pitchDeg, -89.f, 89.f));
    return glm::normalize(glm::vec3(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)));
}

glm::mat4 GuitarCamera::view() const { return glm::lookAt(position, position + forward(), glm::vec3(0.f, 1.f, 0.f)); }

glm::mat4 GuitarCamera::projection(float aspect) const {
    return glm::perspective(glm::radians(std::clamp(fovDeg, 5.f, 150.f)), std::max(0.01f, aspect), nearPlane, farPlane);
}

void GuitarCamera::frame(const glm::vec3& target, float span, float aspect) {
    const float halfAcross = std::atan(std::tan(glm::radians(std::clamp(fovDeg, 5.f, 150.f)) * 0.5f) * std::max(0.1f, aspect));
    position = target - forward() * (0.5f * span / std::tan(halfAcross));
}

GuitarCamera GuitarCamera::alongNeck() {
    GuitarCamera c;
    c.position = {0.f, 3.5f, -2.f};  // just behind the nut, which stays out of the picture
    c.yawDeg = 0.f;
    c.pitchDeg = -20.f;
    return c;
}

GuitarCamera GuitarCamera::acrossNeck() {
    GuitarCamera c;
    c.position = {-10.5f, 4.f, 9.f};
    c.yawDeg = 90.f;
    c.pitchDeg = -20.f;
    return c;
}

}  // namespace gs::scene
