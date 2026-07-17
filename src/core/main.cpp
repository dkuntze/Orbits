#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <iostream>
#include <fstream>
#include <vector>
#include <memory>
#include <cmath>
#include <cstdlib>

#include "../render/Backend.h"
#include "Camera3.h"
#include "OrbitPopulator.h"
#include "OrbitTracker.h"
#include "FocusBody.h"
#include "Body.h"
#include "Constants.h"

// ---- window / input globals (shared with the GLFW callbacks) ----
const unsigned int SCR_WIDTH = 600;
const unsigned int SCR_HEIGHT = 600;

float yaw = 0.0;
float pitch = 0.0;
bool firstMouse = true;
float lastX = SCR_WIDTH / 2;
float lastY = SCR_HEIGHT / 2;
Camera3D camera = Camera3D(glm::vec3(0.0f, 0.0f, 2.0f), 0.005f);

float dt = 0.0005;

glm::mat4 pMat = glm::perspective(glm::radians(70.0f), 1.0f, 0.1f, 100.0f);

void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    if (height == 0) height = 1;
    pMat = glm::perspective(glm::radians(70.0f),
                            static_cast<float>(width) / static_cast<float>(height), 0.1f, 100.0f);
}

void mouse_callback(GLFWwindow* window, double xpos, double ypos)
{
    if (firstMouse)
    {
        lastX = xpos;
        lastY = ypos;
        firstMouse = false;
    }

    float xoffset = xpos - lastX;
    float yoffset = lastY - ypos;
    lastX = xpos;
    lastY = ypos;

    float sensitivity = 0.1f;
    xoffset *= sensitivity;
    yoffset *= sensitivity;

    yaw += xoffset;
    pitch += yoffset;

    if (pitch > 89.0f) pitch = 89.0f;
    if (pitch < -89.0f) pitch = -89.0f;

    glm::vec3 direction;
    direction.x = cos(glm::radians(yaw)) * cos(glm::radians(pitch));
    direction.y = sin(glm::radians(pitch));
    direction.z = sin(glm::radians(yaw)) * cos(glm::radians(pitch));
    camera.setCameraFront(glm::normalize(direction));
}

// ---- CPU geometry (no GPU calls) ----
std::pair<std::vector<Vertex>, std::vector<unsigned int>>
getSphereVert(float radius, int sides, int strips, glm::vec3 color)
{
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
    for (int i = 0; i <= strips; i++)
    {
        float V = (float)i / (float)strips;
        float phi = V * M_PI;
        for (int u = 0; u <= sides; u++)
        {
            float U = (float)u / (float)sides;
            float theta = U * (M_PI * 2.0);
            float x = radius * cos(theta) * sin(phi);
            float y = radius * cos(phi);
            float z = radius * sin(theta) * sin(phi);
            vertices.push_back({glm::vec3(x, y, z), color});
        }
    }
    for (int i = 0; i < strips; i++)
    {
        for (int u = 0; u < sides; u++)
        {
            unsigned int v0 = i * (sides + 1) + u;
            unsigned int v1 = v0 + 1;
            unsigned int v2 = (i + 1) * (sides + 1) + u;
            unsigned int v3 = v2 + 1;
            indices.push_back(v0); indices.push_back(v1); indices.push_back(v2);
            indices.push_back(v1); indices.push_back(v2); indices.push_back(v3);
        }
    }
    return std::make_pair(vertices, indices);
}

// ---- orbital-mechanics helpers (pure math) ----
glm::vec3 getGravitationalAccel(const struct Body& b0, const struct Body& b1)
{
    glm::vec3 dif = b1.pos - b0.pos;
    float dist2 = glm::dot(dif, dif);
    return glm::normalize(dif) * (b1.mass / dist2);
}

float orbitalVelocity(float distance, float mass)
{
    return sqrt(mass / distance);
}

float getAngularAlignment(float centralMass, float targetHeight, float baseHeight)
{
    return M_PI * (1.0 - ((1.0 / (2.0 * M_SQRT2)) * sqrt(pow((baseHeight / targetHeight) + 1.0, 3.0))));
}

// Change in velocity required to move from one height to another (Hohmann).
float getDeltaVelocity(float centralMass, float targetHeight, float baseHeight)
{
    return sqrt(centralMass / baseHeight) * (sqrt((2.0 * targetHeight) / (baseHeight + targetHeight)) - 1.0);
}

void changeDeltaTime(GLFWwindow* window)
{
    if (glfwGetKey(window, GLFW_KEY_Z) == GLFW_PRESS)
        dt += 0.00001;
    if (glfwGetKey(window, GLFW_KEY_X) == GLFW_PRESS)
        dt -= 0.00001;
}

class FPSHandler
{
public:
    float fps = 0.0;
    float startTime = 0.0;
    float endTime = 0.0;
    int frames = 0;

    FPSHandler() { startTime = glfwGetTime(); }

    void fpsCheck()
    {
        if (endTime - startTime > 1.0)
        {
            fps = frames / (endTime - startTime);
            startTime = glfwGetTime();
            frames = 0;
            std::cout << "FPS: " << fps << "\r" << std::flush;
        }
    }
    void printTime(float seconds)
    {
        if (endTime - startTime > 1.0)
            std::cout << "Seconds Elapsed: " << floor(seconds) << " s\n";
    }
};

struct EnergyRecorder
{
    double terminationTime;
    float energy;
    std::ofstream energyRecords;
    bool record;

    EnergyRecorder(double endTime, const char* filename, char* argv[])
    {
        terminationTime = endTime;
        record = std::atof(argv[1]) == 1;
        if (record)
        {
            energyRecords.open(filename, std::ofstream::out | std::ofstream::trunc);
            energyRecords << "dt value: " << dt << "\n";
        }
    }

    EnergyRecorder() { record = false; }

    void run(GLFWwindow* window, float& curTime, struct Body& earth, struct Body& moon)
    {
        if (record)
        {
            if (curTime > terminationTime)
                glfwSetWindowShouldClose(window, 1);
            else
            {
                energy = (0.5 * moon.mass * glm::dot(moon.vel, moon.vel)) +
                    (moon.mass * -glm::length(getGravitationalAccel(moon, earth)) * glm::length(moon.pos));
                energyRecords << -energy << "\n";
            }
        }
    }
};

int main(int argc, char* argv[])
{
    std::unique_ptr<Renderer> renderer(makeRenderer());
    GLFWwindow* window = static_cast<GLFWwindow*>(renderer->createWindow(SCR_WIDTH, SCR_HEIGHT, "Orbits"));
    if (!window) return 1;

    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    glfwSetCursorPosCallback(window, mouse_callback);

    glm::mat4 model = glm::mat4(1.0f);
    glm::mat4 view = glm::mat4(1.0f);
    glm::mat4 proj = glm::mat4(1.0f);

    FPSHandler fpsCounter = FPSHandler();

    std::pair<std::vector<Vertex>, std::vector<unsigned int>> t1 =
        getSphereVert(0.2, 20, 20, glm::vec3(0.6, 0.6, 0.6));

    OrbitPopulator pop = OrbitPopulator(600, 5.0, 0.0);
    pop.insertBody(0, Body4{glm::vec4(0.0), glm::vec4(0.0), 1.0});
    pop.insertBody(1, Body4{glm::vec4(20.0, 0.0, 0.0, 0.0), glm::vec4(0.0, 0.0, 0.2236068, 0.0), 0.1});
    pop.generate(80, 0.05);
    std::vector<Body4> bodies = pop.getBodies();

    // Hohmann-transfer probe body inserted at index 2.
    float startHeight = 2.0;
    float dv = getDeltaVelocity(bodies[0].mass, glm::length(bodies[1].pos), startHeight);
    float angularAlignment = getAngularAlignment(bodies[0].mass, glm::length(bodies[1].pos), startHeight);
    bodies.emplace(bodies.begin() + 2, Body4{
        glm::vec4(startHeight * cos(-angularAlignment), 0.0, startHeight * sin(-angularAlignment), 0.0),
        glm::vec4(orbitalVelocity(startHeight, 1.0) + dv, 0.0, 0.0, 0.0),
        0.1
    });

    MeshHandle mesh = renderer->createInstancedMesh(t1.first, t1.second, bodies.size());
    ComputeHandle comp = renderer->createComputePipeline(bodies.size());
    renderer->uploadBodies(comp, bodies);

    OrbitTracker obTracker = OrbitTracker(bodies[2], bodies[0], 3);
    FocusBody bodyFocuser = FocusBody(window, bodies, 3);

    EnergyRecorder records;
    if (argc == 3 && argv[2] != nullptr)
        records = EnergyRecorder(std::atof(argv[2]), "EnergyRecords.txt", argv);

    glfwSetWindowSize(window, 1000, 1000);
    float t = 0.0;
    while (!glfwWindowShouldClose(window))
    {
        obTracker.track(bodies[2], bodies[0]);
        changeDeltaTime(window);
        bodyFocuser.swap(t, model, bodies);

        fpsCounter.frames += 1;
        if (argc == 3)
            fpsCounter.printTime(t);
        fpsCounter.fpsCheck();

        t = glfwGetTime();

        camera.doCameraMovement(window);
        camera.updateView(view);
        proj = pMat; // aspect-correct projection maintained by the resize callback

        std::vector<PositionScaled> positions(bodies.size());
        for (size_t i = 0; i < positions.size(); i++)
        {
            glm::vec3 pos = glm::vec3(bodies[i].pos.x, bodies[i].pos.y, bodies[i].pos.z);
            positions[i] = (i < 2)
                ? PositionScaled{pos, bodies[i].mass * 3.0f}
                : PositionScaled{pos, bodies[i].mass};
        }

        renderer->beginFrame(glm::vec3(0.1f, 0.1f, 0.1f));
        renderer->setMatrices(view, proj, model);
        renderer->setWireframe(camera.wireframe);
        renderer->updateInstances(mesh, positions);
        renderer->drawInstanced(mesh, static_cast<uint32_t>(positions.size()));
        renderer->endFrame();

        const Body4* out = renderer->stepSimulation(comp, dt, static_cast<uint32_t>(bodies.size()));
        for (size_t i = 0; i < bodies.size(); i++)
            bodies[i] = out[i];

        fpsCounter.endTime = glfwGetTime();
        glfwPollEvents();
    }

    return 0;
}
