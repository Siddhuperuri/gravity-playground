# Architecture

How the 3D gravity simulator is built.
The original prototypes, [kavan010/gravity_sim](https://github.com/kavan010/gravity_sim), are not part of the build or of this repository.

## Units (SI)

All simulation state uses SI units in double precision. Space is three-dimensional; most preset orbits lie in or near the XY plane, with +Z up.

| Quantity | Unit |
|---|---|
| Length, position, radius | m |
| Mass | kg |
| Time | s |
| Velocity | m/s |
| Acceleration | m/s² |
| G | 6.67430e-11 m³ kg⁻¹ s⁻² |

Other units (AU, days, km) exist only at the edges: astronomy data import and UI display. Convert there, never inside physics.

## Coordinate spaces

1. **World**: `glm::dvec3`, metres. The only authoritative positions.
2. **Camera-relative**: `glm::vec3(worldPos - cameraPos)`. Subtract **in double first**, then narrow to float. Narrowing first loses all small-scale detail at astronomical distances (float spacing at 1 AU is about 16 km).
3. **Screen / NDC**: `Camera3D` turns camera-relative positions and projects them, in perspective or orthographically. `Projection.hpp` (C++) and `project.glsl` (shaders) must agree.

The camera position, angles and zoom are stored in double. Picking runs the chain in reverse and ends in world space.

## Modules

| Directory | Owns | May depend on |
|---|---|---|
| `physics/` | Bodies, forces (direct sum and Barnes-Hut octree), dark-matter halos, integrators, collisions, orbit prediction | GLM only |
| `astronomy/` | Real-body constants, presets, system and structure generators, orbital elements, relativistic approximations, cosmic events | `physics/` |
| `rendering/` | Camera, OpenGL, shaders, model loading, LOD | `physics/`, `astronomy/` (read only) |
| `ui/` | Input, panels, time controls, unit formatting | `physics/`, `astronomy/`, `rendering/` |
| `animation/` | Keyframes, cameras, markers | `physics/`, `astronomy/` |
| `serialization/` | Save and load of scenarios | `physics/`, `astronomy/`, `animation/` |
| `export/` | Pictures, video, 3D and data files, other programs (ffmpeg, Blender) | all of the above except `rendering/` and `ui/` |

Rules:

- `physics/` includes no OpenGL, GLFW, UI or file I/O headers, so it can run and be tested headless.
- `rendering/` never writes simulation state.
- `ui/` changes state through `physics/` or `astronomy/` interfaces; it does not integrate motion.
- `serialization/` stores SI values and asset identifiers, never GPU handles or screen coordinates.

## Workstation UI

- The window has no frame of its own. GLFW is told so, but Windows still sees the styles of a normal window, so snapping, animations and the shadow work; `WM_NCCALCSIZE` makes the frame nothing. `CommandBar` draws the title bar and `Window::setCaption` says which parts of it drag the window. While Windows moves or resizes the window it keeps `pollEvents`, and `whileDragged` draws the frames.
- `LaunchScreen` runs before everything that uses shaders or models is built. It plays the logo while other threads decode the models, then compiles the shaders, uploads the models and draws one hidden picture at the chosen quality, a few steps per frame. `Shader::Prepare` keeps what it compiled for the next `LoadFromFiles`. Then it asks for consent if `AppSettings::acceptedLegal` is below `kLegalVersion`. Tests build `Application` without it.
- `Motion` holds all interface movement: it depends on time, not on frames, and does nothing if animations are off in Windows or in the settings. Use the `Button`, `Checkbox`, `Combo` and slider functions of `Widgets.hpp` in place of ImGui's, so that they feel alike. `ImGuiLayer::settleWindows` moves finished shapes, so every menu and dialog fades in without code of its own.
- One frame: `MainWorkstationUI::Draw` lays out the panels, then `Application` carries out what they asked for (`UiActions`), handles viewport input, steps physics, renders into the viewport's framebuffer and draws labels on top. The framebuffer is resized before `ImGui::Image` uses it.
- Panels get a `UiContext`. They edit the selected body and the options directly; anything that removes bodies goes through `UiActions`. `BodyEditRecorder` compares bodies before and after an edit and hands the difference to `CommandHistory`, which undoes and redoes it.
- `io.WantCaptureMouse` is true over the viewport too, since it is an ImGui window. Input is therefore gated by whether the viewport image itself is hovered.
- `DiagnosticsPanel` keeps the newest 2000 samples. Energy costs O(N^2), so above 500 bodies it is computed on a copy in another thread.
- `LayoutPreset` names the workspaces. `buildLayout` holds what each one shows. They are saved by name, and unknown names fall back to General. Below 62 text heights of width both sidebars share one place. The layout is rebuilt when the text size changes or the window crosses that width.
- `BuildMapOverlay` gives the names and orbit ellipses over the picture. It only reads the world, is tested without OpenGL, and is not part of rendered pictures or videos.
- The cinema view draws the picture in a window of its own and only keeps the dock layout alive, so the panels return to where they were. `Tour` moves the camera for the guided tour and never the bodies; `Application` slows time while it runs.
- `RunWhatIf` changes the world for one experiment. `Application` first remembers the whole scene, because undoing has to bring back bodies that were swallowed since.
- The logo is drawn by `tools/make_logo.py`, which writes the icon, the picture in the program and the one in the installer.
- `LibraryPanel` reads sources and licences from `assets/asset_manifest.json`, and pictures from `assets/thumbnails/`. After a change to the catalog, build and run the `make_thumbnails` target.
- Settings, autosaves and bakes live in `%APPDATA%/GravityPlayground`. An autosave that is still there at the next start means the program crashed, and is offered for recovery. It stays until the user has answered. One that cannot be read is kept as `unreadable-backup.gplay.json`.

## Animation, baking and rendering

- A frame of the timeline lasts `timeScale / fps` simulated seconds. The display's frame rate never matters.
- Keys for the whole scene (playback speed, particles) have target 0. Playback speed changes how much time a frame covers and is part of `BakeHash`. Visual channels never touch mass or radius.
- `CameraTarget` holds the id of a body. Between two keys the camera glides from one body to the other. `MakeCameraPath` writes the camera moves as ordinary keys.
- `SimulationBake` records a run to a file, which is read back frame by frame. `BakeHash` covers everything that affects motion, so an outdated bake is noticed and an old one is found again.
- `RenderQueue` works between the program's own frames, on the thread that owns OpenGL, and uses the same `SceneRenderer` as the viewport. It draws from a bake, so results repeat exactly. It must be updated before the panels are drawn, because they show its preview.
- A sequence is written as numbered pictures beside a `render.json` with a key of the scene and settings. The same key goes on after the pictures that exist; another key is refused unless the user asks to replace.
- ffmpeg runs on the finished frames, without a shell, in a job object that ends it with the program.

## Exports

- `CollectScene` samples the bake once into an `ExportScene`; every writer uses that. `Gltf.cpp` is the only file that knows tinygltf, for reading and writing.
- 3D formats use the view's height as 20 units, and can draw bodies larger than they are. The real numbers go along as custom properties.
- `.blend`, USD, Alembic and FBX are written by Blender itself: `assets/blender/export_to_blender.py`, built into the program, reads `scene_data.json`. Without Blender the user gets the script, the data and a README.
- `RunExport` reads every file back before it reports success; Blender reopens the files it makes. `DescribeExport` lists what this scene keeps, changes and loses in the format. Update it when a writer learns something new.
- HDF5 is not linked. CSV and JSON hold the same data.

## What is approximate

Everything carries a `ModelingKind`: `Physical`, `Approximate` or `ProceduralVisual`.

- **Barnes-Hut** replaces the direct sum above 300 gravitating bodies. Mean force error is below 1.5% at an opening angle of 0.5.
- **Inspiral** removes the orbital energy that Peters' quadrupole formula gives for gravitational waves. No spacetime is simulated.
- **Tidal disruption** turns a body inside the Roche limit into test particles that keep its mass and momentum.
- **Lensing** bends the finished picture with the point-lens equation; the Einstein radius is chosen for looks. Black holes are drawn after it.
- **Supernovae, bursts and waves** are procedural pictures. Only the optional blast changes velocities.
- **Roche limits, Hill spheres and Lagrange points** are drawn from two-body formulas; the overlays never change the motion.
- **Particles** in galaxies and the cosmic web each stand for many stars or galaxies and never collide.

- **Dates**: `Calendar.hpp` counts days from noon on 1 January 2000 and ignores leap seconds. The planets start from JPL's mean elements for 1800 to 2050, the Moon from its largest periodic terms, within about a degree. From there the simulation moves them, so long runs drift from the real sky. Other moons, asteroids and comets are not placed by date.

Test particles (`affectsGravity = false`) feel gravity but exert none and never collide with each other.

## Speed and testing

- Bodies are sorted along a Z-shaped curve; blocks of 16 neighbours share one walk through the octree and one force loop. The direct solver uses the same loop.
- `ParallelFor` spreads the blocks over the cores. It is not OpenMP, because Visual Studio's version needs an extra DLL. A block reads shared data that nobody changes and writes only its own bodies, so results are identical for any number of threads.
- Circles, models, overlays and trails outside the view are dropped by `Camera3D` before upload.
- Wrap new draw calls in `GL_CHECK(...)`. Debug builds then report OpenGL errors with file and line.
- `ctest -L headless` runs everything in `gravity_core` and `gravity_export` without a window. Tests labelled `gpu` skip themselves without OpenGL 3.3.

## Scene files and assets

- Scenes are JSON named `*.gplay.json` (or `*.gplay`, which Windows can link to the program), with `"app": "GravityPlayground"` and `"schemaVersion": 2`. Version 1 (flat) still loads. An optional `simulation.startDay` holds the date. Units are SI and numbers survive a round trip exactly.
- Loading checks every value and returns a readable reason instead of a scene if anything is wrong. Raise `schemaVersion` when old files can no longer be read as they are.
- Saving writes a temporary file, then renames it, so a failed save leaves the old file alone.
- `modelPath` is a bare file name in `assets/models/`; paths are refused, so a scene cannot point elsewhere on the disk.
- Shaders and sample scenes are built into the program (`cmake/EmbedAssets.cmake`). A shader in `assets/shaders/` beside the program replaces the built-in one.
- Models are looked up in `assets/models/` beside the program, then in the working directory. The build and the package put them there.

## Installer

`installer/GravityPlayground.iss` packs what `cmake --install` puts into `dist/GravityPlayground`. GitHub Actions builds, installs and uninstalls it. Windows only sees `.json` in `scene.gplay.json`, so such files get a menu entry instead of a double click; `.gplay` files open directly.

## Hero models (LOD)

The `.glb` files in `assets/models/` are 3D visuals drawn at the bodies. They never affect mass, radius or collisions.

- Each body's model sits at its camera-relative position and is seen by the same `Camera3D` as everything else.
- At load, normalize the mesh to a unit bounding sphere, then scale by the body's physical radius. Do not trust the file's native scale or origin.
- LOD is chosen by projected radius in pixels:
  - **Below 6 px**: an instanced circle facing the camera with a minimum on-screen size, so bodies never vanish.
  - **6 to 9 px**: the `.glb` model, with the circle fading out over it so the switch does not pop.
  - **Above 9 px**: the model alone.
- If a model includes rings or a disc, `modelBodyFraction` in the catalog keeps the body itself at its true size.
- Models of the starting scene are loaded up front, others on first use; the circle stays if a model fails to load.
- Model rotation is cosmetic and separate from physics state.

| Body | File |
|---|---|
| Sun | `Sun_1_1391000.glb` |
| Mercury | `Mercury_1_4878.glb` |
| Venus | `Venus_1_12103.glb` |
| Earth (with clouds) | `EarthClouds_1_12756.glb` |
| Moon | `Moon_NASA_LRO_15k_Grid_Small.glb` |
| Mars | `24881_Mars_1_6792.glb` |
| Jupiter | `Jupiter_1_142984.glb` |
| Saturn | `Saturn_1_120536.glb` |
| Uranus | `Uranus_1_51118.glb` |
| Neptune | `Neptune_1_49528.glb` |
| Vesta | `Vesta_1_100.glb` |
| Bennu | `Bennu_1_1.glb` |
| Comet 67P | `esa_rosetta_-_comet_67p_3d_printable.glb` |
| Black hole | `black_hole.glb` |
| BP Tauri (star) | none; drawn as a circle, because `BP Tauri.glb` is a cutaway of its surroundings. It can still be picked in the Inspector |

Numbers in the filenames look like diameters in km, but radii must come from `astronomy/`, not from filenames.
