#pragma once
// A mesh on the GPU: vertex and index buffers plus a buffer of instances, so one draw call draws every copy. The
// buffers are made once; moving parts refill their instance buffer each frame. Needs a current GL context.
#include <vector>

#include "scene/GuitarGeometry.h"

namespace gs::scene {

struct GpuMesh {
    unsigned vao = 0, vbo = 0, ibo = 0, inst = 0;
    int indexCount = 0, instanceCount = 0;
};

GpuMesh uploadMesh(const Mesh& mesh, const std::vector<Instance>& instances);
void setInstances(GpuMesh& m, const std::vector<Instance>& instances);
void drawMesh(const GpuMesh& m);
void destroyMesh(GpuMesh& m);

}  // namespace gs::scene
