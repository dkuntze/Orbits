#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "../render/Backend.h"
#include <memory>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstring>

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

// A representative body set: heavy fixed primary at origin, a secondary, and
// satellites on circular orbits. >32 bodies exercises multiple threadgroups.
static std::vector<Body4> makeBodies() {
    std::vector<Body4> bodies;
    Body4 primary{}; primary.pos = glm::vec4(0.0f); primary.vel = glm::vec4(0.0f); primary.mass = 1.0f;
    bodies.push_back(primary);
    Body4 secondary{}; secondary.pos = glm::vec4(20.0f, 0.0f, 0.0f, 0.0f);
    secondary.vel = glm::vec4(0.0f, 0.0f, 0.2236068f, 0.0f); secondary.mass = 0.1f;
    bodies.push_back(secondary);
    for (int i = 0; i < 62; i++) {
        float r = 2.0f + 0.1f * i;
        float ang = 0.3f * i;
        float v = std::sqrt(1.0f / r); // circular orbital velocity around primary
        Body4 b{};
        b.pos = glm::vec4(r * std::cos(ang), 0.0f, r * std::sin(ang), 0.0f);
        b.vel = glm::vec4(-v * std::sin(ang), 0.0f, v * std::cos(ang), 0.0f);
        b.mass = 0.01f;
        bodies.push_back(b);
    }
    return bodies;
}

static bool finite3(const glm::vec4& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Headless numerical check: prove the compute kernel + Body4 layout are correct.
static int runCheck(Renderer* r) {
    std::vector<Body4> bodies = makeBodies();
    uint32_t count = (uint32_t)bodies.size();
    ComputeHandle comp = r->createComputePipeline("src/render/metal/shaders/integrate.metal", bodies.size());
    r->uploadBodies(comp, bodies);

    glm::vec4 primaryStart = bodies[0].pos;
    glm::vec4 sat10Start = bodies[10].pos;
    const Body4* out = nullptr;
    const float dt = 0.0005f;
    const int steps = 2000;
    for (int s = 0; s < steps; s++) out = r->stepSimulation(comp, dt, count);

    int nonFinite = 0;
    float maxR = 0.0f;
    for (uint32_t i = 0; i < count; i++) {
        if (!finite3(out[i].pos) || !finite3(out[i].vel)) nonFinite++;
        maxR = std::max(maxR, glm::length(glm::vec3(out[i].pos)));
    }
    float primaryDrift = glm::length(glm::vec3(out[0].pos - primaryStart));
    float sat10Move    = glm::length(glm::vec3(out[10].pos - sat10Start));

    printf("=== compute check after %d steps (dt=%.5f, %u bodies) ===\n", steps, dt, count);
    printf("non-finite bodies : %d  (expect 0)\n", nonFinite);
    printf("max radius        : %.4f  (expect bounded, not huge)\n", maxR);
    printf("primary drift     : %.6f  (expect ~0, body 0 is fixed)\n", primaryDrift);
    printf("satellite[10] move: %.6f  (expect > 0, it orbits)\n", sat10Move);
    printf("sat[10] pos       : (%.4f, %.4f, %.4f)\n", out[10].pos.x, out[10].pos.y, out[10].pos.z);

    bool pass = (nonFinite == 0) && (maxR < 1e4f) && (primaryDrift < 1e-5f) && (sat10Move > 1e-4f);
    printf("RESULT: %s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 2;
}

int main(int argc, char** argv) {
    std::unique_ptr<Renderer> r(makeRenderer());
    GLFWwindow* window = static_cast<GLFWwindow*>(r->createWindow(800, 600, "Orbits (Metal compute test)"));
    if (!window) return 1;

    if (argc > 1 && strcmp(argv[1], "check") == 0) {
        return runCheck(r.get());
    }

    // Visual loop: bodies orbit, Z/X change dt.
    auto sphere = getSphereVert(0.2f, 16, 16, glm::vec3(0.7f, 0.7f, 0.8f));
    std::vector<Body4> bodies = makeBodies();
    uint32_t count = (uint32_t)bodies.size();
    MeshHandle mesh = r->createInstancedMesh(sphere.first, sphere.second, bodies.size());
    ComputeHandle comp = r->createComputePipeline("src/render/metal/shaders/integrate.metal", bodies.size());
    r->uploadBodies(comp, bodies);

    glm::mat4 proj = glm::perspective(glm::radians(70.0f), 800.0f / 600.0f, 0.1f, 500.0f);
    glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 30.0f, 40.0f),
                                 glm::vec3(0.0f, 0.0f, 0.0f),
                                 glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 model(1.0f);
    float dt = 0.0005f;

    while (!glfwWindowShouldClose(window)) {
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) break;
        if (glfwGetKey(window, GLFW_KEY_Z) == GLFW_PRESS) dt += 0.00001f;
        if (glfwGetKey(window, GLFW_KEY_X) == GLFW_PRESS) dt -= 0.00001f;

        const Body4* out = r->stepSimulation(comp, dt, count);
        std::vector<PositionScaled> positions(count);
        for (uint32_t i = 0; i < count; i++) {
            glm::vec3 p = glm::vec3(out[i].pos);
            positions[i] = PositionScaled{p, i < 2 ? out[i].mass * 20.0f : out[i].mass * 20.0f + 0.3f};
        }
        r->updateInstances(mesh, positions);
        r->beginFrame(glm::vec3(0.05f, 0.05f, 0.08f));
        r->setMatrices(view, proj, model);
        r->drawInstanced(mesh, count);
        r->endFrame();
        glfwPollEvents();
    }
    glfwTerminate();
    return 0;
}
