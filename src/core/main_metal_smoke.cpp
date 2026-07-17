#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "../render/Backend.h"
#include <memory>

int main() {
    std::unique_ptr<Renderer> r(makeRenderer());
    GLFWwindow* window = static_cast<GLFWwindow*>(r->createWindow(800, 600, "Orbits (Metal smoke test)"));
    if (!window) return 1;
    while (!glfwWindowShouldClose(window)) {
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) break;
        r->beginFrame(glm::vec3(0.1f, 0.1f, 0.15f));
        r->endFrame();
        glfwPollEvents();
    }
    glfwTerminate();
    return 0;
}
