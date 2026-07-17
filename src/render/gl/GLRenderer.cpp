#include "GLRenderer.h"
#include "../Backend.h"

#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>
#include <cstddef>

// NOTE: This backend targets OpenGL 4.3+ (compute shaders) and therefore is
// only built and run on Windows/Linux. It is a behavior-preserving relocation
// of the original main.cpp GL code into the Renderer interface.

void* GLRenderer::createWindow(int w, int h, const char* title) {
    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3); // 4.3 for compute shaders
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    window_ = glfwCreateWindow(w, h, title, nullptr, nullptr);
    if (!window_) return nullptr;
    glfwMakeContextCurrent(window_);
    gladLoadGL((GLADloadfunc)glfwGetProcAddress); // GLAD 2.x loader
    glEnable(GL_DEPTH_TEST);
    return window_;
}

MeshHandle GLRenderer::createInstancedMesh(const std::vector<Vertex>& verts,
                                           const std::vector<uint32_t>& indices,
                                           size_t maxInstances) {
    shader_ = std::make_unique<Shader>("shaders/vshader.glsl", "shaders/fshader.glsl");
    modelLoc_ = glGetUniformLocation(shader_->ID, "model");
    viewLoc_  = glGetUniformLocation(shader_->ID, "view");
    projLoc_  = glGetUniformLocation(shader_->ID, "proj");

    glGenVertexArrays(1, &VAO_);
    glGenBuffers(1, &VBO_);
    glGenBuffers(1, &EBO_);
    glGenBuffers(1, &instanceVBO_);

    glBindVertexArray(VAO_);

    glBindBuffer(GL_ARRAY_BUFFER, VBO_);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(Vertex), verts.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_DYNAMIC_DRAW);

    // per-vertex: location 0 = pos, location 1 = color
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));
    glEnableVertexAttribArray(1);

    // per-instance: location 2 = translation, location 3 = scale
    glBindBuffer(GL_ARRAY_BUFFER, instanceVBO_);
    glBufferData(GL_ARRAY_BUFFER, maxInstances * sizeof(PositionScaled), nullptr, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(PositionScaled), (void*)offsetof(PositionScaled, pos));
    glEnableVertexAttribArray(2);
    glVertexAttribDivisor(2, 1);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(PositionScaled), (void*)offsetof(PositionScaled, scale));
    glEnableVertexAttribArray(3);
    glVertexAttribDivisor(3, 1);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    indexCount_ = static_cast<GLsizei>(indices.size());
    return 1;
}

ComputeHandle GLRenderer::createComputePipeline(size_t bodyCount) {
    glm::ivec3 computeSize(32, 1, 1);
    glm::uvec3 dataSize(static_cast<unsigned int>(bodyCount), 1, 1);
    comp_ = std::make_unique<ComputeShader>("shaders/BodyShader.glsl", computeSize, dataSize);
    dtLoc_ = glGetUniformLocation(comp_->computeProgram, "dt");
    countLoc_ = glGetUniformLocation(comp_->computeProgram, "count");
    return 1;
}

void GLRenderer::uploadBodies(ComputeHandle, const std::vector<Body4>& bodies) {
    glUseProgram(comp_->computeProgram);
    if (countLoc_ != -1)
        glUniform1ui(countLoc_, static_cast<GLuint>(bodies.size()));

    GLuint ssboCurrent;
    glGenBuffers(1, &ssboCurrent);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboCurrent);
    glBufferData(GL_SHADER_STORAGE_BUFFER, bodies.size() * sizeof(Body4), bodies.data(), GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, ssboCurrent);

    GLuint ssboNext;
    glGenBuffers(1, &ssboNext);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboNext);
    glBufferData(GL_SHADER_STORAGE_BUFFER, bodies.size() * sizeof(Body4), bodies.data(), GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, ssboNext);

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    comp_->SSBOList.clear();
    comp_->SSBOList.push_back(ssboCurrent);
    comp_->SSBOList.push_back(ssboNext);

    readback_.resize(bodies.size());
}

const Body4* GLRenderer::stepSimulation(ComputeHandle, float dt, uint32_t count) {
    glUseProgram(comp_->computeProgram);
    if (countLoc_ != -1) glUniform1ui(countLoc_, count);
    if (dtLoc_ != -1)    glUniform1f(dtLoc_, dt);

    comp_->use(); // binds SSBOList[0]/[1], dispatches groupSize, memory barrier

    // read the freshly written "next" buffer back to the CPU
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, comp_->SSBOList[1]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                       readback_.size() * sizeof(Body4), readback_.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    std::swap(comp_->SSBOList[0], comp_->SSBOList[1]); // ping-pong
    return readback_.data();
}

void GLRenderer::updateInstances(MeshHandle, const std::vector<PositionScaled>& inst) {
    glBindBuffer(GL_ARRAY_BUFFER, instanceVBO_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, inst.size() * sizeof(PositionScaled), inst.data());
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GLRenderer::beginFrame(glm::vec3 clearColor) {
    glClearColor(clearColor.r, clearColor.g, clearColor.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void GLRenderer::setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) {
    view_ = view; proj_ = proj; model_ = model;
}

void GLRenderer::setWireframe(bool on) {
    glPolygonMode(GL_FRONT_AND_BACK, on ? GL_LINE : GL_FILL);
}

void GLRenderer::drawInstanced(MeshHandle, uint32_t instanceCount) {
    glUseProgram(shader_->ID);
    glUniformMatrix4fv(modelLoc_, 1, GL_FALSE, glm::value_ptr(model_));
    glUniformMatrix4fv(viewLoc_,  1, GL_FALSE, glm::value_ptr(view_));
    glUniformMatrix4fv(projLoc_,  1, GL_FALSE, glm::value_ptr(proj_));
    glBindVertexArray(VAO_);
    glDrawElementsInstanced(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr,
                            static_cast<GLsizei>(instanceCount));
    glBindVertexArray(0);
}

void GLRenderer::endFrame() {
    glfwSwapBuffers(window_);
}

Renderer* makeRenderer() { return new GLRenderer(); }
