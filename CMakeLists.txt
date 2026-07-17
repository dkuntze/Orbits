cmake_minimum_required(VERSION 3.16)
project(Orbits VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- dependencies ---
find_package(glfw3 CONFIG REQUIRED)   # brew install glfw ; or set glfw3_DIR
find_package(glm CONFIG QUIET)        # brew install glm

# TASK 1 build set (temporary; replaced with core/main.cpp in Task 4)
set(APP_SOURCES src/core/main_metal_smoke.cpp)

if(APPLE)
    enable_language(OBJCXX)
    list(APPEND APP_SOURCES src/render/metal/MetalRenderer.mm)
else()
    # Windows/Linux GL backend (populated in Task 5)
    set(GLAD_DIR "" CACHE PATH "Path to GLAD 2.0.8 root (contains src/gl.c and include/)")
    list(APPEND APP_SOURCES src/render/gl/GLRenderer.cpp ${GLAD_DIR}/src/gl.c)
endif()

add_executable(Orbits ${APP_SOURCES})

target_include_directories(Orbits PRIVATE src src/render)
if(TARGET glm::glm)
    target_link_libraries(Orbits PRIVATE glm::glm)
endif()
target_link_libraries(Orbits PRIVATE glfw)

if(APPLE)
    target_link_libraries(Orbits PRIVATE
        "-framework Metal" "-framework QuartzCore"
        "-framework Cocoa" "-framework Foundation")
else()
    target_include_directories(Orbits PRIVATE ${GLAD_DIR}/include)
endif()
