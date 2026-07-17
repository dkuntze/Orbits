# Metal (macOS) Backend Port — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a macOS-native Metal rendering + compute backend that runs the Orbits N-body simulation at full feature parity with the existing OpenGL version, sharing one platform-agnostic C++ core.

**Architecture:** A pure-virtual `Renderer` interface separates the C++ core (physics, camera, tracking, orbit setup, main loop) from the graphics/compute layer. `MetalRenderer` (Objective-C++) implements it on macOS; `GLRenderer` implements it on Windows/Linux by relocating the existing GL code. CMake picks the backend per platform; `main()` selects it behind one `#ifdef __APPLE__`.

**Tech Stack:** C++17, Objective-C++ (`.mm`), Metal + QuartzCore + Cocoa frameworks, GLFW 3.4 (window/input on both platforms, `GLFW_NO_API` on macOS), GLM (CPU math), Metal Shading Language (MSL), OpenGL 4.3 + GLAD 2.0.8 (Windows/Linux only), CMake.

## Global Constraints

- **Spec:** `docs/superpowers/specs/2026-07-17-metal-macos-port-design.md` — authoritative.
- **Branch:** all work on `metal-macos-port`.
- **macOS is the only runnable target in this environment.** The GL backend cannot be run or fully compiled on macOS (no OpenGL 4.3). GL changes are behavior-preserving relocations, verified structurally; final GL validation is a Windows run by the user. Never claim the GL build passes.
- **Verification is build-and-run + visual on the Metal target**, plus `static_assert` struct-layout checks. GPU rendering has no meaningful unit-test harness; do not fabricate one.
- **`Body4` binary layout must be identical** across C++, MSL, and (later) GLSL: `float4 pos; float4 vel; float mass;` + explicit padding to 48 bytes. Guarded by `static_assert`.
- **Threadgroup / local size is 32** on the integrate kernel (matches GLSL `local_size_x = 32`).
- **`stepSimulation` is synchronous** (`commit` + `waitUntilCompleted`) — parity with GL's current per-frame readback.
- **Shaders load from disk at runtime** on both backends; no offline shader compile.
- **Dependencies on macOS via Homebrew** (`brew install glfw glm`), with a vendored `external/` fallback documented.

---

## File Structure

```
CMakeLists.txt                         (rewritten: portable, per-platform backend)
src/
  core/
    main.cpp                           (moved from src/main.cpp; render/compute calls routed via Renderer; dead SimplexNoise code removed; backslash includes fixed)
    Camera3.h  Constants.h  Body.h  Polynomial.h  RandomNumberGen.h
    RotationVector.h  OrbitPopulator.h  OrbitTracker.h  FocusBody.h   (moved from src/, includes fixed)
  render/
    Renderer.h                         (NEW: interface + shared structs Vertex, PositionScaled, Body4, handles)
    Backend.h                          (NEW: makeRenderer() factory behind #ifdef)
    gl/
      GLRenderer.h  GLRenderer.cpp     (NEW: implements Renderer using existing GL code)
      Shader.h  ComputeShader.h  UniformHandler.h   (moved from src/ and shaders/, includes fixed)
    metal/
      MetalRenderer.h                  (NEW: C++-visible declaration)
      MetalRenderer.mm                 (NEW: Objective-C++ Metal implementation)
      shaders/
        integrate.metal                (NEW: RK4 compute kernel; port of BodyShader.glsl)
        bodies.metal                   (NEW: vertex + fragment; port of vshader/fshader)
shaders/                               (existing GLSL kept for GL backend)
docs/
  MACOS_BUILD.md                       (NEW: macOS build/run instructions)
```

**Migration note:** header files moved into `src/core` and `src/render/gl` keep their class contents unchanged except (a) backslash `\` include separators become `/`, and (b) GLAD1 `<glad/glad.h>` becomes GLAD2 `<glad/gl.h>` and the loader call is updated (Task 6). Moves use `git mv` to preserve history.

---

## Task 1: Portable CMake, shared structs, and a Metal window that clears

Establishes a buildable, runnable macOS milestone: a GLFW window backed by a `CAMetalLayer` that clears to a color each frame and closes on window-close/ESC. No spheres, no compute yet. The `Renderer` interface is defined here and stays stable for all later tasks.

**Files:**
- Create: `src/render/Renderer.h`
- Create: `src/render/Backend.h`
- Create: `src/render/metal/MetalRenderer.h`
- Create: `src/render/metal/MetalRenderer.mm`
- Create: `src/core/main_metal_smoke.cpp` (temporary driver, deleted in Task 5)
- Create: `CMakeLists.txt` (rewrite of the existing one)
- Reference: existing `src/main.cpp:158` (`initWindow`) for GLFW hints to mirror

**Interfaces:**
- Produces: the full `Renderer` interface (below), `struct Vertex`, `struct PositionScaled`, `struct Body4`, `MeshHandle`, `ComputeHandle`, and `Renderer* makeRenderer()`.

- [ ] **Step 1: Create `src/render/Renderer.h`** with the shared structs and interface.

```cpp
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
```

- [ ] **Step 2: Create `src/render/Backend.h`** — the only place the backend is chosen.

```cpp
#ifndef ORBITS_BACKEND_H
#define ORBITS_BACKEND_H

#include "Renderer.h"

// Defined by exactly one backend translation unit (MetalRenderer.mm or GLRenderer.cpp).
Renderer* makeRenderer();

#endif
```

- [ ] **Step 3: Create `src/render/metal/MetalRenderer.h`** — C++-visible declaration (no Metal types leak into the header).

```cpp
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
    ComputeHandle createComputePipeline(const char* shaderPath, size_t bodyCount) override;
    void          uploadBodies(ComputeHandle, const std::vector<Body4>&) override;
    const Body4*  stepSimulation(ComputeHandle, float dt, uint32_t count) override;
    void          updateInstances(MeshHandle, const std::vector<PositionScaled>&) override;
    void          beginFrame(glm::vec3 clearColor) override;
    void          setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) override;
    void          drawInstanced(MeshHandle, uint32_t instanceCount) override;
    void          endFrame() override;

private:
    struct Impl;
    Impl* impl_;
};

#endif
```

- [ ] **Step 4: Create `src/render/metal/MetalRenderer.mm`** — window + clear only; other methods stubbed for now.

```objc
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Cocoa/Cocoa.h>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3native.h>

#include "MetalRenderer.h"
#include "../Backend.h"
#include <iostream>

struct MetalRenderer::Impl {
    GLFWwindow*            window        = nullptr;
    id<MTLDevice>          device        = nil;
    id<MTLCommandQueue>    queue         = nil;
    CAMetalLayer*          layer         = nil;
    id<MTLTexture>         depthTex       = nil;
    // frame-scoped:
    id<CAMetalDrawable>        drawable  = nil;
    id<MTLCommandBuffer>       cmd       = nil;
    id<MTLRenderCommandEncoder> encoder  = nil;
};

MetalRenderer::MetalRenderer() : impl_(new Impl()) {}
MetalRenderer::~MetalRenderer() { delete impl_; }

void* MetalRenderer::createWindow(int w, int h, const char* title) {
    if (!glfwInit()) { std::cerr << "glfwInit failed\n"; return nullptr; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API); // Metal, not GL
    impl_->window = glfwCreateWindow(w, h, title, nullptr, nullptr);
    if (!impl_->window) { std::cerr << "glfwCreateWindow failed\n"; return nullptr; }

    impl_->device = MTLCreateSystemDefaultDevice();
    impl_->queue  = [impl_->device newCommandQueue];

    impl_->layer = [CAMetalLayer layer];
    impl_->layer.device = impl_->device;
    impl_->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    impl_->layer.framebufferOnly = YES;

    int fbw, fbh; glfwGetFramebufferSize(impl_->window, &fbw, &fbh);
    impl_->layer.drawableSize = CGSizeMake(fbw, fbh);

    NSWindow* nswin = glfwGetCocoaWindow(impl_->window);
    nswin.contentView.layer = impl_->layer;
    nswin.contentView.wantsLayer = YES;

    // Depth texture sized to the drawable.
    MTLTextureDescriptor* dd =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                           width:fbw height:fbh mipmapped:NO];
    dd.usage = MTLTextureUsageRenderTarget;
    dd.storageMode = MTLStorageModePrivate;
    impl_->depthTex = [impl_->device newTextureWithDescriptor:dd];

    return impl_->window;
}

void MetalRenderer::beginFrame(glm::vec3 clearColor) {
    impl_->drawable = [impl_->layer nextDrawable];
    impl_->cmd = [impl_->queue commandBuffer];

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = impl_->drawable.texture;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor =
        MTLClearColorMake(clearColor.r, clearColor.g, clearColor.b, 1.0);
    rp.depthAttachment.texture = impl_->depthTex;
    rp.depthAttachment.loadAction = MTLLoadActionClear;
    rp.depthAttachment.clearDepth = 1.0;

    impl_->encoder = [impl_->cmd renderCommandEncoderWithDescriptor:rp];
}

void MetalRenderer::endFrame() {
    [impl_->encoder endEncoding];
    [impl_->cmd presentDrawable:impl_->drawable];
    [impl_->cmd commit];
    impl_->encoder = nil; impl_->cmd = nil; impl_->drawable = nil;
}

// --- stubs, filled in later tasks ---
MeshHandle MetalRenderer::createInstancedMesh(const std::vector<Vertex>&, const std::vector<uint32_t>&, size_t) { return 0; }
ComputeHandle MetalRenderer::createComputePipeline(const char*, size_t) { return 0; }
void MetalRenderer::uploadBodies(ComputeHandle, const std::vector<Body4>&) {}
const Body4* MetalRenderer::stepSimulation(ComputeHandle, float, uint32_t) { return nullptr; }
void MetalRenderer::updateInstances(MeshHandle, const std::vector<PositionScaled>&) {}
void MetalRenderer::setMatrices(const glm::mat4&, const glm::mat4&, const glm::mat4&) {}
void MetalRenderer::drawInstanced(MeshHandle, uint32_t) {}

Renderer* makeRenderer() { return new MetalRenderer(); }
```

- [ ] **Step 5: Create the temporary smoke driver `src/core/main_metal_smoke.cpp`.**

```cpp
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
```

- [ ] **Step 6: Write `CMakeLists.txt`** (portable, per-platform backend). In Task 1 the executable builds only the smoke driver + Metal backend; later tasks flip `main` sources.

```cmake
cmake_minimum_required(VERSION 3.16)
project(Orbits VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- dependencies ---
find_package(glfw3 CONFIG REQUIRED)   # brew install glfw ; or set glfw3_DIR
find_package(glm CONFIG QUIET)        # brew install glm

# TASK 1 build set (temporary; replaced with core/main.cpp in Task 5)
set(APP_SOURCES src/core/main_metal_smoke.cpp)

if(APPLE)
    enable_language(OBJCXX)
    list(APPEND APP_SOURCES src/render/metal/MetalRenderer.mm)
else()
    # Windows/Linux GL backend (populated in Task 6)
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
```

- [ ] **Step 7: Configure and build on macOS.**

Run: `cmake -B build -S . && cmake --build build`
Expected: configures (finds glfw/glm via Homebrew) and compiles `Orbits` with no errors. If `glm` package is not found, install with `brew install glm` (header-only; the `if(TARGET glm::glm)` guard tolerates absence if headers are on the include path).

- [ ] **Step 8: Run the smoke test.**

Run: `./build/Orbits`
Expected: an 800×600 window titled "Orbits (Metal smoke test)" appears filled with dark blue-grey (`0.1, 0.1, 0.15`); pressing ESC or closing the window exits cleanly (exit code 0). This proves GLFW+`CAMetalLayer`+command-queue+present all work. Confirm visually via the `run` skill.

- [ ] **Step 9: Commit.**

```bash
git add CMakeLists.txt src/render/ src/core/main_metal_smoke.cpp
git commit -m "feat(metal): portable CMake, Renderer interface, and clearing Metal window"
```

---

## Task 2: Metal render pipeline — static instanced spheres with camera

Adds the render pipeline and mesh/instance buffers to `MetalRenderer`, plus the MSL vertex/fragment shaders. Milestone: the sphere geometry renders once per body at fixed initial positions, with a working perspective camera. No compute yet — bodies do not move.

**Files:**
- Create: `src/render/metal/shaders/bodies.metal`
- Modify: `src/render/metal/MetalRenderer.mm` (implement `createInstancedMesh`, `updateInstances`, `setMatrices`, `drawInstanced`; extend `Impl`)
- Modify: `src/core/main_metal_smoke.cpp` (build one sphere mesh, a handful of static bodies, MVP, camera-less fixed view; render instanced)
- Reference: `src/main.cpp:447` (`getSphereVert`) and `:621` (`bufferInstancedBodies`) for geometry/layout; `src/Camera3.h` for the camera later

**Interfaces:**
- Consumes: `Renderer`, `Vertex`, `PositionScaled`, `MeshHandle` (Task 1).
- Produces: functioning `createInstancedMesh`, `updateInstances`, `setMatrices`, `drawInstanced` on Metal; MSL vertex signature (`float3 pos; float3 color;` per-vertex at `buffer(0)`, `PositionScaled` instances at `buffer(1)`, `Uniforms{float4x4 mvp}` at `buffer(2)`).

- [ ] **Step 1: Write `src/render/metal/shaders/bodies.metal`.**

```metal
#include <metal_stdlib>
using namespace metal;

struct Vertex   { float3 pos; float3 color; };
struct Instance { float3 pos; float scale;  };
struct Uniforms { float4x4 mvp; };

struct VOut { float4 position [[position]]; float3 color; };

vertex VOut vs_main(uint vid       [[vertex_id]],
                    uint iid       [[instance_id]],
                    const device Vertex*   verts     [[buffer(0)]],
                    const device Instance* instances [[buffer(1)]],
                    constant Uniforms&     u         [[buffer(2)]]) {
    Instance inst = instances[iid];
    float3 world = verts[vid].pos * inst.scale + inst.pos;
    VOut o;
    o.position = u.mvp * float4(world, 1.0);
    o.color = verts[vid].color;
    return o;
}

fragment float4 fs_main(VOut in [[stage_in]]) {
    return float4(in.color, 1.0);
}
```

Note the deviation from GLSL (which multiplied `proj*view*model` in-shader): we premultiply `mvp = proj*view*model` on the CPU in `setMatrices` and pass one matrix, since the GLSL `model` was identity-except-focus. `setMatrices` stores the product.

- [ ] **Step 2: Extend `Impl` and implement mesh + pipeline in `MetalRenderer.mm`.** Add to `struct Impl`:

```objc
    // render pipeline
    id<MTLRenderPipelineState> renderPSO = nil;
    id<MTLDepthStencilState>   depthState = nil;
    // one instanced mesh (this app uses a single sphere mesh)
    id<MTLBuffer> vbuf = nil;      // Vertex[]
    id<MTLBuffer> ibuf = nil;      // uint32 indices
    id<MTLBuffer> instbuf = nil;   // PositionScaled[]
    NSUInteger    indexCount = 0;
    simd_float4x4 mvp;             // set by setMatrices
    NSString*     shaderDir = @"src/render/metal/shaders"; // runtime load
```

Add a helper to build the render pipeline (call it lazily in `createInstancedMesh`):

```objc
static id<MTLRenderPipelineState> buildRenderPSO(id<MTLDevice> dev, id<MTLLibrary> lib) {
    MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction   = [lib newFunctionWithName:@"vs_main"];
    d.fragmentFunction = [lib newFunctionWithName:@"fs_main"];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    NSError* err = nil;
    id<MTLRenderPipelineState> pso = [dev newRenderPipelineStateWithDescriptor:d error:&err];
    if (!pso) { NSLog(@"render PSO error: %@", err); }
    return pso;
}
```

Add a shared MSL-loading helper (used here and by compute in Task 3):

```objc
static id<MTLLibrary> loadLibrary(id<MTLDevice> dev, NSString* path) {
    NSError* err = nil;
    NSString* src = [NSString stringWithContentsOfFile:path
                                              encoding:NSUTF8StringEncoding error:&err];
    if (!src) { NSLog(@"read %@ failed: %@", path, err); return nil; }
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&err];
    if (!lib) { NSLog(@"compile %@ failed: %@", path, err); }
    return lib;
}
```

Implement `createInstancedMesh`:

```objc
MeshHandle MetalRenderer::createInstancedMesh(const std::vector<Vertex>& verts,
                                              const std::vector<uint32_t>& indices,
                                              size_t maxInstances) {
    id<MTLLibrary> lib = loadLibrary(impl_->device,
        [impl_->shaderDir stringByAppendingPathComponent:@"bodies.metal"]);
    impl_->renderPSO = buildRenderPSO(impl_->device, lib);

    MTLDepthStencilDescriptor* ds = [[MTLDepthStencilDescriptor alloc] init];
    ds.depthCompareFunction = MTLCompareFunctionLess;
    ds.depthWriteEnabled = YES;
    impl_->depthState = [impl_->device newDepthStencilStateWithDescriptor:ds];

    impl_->vbuf = [impl_->device newBufferWithBytes:verts.data()
        length:verts.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
    impl_->ibuf = [impl_->device newBufferWithBytes:indices.data()
        length:indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    impl_->instbuf = [impl_->device newBufferWithLength:maxInstances*sizeof(PositionScaled)
        options:MTLResourceStorageModeShared];
    impl_->indexCount = indices.size();
    return 1; // single mesh handle
}
```

Implement `updateInstances`, `setMatrices`, `drawInstanced`:

```objc
void MetalRenderer::updateInstances(MeshHandle, const std::vector<PositionScaled>& inst) {
    memcpy(impl_->instbuf.contents, inst.data(), inst.size()*sizeof(PositionScaled));
}

void MetalRenderer::setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) {
    glm::mat4 m = proj * view * model;
    memcpy(&impl_->mvp, &m[0][0], sizeof(float)*16); // glm & simd are both column-major
}

void MetalRenderer::drawInstanced(MeshHandle, uint32_t instanceCount) {
    [impl_->encoder setRenderPipelineState:impl_->renderPSO];
    [impl_->encoder setDepthStencilState:impl_->depthState];
    [impl_->encoder setVertexBuffer:impl_->vbuf offset:0 atIndex:0];
    [impl_->encoder setVertexBuffer:impl_->instbuf offset:0 atIndex:1];
    [impl_->encoder setVertexBytes:&impl_->mvp length:sizeof(impl_->mvp) atIndex:2];
    [impl_->encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                               indexCount:impl_->indexCount
                                indexType:MTLIndexTypeUInt32
                              indexBuffer:impl_->ibuf
                        indexBufferOffset:0
                            instanceCount:instanceCount];
}
```

- [ ] **Step 3: Update the smoke driver** to build a sphere and render a few static instances. Copy `getSphereVert` (from `src/main.cpp:447`, returns `pair<vector<Vertex>, vector<unsigned int>>`) into a temporary local header or inline it; create ~5 `PositionScaled` at distinct positions; set a fixed perspective + a view looking at the origin; loop calling `updateInstances`, `beginFrame`, `setMatrices`, `drawInstanced`, `endFrame`.

```cpp
// in the loop, before endFrame:
r->updateInstances(mesh, positions);
r->beginFrame(glm::vec3(0.1f,0.1f,0.15f));
r->setMatrices(view, proj, glm::mat4(1.0f));
r->drawInstanced(mesh, (uint32_t)positions.size());
r->endFrame();
```

- [ ] **Step 4: Build.**

Run: `cmake --build build`
Expected: compiles clean, including `bodies.metal` loaded at runtime (not compiled by CMake).

- [ ] **Step 5: Run and verify visually.**

Run: `./build/Orbits`
Expected: several shaded spheres appear at distinct 3D positions with correct perspective and depth occlusion (nearer spheres hide farther ones). Confirm via the `run` skill.

- [ ] **Step 6: Commit.**

```bash
git add src/render/metal/ src/core/main_metal_smoke.cpp
git commit -m "feat(metal): instanced sphere render pipeline with MVP and depth"
```

---

## Task 3: Metal compute — RK4 integration with ping-pong buffers

Ports `BodyShader.glsl` to an MSL kernel and implements `createComputePipeline`, `uploadBodies`, and `stepSimulation`. Milestone: bodies orbit exactly as in the GL sim; changing `dt` (wired in the driver) changes orbital speed.

**Files:**
- Create: `src/render/metal/shaders/integrate.metal`
- Modify: `src/render/metal/MetalRenderer.mm` (compute pipeline, buffers, dispatch, sync)
- Modify: `src/core/main_metal_smoke.cpp` (create compute pipeline, upload real bodies from `OrbitPopulator`, step each frame, feed returned bodies into instance positions)
- Reference: `shaders/BodyShader.glsl` (RK4 source), `src/main.cpp:674` (`makeSSBOs`), `:709` (`helpBodyShader`) for buffer/ping-pong semantics

**Interfaces:**
- Consumes: `Body4` (48-byte layout), `Renderer`, `ComputeHandle` (Task 1).
- Produces: working `createComputePipeline`/`uploadBodies`/`stepSimulation`; MSL `integrate` kernel with `curr` at `buffer(0)`, `next` at `buffer(1)`, `Params{float dt; uint count;}` at `buffer(2)`.

- [ ] **Step 1: Write `src/render/metal/shaders/integrate.metal`** — direct port of the RK4 logic.

```metal
#include <metal_stdlib>
using namespace metal;

struct Body4 { float4 pos; float4 vel; float mass; float _p0; float _p1; float _p2; };
struct Params { float dt; uint count; };

struct Body3 { float3 pos; float3 vel; float mass; };
struct Deriv { float3 dPos; float3 dVel; };
struct State { Body3 bMain; Body3 bSecondary; Body3 bCurrent; };

static float3 gravAccel(State s) {
    float3 dif = s.bMain.pos - s.bCurrent.pos;
    float d2 = dot(dif, dif); float inv = rsqrt(d2); float inv3 = inv*inv*inv;
    float3 a = dif * (s.bMain.mass * inv3);
    dif = s.bSecondary.pos - s.bCurrent.pos;
    d2 = dot(dif, dif); inv = rsqrt(d2); inv3 = inv*inv*inv;
    a += dif * (s.bSecondary.mass * inv3);
    return a;
}
static float3 secondaryAccel(State s) {
    float3 dif = s.bMain.pos - s.bCurrent.pos;
    float d2 = dot(dif, dif); float inv = rsqrt(d2); float inv3 = inv*inv*inv;
    return dif * (s.bMain.mass * inv3);
}
static Deriv evalDeriv(State s, uint index) {
    Deriv d; d.dPos = s.bCurrent.vel;
    d.dVel = (index != 1) ? gravAccel(s) : secondaryAccel(s);
    return d;
}
static State rk4(State s, uint index, float dt) {
    Deriv k1 = evalDeriv(s, index);
    Body3 b = s.bCurrent; b.pos += k1.dPos*(dt*0.5); b.vel += k1.dVel*(dt*0.5);
    State s2 = s; s2.bCurrent = b; Deriv k2 = evalDeriv(s2, index);
    b = s.bCurrent; b.pos += k2.dPos*(dt*0.5); b.vel += k2.dVel*(dt*0.5);
    s2 = s; s2.bCurrent = b; Deriv k3 = evalDeriv(s2, index);
    b = s.bCurrent; b.pos += k3.dPos*dt; b.vel += k3.dVel*dt;
    s2 = s; s2.bCurrent = b; Deriv k4 = evalDeriv(s2, index);
    s.bCurrent.pos += (dt/6.0)*(k1.dPos + 2.0*k2.dPos + 2.0*k3.dPos + k4.dPos);
    s.bCurrent.vel += (dt/6.0)*(k1.dVel + 2.0*k2.dVel + 2.0*k3.dVel + k4.dVel);
    return s;
}

kernel void integrate(const device Body4* curr [[buffer(0)]],
                       device Body4*       next [[buffer(1)]],
                       constant Params&    p    [[buffer(2)]],
                       uint idx [[thread_position_in_grid]]) {
    if (idx == 0 || idx >= p.count) return;
    Body3 mainB = { curr[0].pos.xyz, curr[0].vel.xyz, curr[0].mass };
    Body3 secB  = { curr[1].pos.xyz, curr[1].vel.xyz, curr[1].mass };
    Body3 curB  = { curr[idx].pos.xyz, curr[idx].vel.xyz, curr[idx].mass };
    State st = { mainB, secB, curB };
    st = rk4(st, idx, p.dt);
    next[idx] = Body4{ float4(st.bCurrent.pos, 0.0), float4(st.bCurrent.vel, 0.0),
                       st.bCurrent.mass, 0.0, 0.0, 0.0 };
}
```

**Parity note:** GLSL leaves `next[0]` and `next[1]` untouched when `idx==0`/reads only. To match GL (where body 0 stays fixed and body 1 is integrated as a secondary), the driver must ensure both buffers are seeded with initial bodies (Step 3), so index 0 retains its seed and index 1 is written normally (`idx>=1` path). Verify body 1 orbits and body 0 stays put.

- [ ] **Step 2: Implement compute in `MetalRenderer.mm`.** Add to `Impl`:

```objc
    id<MTLComputePipelineState> integratePSO = nil;
    id<MTLBuffer> bodyA = nil;     // ping
    id<MTLBuffer> bodyB = nil;     // pong
    NSUInteger    bodyCount = 0;
```

Implement:

```objc
ComputeHandle MetalRenderer::createComputePipeline(const char* shaderPath, size_t bodyCount) {
    id<MTLLibrary> lib = loadLibrary(impl_->device,
        [NSString stringWithUTF8String:shaderPath]);
    NSError* err = nil;
    id<MTLFunction> fn = [lib newFunctionWithName:@"integrate"];
    impl_->integratePSO = [impl_->device newComputePipelineStateWithFunction:fn error:&err];
    if (!impl_->integratePSO) { NSLog(@"compute PSO error: %@", err); }
    impl_->bodyCount = bodyCount;
    NSUInteger bytes = bodyCount * sizeof(Body4);
    impl_->bodyA = [impl_->device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    impl_->bodyB = [impl_->device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    return 1;
}

void MetalRenderer::uploadBodies(ComputeHandle, const std::vector<Body4>& bodies) {
    NSUInteger bytes = bodies.size() * sizeof(Body4);
    memcpy(impl_->bodyA.contents, bodies.data(), bytes); // seed both buffers
    memcpy(impl_->bodyB.contents, bodies.data(), bytes);
}

const Body4* MetalRenderer::stepSimulation(ComputeHandle, float dt, uint32_t count) {
    struct { float dt; uint32_t count; } params = { dt, count };
    id<MTLCommandBuffer> cb = [impl_->queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
    [enc setComputePipelineState:impl_->integratePSO];
    [enc setBuffer:impl_->bodyA offset:0 atIndex:0]; // current
    [enc setBuffer:impl_->bodyB offset:0 atIndex:1]; // next
    [enc setBytes:&params length:sizeof(params) atIndex:2];
    MTLSize grid = MTLSizeMake(count, 1, 1);
    MTLSize tg   = MTLSizeMake(32, 1, 1);
    [enc dispatchThreads:grid threadsPerThreadgroup:tg];
    [enc endEncoding];
    [cb commit];
    [cb waitUntilCompleted];              // synchronous — parity with GL readback
    std::swap(impl_->bodyA, impl_->bodyB); // ping-pong
    return static_cast<const Body4*>(impl_->bodyA.contents); // now holds newest
}
```

Note: `dispatchThreads` (non-uniform threadgroups) handles counts not divisible by 32; the kernel's `idx >= count` guard is still correct.

- [ ] **Step 3: Wire the driver to real bodies.** In `main_metal_smoke.cpp`: build bodies via `OrbitPopulator` exactly as `src/main.cpp:786-791` does (600 bodies, insert body 0 and body 1); call `createComputePipeline("src/render/metal/shaders/integrate.metal", bodies.size())` and `uploadBodies`. Each frame: `const Body4* out = r->stepSimulation(comp, dt, bodies.size());` then build `PositionScaled` from `out[i]` (mass*3 scale for i<2, else mass — matching `src/main.cpp:872-875`), `updateInstances`, draw. Add Z/X keys adjusting `dt` (`src/main.cpp:745`).

- [ ] **Step 4: Build.**

Run: `cmake --build build`
Expected: clean compile.

- [ ] **Step 5: Run and verify.**

Run: `./build/Orbits`
Expected: ~600 small spheres orbit two heavy central bodies; the motion is stable (no NaN blow-up — a padding/layout bug would show as bodies flying to infinity on frame 1); holding Z speeds up, X slows down. Confirm via `run` skill. If bodies explode immediately, re-check `Body4` layout vs the MSL struct.

- [ ] **Step 6: Commit.**

```bash
git add src/render/metal/ src/core/main_metal_smoke.cpp
git commit -m "feat(metal): RK4 compute kernel with ping-pong buffers and sync readback"
```

---

## Task 4: Migrate the real core `main.cpp` and CPU parity features

Replaces the smoke driver with the real application: move `src/main.cpp` to `src/core/main.cpp`, route all GL/compute calls through `Renderer`, delete dead `SimplexNoise` code, fix backslash includes, and bring `OrbitTracker`, `FocusBody`, `EnergyRecorder`, the Hohmann-transfer probe, and `FPSHandler` across. Milestone: full-parity app on Metal.

**Files:**
- Move: `src/main.cpp` → `src/core/main.cpp` (via `git mv`), then edit
- Move: `src/Camera3.h`, `src/OrbitPopulator.h`, `src/OrbitTracker.h`, `src/FocusBody.h`, `src/Body.h`, `src/Polynomial.h`, `src/Constants.h`, `src/RandomNumberGen.h`, `src/RotationVector.h` → `src/core/` (via `git mv`)
- Delete: `src/core/main_metal_smoke.cpp`
- Modify: `CMakeLists.txt` (`APP_SOURCES` → `src/core/main.cpp`)

**Interfaces:**
- Consumes: the complete `Renderer` interface, all handles, `Body4`, `Vertex`, `PositionScaled`.
- Produces: the shipping `main()` that is 100% backend-agnostic (no `gl*`/`GL*`/`glm`-to-GPU calls except through `Renderer`).

- [ ] **Step 1: Move files with `git mv`.**

```bash
git mv src/main.cpp src/core/main.cpp
for f in Camera3 OrbitPopulator OrbitTracker FocusBody Body Polynomial Constants RandomNumberGen RotationVector; do git mv src/$f.h src/core/$f.h; done
git rm src/core/main_metal_smoke.cpp
```

- [ ] **Step 2: Fix includes and remove dead code in `src/core/main.cpp`.**
  - Replace all backslash includes (`"..\shaders\Shader.h"`, `<glad\glad.h>`, etc.) — the GL/`Shader`/`UniformHandler`/`ComputeShader` includes are removed entirely (their functionality now comes via `Renderer`); local includes become `#include "Camera3.h"` etc. (same dir) and `#include "../render/Backend.h"`.
  - Delete `#include "..\SimplexNoise.h"` and `.cpp` (lines 28-29), and delete the dead functions `sumOctavesNoise` (`:381`) and `getMapVert` (`:400`) which reference the missing gitignored SimplexNoise files and are never called.
  - Replace `#include <glm.hpp>` / `<gtc/...>` with `#include <glm/glm.hpp>`, `#include <glm/gtc/matrix_transform.hpp>`, `#include <glm/gtc/type_ptr.hpp>` (Homebrew glm layout).

- [ ] **Step 3: Route rendering/compute through `Renderer`.** Replace the GL bodies in `main()`:
  - `initWindow()` GL setup → `Renderer* r = makeRenderer(); GLFWwindow* window = (GLFWwindow*)r->createWindow(1000,1000,"Orbits");`
  - `bufferInstancedBodies(...)` → `MeshHandle mesh = r->createInstancedMesh(t1.first, indices, bodies.size());`
  - `ComputeShader compShader(...)` + `setupBodies` → `ComputeHandle comp = r->createComputePipeline("src/render/metal/shaders/integrate.metal", bodies.size()); r->uploadBodies(comp, bodies);`
  - Per-frame `glClear...` → `r->beginFrame(glm::vec3(0.1f))`.
  - Per-frame instance upload (`glBufferSubData` at `:878`) → build `positions`, `r->updateInstances(mesh, positions)`.
  - Per-frame MVP (`UniformHandler::update3DMatrices`) → `r->setMatrices(view, proj, model)`.
  - `glDrawElementsInstanced` (`:881`) → `r->drawInstanced(mesh, positions.size())`.
  - `compShader.use()` + `helpBodyShader` (`:894-897`) → `const Body4* out = r->stepSimulation(comp, dt, bodies.size()); for (i) bodies[i] = out[i];` (copy back so `OrbitTracker`/`FocusBody`/energy read fresh data — parity with GL's `glGetBufferSubData` into `bodies`).
  - `glfwSwapBuffers` (`:899`) → `r->endFrame()`.
  - Keep `OrbitTracker`, `FocusBody`, `EnergyRecorder`, `FPSHandler`, the Hohmann probe insertion (`:793-801`), `changeDeltaTime`, mouse/camera code unchanged (all platform-agnostic).

- [ ] **Step 4: Keep `getSphereVert` in `main.cpp`** (it produces `Vertex`/index data — pure CPU, no GL) and convert its `unsigned int` index vector to `uint32_t` where handed to `createInstancedMesh`.

- [ ] **Step 5: Point CMake at the real main.**

Edit `CMakeLists.txt`: `set(APP_SOURCES src/core/main.cpp)` (remove the smoke driver line).

- [ ] **Step 6: Build.**

Run: `cmake --build build`
Expected: clean compile of the full app against the Metal backend.

- [ ] **Step 7: Run full parity checks.**

Run: `./build/Orbits`
Expected (all must hold): window opens 1000×1000; ~600 bodies plus the Hohmann probe render and orbit; mouse-look + WASD move the camera; Z/X change `dt` live; focus-camera keys (`FocusBody`) reframe on the selected body; `OrbitTracker` runs without crashing. Confirm via `run` skill.

Run: `./build/Orbits x 5.0`
Expected: energy recording writes `EnergyRecords.txt` (the `argc==3` path, `src/main.cpp:843`). Verify the file is created with numeric rows.

- [ ] **Step 8: Commit.**

```bash
git add -A
git commit -m "feat(core): migrate main to shared core routed through Renderer (Metal parity)"
```

---

## Task 5: Implement the OpenGL backend behind the same interface

Relocates the existing GL code into `GLRenderer` so Windows/Linux keeps working through the shared core. Not runnable on macOS; verified by structure and (on the user's Windows machine) a real run.

**Files:**
- Create: `src/render/gl/GLRenderer.h`, `src/render/gl/GLRenderer.cpp`
- Move: `shaders/Shader.h`, `shaders/ComputeShader.h`, `src/UniformHandler.h` → `src/render/gl/` (via `git mv`)
- Modify: `CMakeLists.txt` (already references `GLRenderer.cpp`; ensure GL includes/defs)

**Interfaces:**
- Consumes: `Renderer`, `Body4`, `Vertex`, `PositionScaled`, all handles.
- Produces: `GLRenderer : Renderer` and its own `makeRenderer()` (compiled only on non-APPLE).

- [ ] **Step 1: Move GL helper headers.**

```bash
git mv shaders/Shader.h src/render/gl/Shader.h
git mv shaders/ComputeShader.h src/render/gl/ComputeShader.h
git mv src/UniformHandler.h src/render/gl/UniformHandler.h
```

Fix their includes: `<glad/glad.h>` → `<glad/gl.h>` (GLAD 2.0.8), `<glm.hpp>` → `<glm/glm.hpp>`, backslashes → slashes.

- [ ] **Step 2: Create `GLRenderer.h`** mirroring `MetalRenderer.h`'s method set (same overrides, no Metal types). Members: `GLFWwindow* window`, a `Shader`, a `ComputeShader`, `UniformHandler`, the `InstancedMesh2` VAO/VBO/EBO/instanceVBO, and the two SSBOs + a `std::vector<Body4> readback` scratch buffer for `stepSimulation`'s return.

- [ ] **Step 3: Create `GLRenderer.cpp`** by transplanting the existing GL bodies:
  - `createWindow`: the old `initWindow()` (`src/main.cpp:158`) — GLAD2 loader: `gladLoadGL(glfwGetProcAddress)` (replaces GLAD1 `gladLoadGLLoader((GLADloadproc)...)`), request a 4.3 core context (`glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4)`, `MINOR,3`, `OPENGL_CORE_PROFILE`), `glEnable(GL_DEPTH_TEST)`.
  - `createInstancedMesh`: the old `bufferInstancedBodies` (`:621`) VAO/VBO/EBO/instanceVBO setup + `Shader("shaders/vshader.glsl","shaders/fshader.glsl")`.
  - `createComputePipeline`/`uploadBodies`: old `ComputeShader` ctor + `makeSSBOs`/`setupBodies` (`:674`,`:695`).
  - `stepSimulation`: `glUseProgram`, set `dt`/`count` uniforms, `glDispatchCompute`, `glMemoryBarrier`, then `helpBodyShader`'s `glGetBufferSubData` into the `readback` vector; swap SSBOs; return `readback.data()`.
  - `updateInstances`: `glBindBuffer`+`glBufferSubData` on instanceVBO (`:878`).
  - `beginFrame`: `glClearColor`+`glClear`; `setMatrices`: `UniformHandler::update3DMatrices`; `drawInstanced`: `glDrawElementsInstanced`; `endFrame`: `glfwSwapBuffers`+`glUseProgram(mainShader)`.
  - End file with `Renderer* makeRenderer() { return new GLRenderer(); }`.

- [ ] **Step 4: Structural verification on macOS** (cannot link GL). Run a syntax-only compile of the core against the interface to catch signature drift:

Run: `clang++ -std=c++17 -fsyntax-only -Isrc -Isrc/render $(brew --prefix glm)/include -I$(brew --prefix glfw)/include src/core/main.cpp` (adjust include flags as needed)
Expected: no errors from `main.cpp`'s use of the `Renderer` interface. (GL `.cpp` itself needs GL headers and is validated on Windows.)

- [ ] **Step 5: Commit.**

```bash
git add -A
git commit -m "feat(gl): implement GLRenderer backend from relocated GL code"
```

- [ ] **Step 6: Hand off GL validation to the user.** Note in the PR/summary that the GL backend must be built and run on Windows with `-DGLAD_DIR=<path to GLAD 2.0.8>` and `glfw3_DIR`/`glm_DIR` set, and that the loader is now GLAD2.

---

## Task 6: macOS build docs and final end-to-end verification

**Files:**
- Create: `docs/MACOS_BUILD.md`
- Modify: `README.md` (add macOS section link)

- [ ] **Step 1: Write `docs/MACOS_BUILD.md`** with: `brew install cmake glfw glm`; `cmake -B build -S . && cmake --build build`; `./build/Orbits` (and `./build/Orbits x <endTime>` for energy recording); note that shaders load from `src/render/metal/shaders/` relative to the working directory, so run from the repo root; note the Windows/Linux GL path uses `-DGLAD_DIR=...`.

- [ ] **Step 2: Add a one-line macOS pointer to `README.md`.**

- [ ] **Step 3: Final verification pass on macOS.** Rebuild clean and run through every parity item from Task 4 Step 7 plus the energy-recording run. Record the results honestly (what was observed, what could not be tested — i.e., the GL backend).

Run: `rm -rf build && cmake -B build -S . && cmake --build build && ./build/Orbits`
Expected: full app runs with all Metal-side parity features working.

- [ ] **Step 4: Commit.**

```bash
git add docs/MACOS_BUILD.md README.md
git commit -m "docs: macOS build/run instructions"
```

---

## Self-Review

**Spec coverage:** parallel backend (Tasks 1,5) ✓; shared core (Task 4) ✓; GLFW+`CAMetalLayer` (Task 1) ✓; `Renderer` interface (Task 1) ✓; Obj-C++ backend (Tasks 1-3) ✓; compute RK4 + ping-pong + sync (Task 3) ✓; instanced render + depth (Task 2) ✓; shader ports (Tasks 2,3) ✓; `Body4` 48-byte layout + `static_assert` (Task 1) ✓; CMake per-platform + Homebrew deps + framework links (Task 1) ✓; GLAD1→GLAD2 + backslash fixes (Tasks 4,5) ✓; dead SimplexNoise removal (Task 4) ✓; full CPU parity incl. energy CSV (Task 4) ✓; retina framebuffer sizing (Task 1) ✓; verification honesty re GL (Tasks 5,6) ✓; macOS docs (Task 6) ✓.

**Placeholder scan:** No TBD/TODO; risky code (MSL, Metal setup, structs, CMake) shown in full; relocations reference exact source line numbers.

**Type consistency:** `Body4` (48 bytes) identical across `Renderer.h`, `integrate.metal`, GL. Handles `MeshHandle`/`ComputeHandle` (`uint32_t`) consistent. `Renderer` method signatures identical in `MetalRenderer.h` and `GLRenderer.h`. MSL buffer indices consistent: render uses `buffer(0/1/2)` = verts/instances/uniforms; compute uses `buffer(0/1/2)` = curr/next/params.
