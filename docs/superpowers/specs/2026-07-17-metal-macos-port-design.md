# Metal (macOS) Backend Port — Design

**Date:** 2026-07-17
**Branch:** `metal-macos-port`
**Status:** Approved design, pending implementation plan

## Problem

The Orbits project is a GPU-accelerated N-body gravity simulation built on OpenGL.
Each frame a **compute shader** runs RK4 integration over ~600 bodies (body 0 =
primary, body 1 = secondary act as gravity sources), ping-ponging between two
`current`/`next` shader storage buffers. Bodies are then drawn as **instanced
spheres** with standard MVP rasterization. GLFW handles the window plus all input
(mouse-look, WASD, Z/X to change `dt`, focus-camera keys). CPU-side C++ also does
Hohmann-transfer math, orbit tracking (`OrbitTracker`), focus-camera (`FocusBody`),
and optional energy recording driven by CLI args.

The simulation relies on OpenGL **compute shaders** (`#version 430`,
`GL_COMPUTE_SHADER`, SSBOs) which require OpenGL 4.3+. Apple froze macOS at
**OpenGL 4.1 core** with no compute-shader support, so the app **cannot run on
macOS via OpenGL at all**. Additionally the current `CMakeLists.txt` hardcodes
absolute Windows paths (`C:/Users/ianku/...`), and `main.cpp` uses Windows-style
backslash includes and the GLAD 1.x API (the available download is GLAD 2.0.8).

## Goal

Add a **macOS-native Metal backend** that runs the full simulation with **feature
parity** to the OpenGL version, while **keeping the OpenGL path alive for
Windows/Linux**. Achieve this by sharing a single platform-agnostic C++ core and
swapping only the graphics/compute layer per platform.

## Decisions (from brainstorming)

1. **Coexistence:** Parallel target in the same repo. Shared C++ core; Metal
   backend on macOS, OpenGL backend on Windows/Linux. CMake selects the backend
   per platform.
2. **Windowing/input:** Keep **GLFW**. Create the window with no client API and
   attach a `CAMetalLayer` to the underlying Cocoa `NSWindow`. All existing input
   and camera code is reused unchanged.
3. **Scope:** **Full feature parity** in one milestone — core loop plus all CPU
   extras (Hohmann probe, `OrbitTracker`, `FocusBody`, CLI energy recording).
4. **Boundary:** Extract a `Renderer` interface (pure virtual) with `GLRenderer`
   and `MetalRenderer` implementations. `main()` and all physics/camera/tracking
   become backend-agnostic shared core.

## Architecture

### Layers

| Layer | Contents | Platform |
|---|---|---|
| **Core** | `main()` loop, physics setup, `OrbitPopulator`, `Camera3D`, `OrbitTracker`, `FocusBody`, energy recording, Hohmann math, `Body4`/`glm` structs | All (plain C++) |
| **Renderer interface** | abstract `Renderer` + shared structs | All (header only) |
| **GL backend** | `GLRenderer` — current `Shader`, `ComputeShader`, `UniformHandler`, VAO/VBO/SSBO code moved here | Windows/Linux |
| **Metal backend** | `MetalRenderer` (`.mm`) — `CAMetalLayer`, `MTLDevice`, compute + render pipelines, shared buffers | macOS |

### Language strategy

Metal's API is Objective-C. The Metal backend is written in **Objective-C++**
(`.mm`), confined to `MetalRenderer`. The entire core stays plain C++. GLM stays
for all CPU-side math; matrices are handed to Metal as raw float buffers
(bit-compatible with `simd`), so no math rewrite is needed.

### `Renderer` interface

Drawn from what `main()` actually calls. `MeshHandle`/`ComputeHandle` are opaque
backend-owned handles so no GL/Metal specifics leak into the core.

```cpp
struct Renderer {
  virtual void*  createWindow(int w, int h, const char* title) = 0; // returns GLFWwindow*
  virtual MeshHandle     createInstancedMesh(const std::vector<Vertex>&,
                                             const std::vector<uint32_t>& indices,
                                             size_t maxInstances) = 0;
  virtual ComputeHandle  createComputePipeline(const char* shaderPath,
                                               size_t bodyCount) = 0;
  virtual void  uploadBodies(ComputeHandle, const std::vector<Body4>&) = 0;
  virtual const Body4* stepSimulation(ComputeHandle, float dt, uint32_t count) = 0;
  virtual void  updateInstances(MeshHandle, const std::vector<PositionScaled>&) = 0;
  virtual void  beginFrame(glm::vec3 clearColor) = 0;
  virtual void  setMatrices(const glm::mat4& view, const glm::mat4& proj, const glm::mat4& model) = 0;
  virtual void  drawInstanced(MeshHandle, uint32_t instanceCount) = 0;
  virtual void  endFrame() = 0; // present / swap
  virtual ~Renderer() = default;
};
```

`stepSimulation` runs the compute pass and returns a readable pointer to the
current (post-swap) bodies — see the data-flow section for why it is synchronous.

### Directory layout

```
src/
  core/     main.cpp, Camera3, OrbitPopulator, OrbitTracker, FocusBody, Body, ...
            (moved; backslash includes fixed)
  render/
    Renderer.h            (interface + shared structs: Vertex, PositionScaled, Body4)
    gl/    GLRenderer.{h,cpp}, Shader.h, ComputeShader.h, UniformHandler.h
    metal/ MetalRenderer.{h,mm}, shaders/*.metal
shaders/    GL GLSL stays where it is; Metal MSL lives under src/render/metal/shaders/
```

## Metal backend internals

### Surface setup (GLFW + Metal)

`MetalRenderer::createWindow` calls `glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API)`
then `glfwCreateWindow`. From the returned window, obtain the `NSWindow` via
`glfwGetCocoaWindow`, create a `CAMetalLayer` (device, `MTLPixelFormatBGRA8Unorm`,
drawable size from framebuffer size), and set it as the content-view layer. A
`MTLCommandQueue` and a depth texture (`MTLPixelFormatDepth32Float`) complete the
surface. GLFW input callbacks are unaffected.

### Compute pipeline (RK4)

`createComputePipeline` compiles the `.metal` source at runtime
(`newLibraryWithSource:`) and builds an `MTLComputePipelineState` for the
`integrate` kernel. Buffers use **shared storage mode**
(`MTLResourceStorageModeShared`) — Apple-silicon unified memory means CPU and GPU
share the same bytes with no copy. The **ping-pong** design is preserved:
`bufferCurrent` / `bufferNext`, swapped each step. `stepSimulation` encodes a
compute pass: bind current(0)/next(1), pass `dt` and `count` in a small constants
buffer, dispatch `threadgroups = ceil(count/32)` with threadgroup size 32
(matching GLSL `local_size_x = 32`).

### Data flow & synchronization (parity-critical)

The core reads the live `bodies` array every frame (`OrbitTracker`, `FocusBody`,
energy recording, and instance-position building all touch `bodies[i]`). With
shared buffers there is no explicit readback like GL's `glGetBufferSubData`, but
the compute pass **must finish before the CPU reads** those bytes. Therefore
`stepSimulation` commits the compute command buffer and `waitUntilCompleted`, then
returns a `const Body4*` into the swapped buffer. This matches the current GL
synchronous readback semantics and is parity-preserving. An async optimization is
possible later but is out of scope.

### Render pipeline (instanced spheres)

`MTLRenderPipelineState` with a vertex + fragment function; depth test enabled via
`MTLDepthStencilState` (mirrors `glEnable(GL_DEPTH_TEST)`). Geometry: per-vertex
`pos`/`color` in one buffer, indices in an index buffer, per-instance
`PositionScaled` in a third buffer updated each frame (`updateInstances` memcpy
into a shared buffer). Draw via `drawIndexedPrimitives:...instanceCount:`.
Matrices (`view`/`proj`/`model`) live in a uniform buffer bound to the vertex
stage.

### Shader porting (GLSL → MSL)

| GLSL | MSL | Notes |
|---|---|---|
| `BodyShader.glsl` (compute, RK4) | `integrate` kernel | Pure math — direct port. SSBO `binding=0/1` → `buffer(0)/buffer(1)`; `gl_GlobalInvocationID.x` → `thread_position_in_grid`; `dt`/`count` → constants buffer; `Body4` struct laid out to match C++. |
| `vshader.glsl` | `vertex` function | `[[stage_in]]` vertex attrs + `[[instance_id]]`; MVP from uniform buffer; `worldPos = aPos*scale + translation`. |
| `fshader.glsl` | `fragment` function | passes interpolated color. |

### Struct alignment

`Body4` is `vec4 pos, vec4 vel, float mass`. Metal pads the trailing float to 16
bytes; the C++ side must match. Define `Body4` with explicit padding once in
`Renderer.h` and mirror it exactly in MSL, so CPU/GPU/both backends agree. The
existing GLSL already uses `vec4` for the same 16-byte alignment reason.

## Build system

Single portable `CMakeLists.txt` replacing hardcoded Windows paths.

- **Dependencies.** macOS: `find_package(glfw3)` + `glm` from Homebrew
  (`brew install glfw glm`), or a vendored `external/` fallback. Metal linked as
  frameworks: `-framework Metal -framework QuartzCore -framework Cocoa
  -framework Foundation`. Windows keeps GLFW/GLM/GLAD but via `GLAD_DIR`/`GLFW_DIR`
  cache variables instead of absolute paths.
- **Backend switch.**
  ```cmake
  if(APPLE)
    set(BACKEND_SRC src/render/metal/MetalRenderer.mm)
    enable_language(OBJCXX)
    # link Metal/QuartzCore/Cocoa frameworks
  else()
    set(BACKEND_SRC src/render/gl/GLRenderer.cpp ${GLAD_DIR}/src/gl.c)
  endif()
  ```
  `main.cpp` instantiates the backend behind one `#ifdef __APPLE__` that picks
  `MetalRenderer` vs `GLRenderer` — the only conditional in the core.
- **Shaders at runtime.** Both backends read shader source from disk at startup;
  no offline shader-compile step. `.metal` ships alongside `.glsl`.
- `buildrun.bat` stays for Windows; add a short note/script for the macOS
  `cmake -B build && cmake --build build` flow.

## Verification

- **Metal (this Mac) — primary target, runnable here.** Success = window opens;
  ~600 bodies render as instanced spheres; the two heavy bodies orbit; camera
  (mouse-look/WASD) and Z/X `dt` controls work; focus-camera keys work; CLI energy
  recording writes the CSV. Driven via the `run`/`verify` skills and confirmed
  visually.
- **GL (refactored) — cannot run on macOS** (no GL 4.3). Extraction is
  behavior-preserving; confirm it compiles as far as the platform allows. Final GL
  validation is a Windows run by the user. This limitation is stated plainly, not
  claimed as passing.

## Risks

1. **Struct padding mismatch (`Body4`)** — highest risk. Mitigation: assert
   `sizeof(Body4)` on both sides; inspect first-frame output.
2. **GL refactor regressions** — mitigated by behavior-preserving moves; residual
   risk until a Windows run.
3. **Threadgroup size vs device limits** — 32 is safe everywhere.
4. **Uninitialized `next` buffer on first frame** — seed both buffers with initial
   bodies (same as GL `makeSSBOs`).
5. **GLFW Cocoa retina scaling** — use framebuffer size (not window size) for the
   drawable and depth texture.

## Out of scope

- Async compute / removing the `waitUntilCompleted` sync (future optimization).
- Vulkan/MoltenVK or any third backend.
- Precompiled `.metallib` offline shader pipeline.
- Feature changes to the simulation itself; this is a backend port at parity.
