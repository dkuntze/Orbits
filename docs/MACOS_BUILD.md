# Building and Running on macOS (Metal backend)

The macOS build uses a native **Metal** rendering + compute backend instead of
OpenGL. This is required because Apple's OpenGL is frozen at 4.1 and has no
compute-shader support, while this simulation relies on GPU compute (RK4
integration). The Metal backend shares the same C++ core as the OpenGL build via
the `Renderer` interface (see `docs/superpowers/specs/2026-07-17-metal-macos-port-design.md`).

## Prerequisites

```sh
brew install cmake glfw glm
```

Requires the Xcode command-line tools (`xcode-select --install`) for the Metal
frameworks and the Objective-C++ compiler.

## Build

```sh
cmake -B build -S . -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build
```

(`-DCMAKE_PREFIX_PATH=/opt/homebrew` helps CMake find the Homebrew-installed
`glfw3` and `glm` config packages on Apple Silicon.)

## Run

Run from the **repository root** — shaders are loaded at runtime from
`src/render/metal/shaders/` relative to the working directory:

```sh
./build/Orbits
```

Controls:

- **mouse** — look around
- **W / A / S / D** — move the camera
- **Z / X** — speed up / slow down the simulation (`dt`)
- **Q** — focus the camera on the tracked body (`FocusBody`)
- **P** — toggle wireframe (≈500-frame cooldown before the first toggle)
- **F / G** — capture / release the cursor
- **ESC** — quit

### Energy recording

```sh
./build/Orbits 1 <seconds>
```

The first argument must be `1` to enable recording; the second is the run
duration. This writes `EnergyRecords.txt` in the working directory (the header
flushes on clean exit).

## Windows / Linux (OpenGL backend)

The OpenGL 4.3+ backend (`src/render/gl/`) is selected automatically on
non-Apple platforms. It uses GLAD 2.x — configure with the path to your GLAD
root (the folder containing `src/gl.c` and `include/`):

```sh
cmake -B build -S . -DGLAD_DIR=/path/to/glad
cmake --build build
```

You may also need to point CMake at your `glfw3` and `glm` installs
(`-Dglfw3_DIR=... -Dglm_DIR=...`).
