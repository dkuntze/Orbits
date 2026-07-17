#ifndef ORBITS_METAL_RENDERER_H
#define ORBITS_METAL_RENDERER_H

#include "../Renderer.h"

// Implemented in MetalRenderer.mm. Uses an opaque impl pointer so this header
// stays pure C++ and can be included by core code.
class MetalRenderer : public Renderer {
public:
    MetalRenderer();
    ~MetalRenderer() override;

    void*      createWindow(int w, int h, const char* title) override;
    MeshHandle createInstancedMesh(const std::vector<Vertex>&, const std::vector<uint32_t>&, size_t) override;
    ComputeHandle createComputePipeline(size_t bodyCount) override;
    void          uploadBodies(ComputeHandle, const std::vector<Body4>&) override;
    const Body4*  stepSimulation(ComputeHandle, float dt, uint32_t count) override;
    void          updateInstances(MeshHandle, const std::vector<PositionScaled>&) override;
    void          beginFrame(glm::vec3 clearColor) override;
    void          setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) override;
    void          setWireframe(bool) override;
    void          drawInstanced(MeshHandle, uint32_t instanceCount) override;
    void          endFrame() override;

private:
    struct Impl;
    Impl* impl_;
};

#endif
