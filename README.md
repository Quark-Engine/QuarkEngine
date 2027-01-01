# Quark Engine

A free, open source engine for 2D and 3D games in C++.

![Quark Engine editor](https://quark-engine.github.io/images/editor.png)

[Website](https://quark-engine.github.io) · [Get started](https://quark-engine.github.io/get-started.html) · [Documentation](https://github.com/Quark-Engine/quark-engine.github.io/tree/main/docs) · [Download](https://github.com/Quark-Engine/QuarkEngine/releases)

## Features

*   **Editor:** Hierarchy, Inspector with component copy and paste, asset browser, prefabs, multi-object editing, undo and redo, dockable windows, themes, and an interface in 39 languages.
*   **3D:** `.obj`, `.glb`, `.gltf`, `.fbx` and `.iqm` models, built-in primitives, mesh and triangle editing, materials, point and directional lights with shadows, fog, bloom, tone mapping and other post-processing.
*   **2D:** Sliced sprites, sorting layers, tilemaps with Rule Tiles, 2D lights and shadows, 2D physics and a Pixel Perfect Camera.
*   **Animation:** Animation clips, state machines, blend trees, layers, retargeting between humanoid characters, root motion and IK.
*   **Game UI:** Canvas with buttons, input fields, dropdowns, layout groups and gamepad navigation, plus Dear ImGui for debug windows.
*   **Scripting:** C++ scripts compiled by the editor, with input actions, physics callbacks, signals, tweens, pathfinding, save slots and an in-game console.
*   **Particles, audio and localization:** Particle effects with curves over lifetime, 2D and 3D sound, texts of the game in several languages.
*   **Tools:** Console, frame profiler, project templates and C++ plugins that add windows and tools to the editor.
*   **Renderers:** Vulkan and OpenGL, plus Direct3D 11 and Direct3D 12 on Windows.
*   **Android:** Signed APKs and App Bundles for Google Play with touch input and OpenGL ES 3.0, built and run from the editor, which can download the Android tools itself.

## Getting Started

1.  Download the archive for Windows, Linux or macOS from the [releases page](https://github.com/Quark-Engine/QuarkEngine/releases) and unpack it.
2.  Run `QuarkEngine`.
3.  Create a project in the hub. **2D Platformer** and **2D Top-Down** are small finished games to start from.
4.  Press Play.

The Windows build includes a C++ compiler for scripts. On Linux and macOS install GCC 11 or newer, or Clang.

## Building from Source

You need CMake 3.16 or newer, Ninja and a compiler with C++20 support. Clone the repository with its submodules:

```sh
git clone --recursive https://github.com/Quark-Engine/QuarkEngine
cd QuarkEngine
```

### Windows

The MinGW toolchain is in the repository.

```sh
cmake --preset windows-mingw-release
cmake --build build-mingw-release --parallel
```

### Linux

```sh
sudo apt-get install -y ninja-build libgl1-mesa-dev libx11-dev libxrandr-dev libxi-dev libxinerama-dev libxcursor-dev libxxf86vm-dev libshaderc-dev libspirv-cross-c-shared-dev vulkan-tools libvulkan-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### macOS

```sh
brew install ninja molten-vk shaderc spirv-cross vulkan-headers vulkan-loader
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### Android Runtime

The editor builds Android games with the engine libraries in `toolchain/Android`. Release archives contain them; from source, build them with the Android SDK, NDK and a JDK 17:

```sh
ANDROID_HOME=/path/to/sdk JAVA_HOME=/path/to/jdk bash scripts/build_android_runtime.sh
```

### Unit Tests

Add `-DQUARK_BUILD_TESTS=ON` when you configure CMake, then run `QuarkEngineTests` from the `bin` folder of the build.

## Controls

| Key | Action |
|-----|--------|
| **Right Mouse Button (hold)** | Look around in the Scene view |
| **W, A, S, D, Q, E** | Fly while the right mouse button is held; **Shift** moves faster |
| **F** | Focus on the selected object |
| **P**, **R**, **S** | Move, rotate and scale tools |
| **Ctrl** (while dragging a gizmo) | Snap to steps |
| **F2** | Rename the selected object |
| **Ctrl + S**, **Ctrl + Shift + S** | Save, save as |
| **Ctrl + Z**, **Ctrl + Y** | Undo, redo |
| **Ctrl + C**, **Ctrl + V**, **Ctrl + D** | Copy, paste, duplicate |
| **Ctrl + G** | Group the selected objects |
| **Ctrl + Shift + N** | Create an empty object |
| **Ctrl + Shift + F** | Align the selected object with the view |
| **Delete** | Delete the selected objects |

## Project Structure

*   `src/`, `include/`: The engine and the editor.
*   `include/QuarkEngine/`: The SDK for scripts and plugins.
*   `quark-libs/QuarkCore/`: The rendering, window, input and audio library, a submodule.
*   `assets/`: Shaders, fonts, translations and project templates of the editor.
*   `plugins/`: Example plugins.
*   `tests/`: Unit tests.

## License

Quark Engine is licensed under the MIT License, see [LICENSE](LICENSE). Third-party libraries, fonts and the bundled Windows toolchain keep their own licenses, see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

<div align="center">

Copyright (c) 2026 valme Pty Ltd

</div>
