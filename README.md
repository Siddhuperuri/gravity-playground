<p align="center"><img src="assets/logo.svg" width="112" alt=""></p>
<h1 align="center">Gravity Playground</h1>
<p align="center">A 3D gravity simulator for Windows. Build solar systems, launch planets, merge black holes and film the result.</p>
<p align="center">
<a href="https://github.com/Siddhuperuri/gravity-playground/releases/latest"><b>Download for Windows</b></a>
&nbsp;·&nbsp; <a href="https://github.com/Siddhuperuri/gravity-playground/actions/workflows/windows-release.yml"><img src="https://github.com/Siddhuperuri/gravity-playground/actions/workflows/windows-release.yml/badge.svg" alt="Build status"></a>
</p>

![The workspace with the Solar System](docs/workspace.jpg)

## Install

1. Open the [latest release](https://github.com/Siddhuperuri/gravity-playground/releases/latest) and download `GravityPlayground-Setup-win64.exe`. To run it without installing, take `GravityPlayground-win64.zip` instead.
2. Start it. The program is not code-signed yet, so Windows may warn you: choose **More info**, then **Run anyway**.

It needs 64-bit Windows 10 or 11 and a graphics card with OpenGL 3.3. It works offline, without an account and without telemetry.

## What it does

- **Real gravity in 3D.** Every body pulls on every other. Choose between four integrators, with a Barnes-Hut octree for thousands of bodies, and watch the energy and momentum error live.
- **The Solar System on any day** from 1800 to 2050, with models by NASA and ESA.
- **What if...** the Sun became a black hole, or another star flew past? One click tries it, Ctrl+Z puts it back.
- **Ready-made scenes:** moons, double and triple stars, exoplanets, Lagrange points, galaxies, merging black holes. Or let it invent a system.
- **Launch your own:** drag to aim, and see the orbit before you let go.
- **Guided tour, cinema view and photos** at the press of a key.
- **Animation and export:** keyframes, cameras, pictures, video (with FFmpeg), glTF, OBJ, CSV and Blender.

Every object is marked Physical, Approx or Visual, to say how far to trust it. [ARCHITECTURE.md](ARCHITECTURE.md) lists what is approximate. It is not a simulation of general relativity.

| | |
|---|---|
| ![The opening animation](docs/launch.jpg) | ![Earth on the guided tour](docs/tour.jpg) |

## First keys

| Key | |
|---|---|
| Space | Play or pause |
| Ctrl+K | Find any command, object or scene |
| Shift+F11 | Guided tour |
| F11 | Cinema view, Esc leaves it |
| F12 | Take a photo |
| Right-click | Menu for the body under the pointer |

Help > Controls has the rest. All keys can be changed.

## Build it yourself

You need CMake 3.20 or newer, Git, and Visual Studio 2022 with "Desktop development with C++". The first configuration downloads the libraries.

```powershell
git clone https://github.com/Siddhuperuri/gravity-playground.git
cd gravity-playground
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
build\Release\GravityPlayground.exe
```

MinGW-w64 with Ninja works too. Every push is built and tested by GitHub Actions. A tag such as `v3.0.0` also publishes the installer.

## Licences and thanks

- The code is under the [MIT licence](LICENSE).
- **The 3D models are not.** They belong to NASA, ESA, INAF and NestaEric, and two of them (Comet 67P and BP Tau) may not be used commercially. That includes pictures and videos that show them, and this program as long as it contains them. See [ATTRIBUTION.md](ATTRIBUTION.md).
- The project grew out of the ideas in [kavan010/gravity_sim](https://github.com/kavan010/gravity_sim).
- Built with Dear ImGui, ImPlot, GLFW, GLEW, GLM, tinygltf, tinyexr, Draco, stb and nlohmann/json.
