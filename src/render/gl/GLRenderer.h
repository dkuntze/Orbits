#ifndef ORBITS_GL_RENDERER_H
#define ORBITS_GL_RENDERER_H

#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <memory>
#include <vector>

#include "../Renderer.h"
#include "Shader.h"
#include "ComputeShader.h"

// OpenGL 4.3+ backend (Windows/Linux). Mirrors MetalRenderer's method set.
class GLRenderer : public Renderer {
public:
    GLRenderer() = default;
    ~GLRenderer() override = default;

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
    GLFWwindow* window_ = nullptr;

    std::unique_ptr<Shader> shader_;
    GLuint VAO_ = 0, VBO_ = 0, EBO_ = 0, instanceVBO_ = 0;
    GLsizei indexCount_ = 0;
    GLint modelLoc_ = -1, viewLoc_ = -1, projLoc_ = -1;

    std::unique_ptr<ComputeShader> comp_;
    GLint countLoc_ = -1, dtLoc_ = -1;
    std::vector<Body4> readback_;

    glm::mat4 view_{1.0f}, proj_{1.0f}, model_{1.0f};
};

#endif
