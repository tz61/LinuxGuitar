#!/usr/bin/env bash
# Downloads third-party dependencies (Dear ImGui, GLM). Only needs to run once.
set -euo pipefail
cd "$(dirname "$0")/.."
IMGUI_TAG="v1.92.9b"
if [ ! -f third_party/imgui/imgui.h ]; then
    echo ">> Downloading Dear ImGui ${IMGUI_TAG} ..."
    rm -rf third_party/imgui
    git clone --depth 1 --branch "${IMGUI_TAG}" https://github.com/ocornut/imgui.git third_party/imgui
    rm -rf third_party/imgui/.git
else
    echo ">> Dear ImGui already present, skipping"
fi
GLM_TAG="1.0.1"
if [ ! -f third_party/glm/glm/glm.hpp ]; then
    echo ">> Downloading GLM ${GLM_TAG} ..."
    tmp="$(mktemp -d)"
    git clone --depth 1 --branch "${GLM_TAG}" https://github.com/g-truc/glm.git "${tmp}/glm"
    rm -rf third_party/glm
    mkdir -p third_party/glm
    cp -r "${tmp}/glm/glm" "${tmp}/glm/copying.txt" third_party/glm/  # headers only
    rm -rf "${tmp}"
else
    echo ">> GLM already present, skipping"
fi
