# Building Orbits from scratch

Orbits uses a single CMake build with a per-platform graphics/compute backend:

- **macOS** → native **Metal** backend (Apple's OpenGL is frozen at 4.1 and has
  no compute shaders; this sim needs GPU compute).
- **Windows / Linux** → **OpenGL 4.3+** backend (compute shaders + SSBOs).

Both share one C++ core through the `Renderer` interface. CMake selects the
backend automatically (`if(APPLE)`).

## Dependency matrix

| Dependency | Version used / required | macOS | Windows / Linux |
|---|---|---|---|
| CMake | ≥ 3.16 (verified with 4.4.0) | ✅ | ✅ |
| C++17 compiler | Apple clang 21 (macOS); MSVC 2019+/clang/gcc elsewhere | ✅ | ✅ |
| GLFW | **3.4**, as a CMake package (`find_package(glfw3 CONFIG)`) | ✅ | ✅ |
| GLM | **1.0.3** (0.9.9+ should work), as a CMake package (`find_package(glm CONFIG)`) | ✅ | ✅ |
| Xcode Command Line Tools | 26.x (Metal/QuartzCore/Cocoa/Foundation + Objective-C++) | ✅ | — |
| GLAD | **2.x**, generated for OpenGL **4.3+** (has `src/gl.c` + `include/`) | — | ✅ |

> **Important change from the original project:** the old `CMakeLists.txt`
> linked `glfw3.lib` and `glm` via hardcoded absolute Windows paths. The new
> build resolves both with `find_package(... CONFIG)`, so GLFW and GLM must be
> discoverable as CMake packages (a vcpkg install is the easiest way on Windows;
> Homebrew on macOS). There is no longer any absolute path baked into the build.

---

## macOS  (verified on this machine)

Verified toolchain: cmake 4.4.0, Apple clang 21, glfw 3.4, glm 1.0.3,
Xcode CLT 26.6, Apple Silicon.

```sh
# 1. dependencies
xcode-select --install          # if not already installed (Metal + objc++)
brew install cmake glfw glm

# 2. configure + build (from the repo root)
cmake -B build -S . -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build

# 3. run (MUST be from the repo root — shaders load from
#    src/render/metal/shaders/ relative to the working directory)
./build/Orbits
```

`-DCMAKE_PREFIX_PATH=/opt/homebrew` lets CMake find the Homebrew config packages
(`glfw3` at `/opt/homebrew/lib/cmake/glfw3`, `glm` at `/opt/homebrew/share/glm`).
On Intel Macs use `/usr/local` instead.

---

## Windows  (expected — NOT exercised during the Metal port; validate and adjust)

The GL backend syntax-checks against real GLAD 2.0.8 headers, but it was not
built or run on Windows during this work. Treat the steps below as the intended
recipe, not a tested one.

Prerequisites:

- **CMake ≥ 3.16** and **Visual Studio 2019+** (MSVC, C++17), or clang/gcc.
- **GLFW 3.4** and **GLM** as CMake packages. Easiest with
  [vcpkg](https://vcpkg.io):
  ```powershell
  vcpkg install glfw3 glm
  ```
- **GLAD 2.x for OpenGL 4.3+.** Generate at <https://gen.glad.sh> with:
  API `gl`, version `4.3` or newer (core or compatibility), generator `C`.
  Download and unzip; the root contains `src/gl.c`, `include/glad/gl.h`, and
  `include/KHR/khrplatform.h`. (Compute shaders/SSBOs require 4.3 — a 4.1
  profile will not work.)

Configure + build:

```powershell
cmake -B build -S . ^
  -DCMAKE_TOOLCHAIN_FILE=C:/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake ^
  -DGLAD_DIR=C:/path/to/glad
cmake --build build --config Release
```

Run from the repo root (GL shaders load from `shaders/`):

```powershell
.\build\Release\Orbits.exe
```

The legacy `buildrun.bat` predates this restructure and is not updated for the
`find_package`/`GLAD_DIR` flow.

---

## Linux  (expected — not exercised)

Same GL backend as Windows.

```sh
sudo apt install cmake g++ libglfw3-dev libglm-dev   # Debian/Ubuntu
cmake -B build -S . -DGLAD_DIR=/path/to/glad
cmake --build build
./build/Orbits
```

Requires a GPU/driver exposing OpenGL 4.3+.

---

## Runtime controls & options

- **mouse** — look around; **W/A/S/D** — move camera
- **Z / X** — speed up / slow down the simulation (`dt`)
- **Q** — focus the camera on the tracked body
- **P** — toggle wireframe (~500-frame cooldown before the first toggle)
- **F / G** — capture / release cursor; **ESC** — quit

Energy recording (writes `EnergyRecords.txt` in the working directory; the
header flushes on clean exit):

```sh
./build/Orbits 1 <seconds>
```
