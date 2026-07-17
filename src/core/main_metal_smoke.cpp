#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "../render/Backend.h"
#include <memory>
#include <vector>
#include <cmath>

// Copied from src/main.cpp:447 (pure CPU geometry generation, no GL).
static std::pair<std::vector<Vertex>, std::vector<uint32_t>>
getSphereVert(float radius, int sides, int strips, glm::vec3 color) {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    for (int i = 0; i <= strips; i++) {
        float V = (float)i / (float)strips;
        float phi = V * M_PI;
        for (int u = 0; u <= sides; u++) {
            float U = (float)u / (float)sides;
            float theta = U * (M_PI * 2.0);
            float x = radius * cos(theta) * sin(phi);
            float y = radius * cos(phi);
            float z = radius * sin(theta) * sin(phi);
            vertices.push_back({glm::vec3(x, y, z), color});
        }
    }
    for (int i = 0; i < strips; i++) {
        for (int u = 0; u < sides; u++) {
            uint32_t v0 = i * (sides + 1) + u;
            uint32_t v1 = v0 + 1;
            uint32_t v2 = (i + 1) * (sides + 1) + u;
            uint32_t v3 = v2 + 1;
            indices.push_back(v0); indices.push_back(v1); indices.push_back(v2);
            indices.push_back(v1); indices.push_back(v2); indices.push_back(v3);
        }
    }
    return {vertices, indices};
}

int main() {
    std::unique_ptr<Renderer> r(makeRenderer());
    GLFWwindow* window = static_cast<GLFWwindow*>(r->createWindow(800, 600, "Orbits (Metal render test)"));
    if (!window) return 1;

    auto sphere = getSphereVert(0.2f, 20, 20, glm::vec3(0.6f, 0.6f, 0.6f));
    MeshHandle mesh = r->createInstancedMesh(sphere.first, sphere.second, 16);

    std::vector<PositionScaled> positions = {
        {glm::vec3( 0.0f, 0.0f,  0.0f), 3.0f},
        {glm::vec3( 2.0f, 0.0f,  0.0f), 1.0f},
        {glm::vec3(-2.0f, 0.0f,  0.0f), 1.0f},
        {glm::vec3( 0.0f, 2.0f, -1.0f), 1.5f},
        {glm::vec3( 0.0f,-2.0f,  1.0f), 1.0f},
    };

    glm::mat4 proj = glm::perspective(glm::radians(70.0f), 800.0f / 600.0f, 0.1f, 100.0f);
    glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 2.0f, 6.0f),
                                 glm::vec3(0.0f, 0.0f, 0.0f),
                                 glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 model(1.0f);

    while (!glfwWindowShouldClose(window)) {
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) break;
        r->updateInstances(mesh, positions);
        r->beginFrame(glm::vec3(0.1f, 0.1f, 0.15f));
        r->setMatrices(view, proj, model);
        r->drawInstanced(mesh, (uint32_t)positions.size());
        r->endFrame();
        glfwPollEvents();
    }
    glfwTerminate();
    return 0;
}
