#include "scene/GpuMesh.h"

#include <cstddef>

#include "scene/GlFunctions.h"

namespace gs::scene {

GpuMesh uploadMesh(const Mesh& mesh, const std::vector<Instance>& instances) {
    GpuMesh g;
    gl::GenVertexArrays(1, &g.vao);
    gl::BindVertexArray(g.vao);
    gl::GenBuffers(1, &g.vbo);
    gl::BindBuffer(GL_ARRAY_BUFFER, g.vbo);
    gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh.vertices.size() * sizeof(Vertex)), mesh.vertices.data(), GL_STATIC_DRAW);
    gl::EnableVertexAttribArray(0);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsetof(Vertex, pos));
    gl::EnableVertexAttribArray(1);
    gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsetof(Vertex, normal));
    gl::EnableVertexAttribArray(2);
    gl::VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)offsetof(Vertex, uv));
    gl::GenBuffers(1, &g.ibo);
    gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    gl::BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(mesh.indices.size() * sizeof(uint32_t)), mesh.indices.data(), GL_STATIC_DRAW);
    gl::GenBuffers(1, &g.inst);
    gl::BindBuffer(GL_ARRAY_BUFFER, g.inst);
    gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(instances.size() * sizeof(Instance)), instances.data(), GL_STATIC_DRAW);
    for (int c = 0; c < 4; ++c) {  // model matrix, one column per attribute
        gl::EnableVertexAttribArray(3 + c);
        gl::VertexAttribPointer(3 + c, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (const void*)(offsetof(Instance, model) + sizeof(glm::vec4) * c));
        gl::VertexAttribDivisor(3 + c, 1);
    }
    gl::EnableVertexAttribArray(7);
    gl::VertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (const void*)offsetof(Instance, params));
    gl::VertexAttribDivisor(7, 1);
    gl::EnableVertexAttribArray(8);
    gl::VertexAttribPointer(8, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (const void*)offsetof(Instance, color));
    gl::VertexAttribDivisor(8, 1);
    gl::BindVertexArray(0);
    g.indexCount = (int)mesh.indices.size();
    g.instanceCount = (int)instances.size();
    return g;
}

void setInstances(GpuMesh& m, const std::vector<Instance>& instances) {
    if (!m.inst) return;
    gl::BindBuffer(GL_ARRAY_BUFFER, m.inst);
    gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(instances.size() * sizeof(Instance)), instances.data(), GL_STREAM_DRAW);
    m.instanceCount = (int)instances.size();
}

void drawMesh(const GpuMesh& m) {
    if (!m.vao || !m.indexCount || !m.instanceCount) return;
    gl::BindVertexArray(m.vao);
    gl::DrawElementsInstanced(GL_TRIANGLES, m.indexCount, GL_UNSIGNED_INT, nullptr, m.instanceCount);
}

void destroyMesh(GpuMesh& m) {
    if (m.vao) gl::DeleteVertexArrays(1, &m.vao);
    for (unsigned* b : {&m.vbo, &m.ibo, &m.inst})
        if (*b) gl::DeleteBuffers(1, b);
    m = GpuMesh{};
}

}  // namespace gs::scene
