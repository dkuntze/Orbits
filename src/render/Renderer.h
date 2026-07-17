#ifndef ORBITS_RENDERER_H
#define ORBITS_RENDERER_H

#include <cstdint>
#include <cstddef>
#include <vector>
#include <glm/glm.hpp>

struct Vertex {
    glm::vec3 pos;
    glm::vec3 color;
};

struct PositionScaled {
    glm::vec3 pos;
    float scale;
};

// Binary layout MUST match MSL/GLSL: float4 pos, float4 vel, float mass + pad.
struct Body4 {
    glm::vec4 pos;
    glm::vec4 vel;
    float mass;
    float _pad0 = 0.0f;
    float _pad1 = 0.0f;
    float _pad2 = 0.0f;
};
static_assert(sizeof(Body4) == 48, "Body4 must be 48 bytes to match GPU layout");
static_assert(sizeof(glm::vec4) == 16, "vec4 must be 16 bytes");

// Opaque, backend-owned resource handles.
using MeshHandle = uint32_t;
using ComputeHandle = uint32_t;

struct Renderer {
    virtual void*      createWindow(int w, int h, const char* title) = 0; // returns GLFWwindow*
    virtual MeshHandle createInstancedMesh(const std::vector<Vertex>& verts,
                                           const std::vector<uint32_t>& indices,
                                           size_t maxInstances) = 0;
    virtual ComputeHandle createComputePipeline(const char* shaderPath, size_t bodyCount) = 0;
    virtual void          uploadBodies(ComputeHandle, const std::vector<Body4>&) = 0;
    virtual const Body4*  stepSimulation(ComputeHandle, float dt, uint32_t count) = 0;
    virtual void          updateInstances(MeshHandle, const std::vector<PositionScaled>&) = 0;
    virtual void          beginFrame(glm::vec3 clearColor) = 0;
    virtual void          setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) = 0;
    virtual void          drawInstanced(MeshHandle, uint32_t instanceCount) = 0;
    virtual void          endFrame() = 0;
    virtual ~Renderer() = default;
};

#endif
