#ifndef ORBITS_RENDERER_H
#define ORBITS_RENDERER_H

#include <cstdint>
#include <cstddef>
#include <vector>
#include <glm/glm.hpp>

// Canonical Body4 lives in the core (used by all physics code); the GPU-side
// MSL/GLSL structs mirror its 48-byte layout (float4 pos, float4 vel, float
// mass + 12 bytes padding). Body.h carries the static_assert(sizeof == 48).
#include "core/Body.h"

struct Vertex {
    glm::vec3 pos;
    glm::vec3 color;
};

struct PositionScaled {
    glm::vec3 pos;
    float scale;
};

static_assert(sizeof(glm::vec4) == 16, "vec4 must be 16 bytes");

// Opaque, backend-owned resource handles.
using MeshHandle = uint32_t;
using ComputeHandle = uint32_t;

struct Renderer {
    virtual void*      createWindow(int w, int h, const char* title) = 0; // returns GLFWwindow*
    virtual MeshHandle createInstancedMesh(const std::vector<Vertex>& verts,
                                           const std::vector<uint32_t>& indices,
                                           size_t maxInstances) = 0;
    virtual ComputeHandle createComputePipeline(size_t bodyCount) = 0;
    virtual void          uploadBodies(ComputeHandle, const std::vector<Body4>&) = 0;
    virtual const Body4*  stepSimulation(ComputeHandle, float dt, uint32_t count) = 0;
    virtual void          updateInstances(MeshHandle, const std::vector<PositionScaled>&) = 0;
    virtual void          beginFrame(glm::vec3 clearColor) = 0;
    virtual void          setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) = 0;
    virtual void          setWireframe(bool) = 0;
    virtual void          drawInstanced(MeshHandle, uint32_t instanceCount) = 0;
    virtual void          endFrame() = 0;
    virtual ~Renderer() = default;
};

#endif
