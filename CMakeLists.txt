cmake_minimum_required(VERSION 3.20)
project(GravityPlayground VERSION 3.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The program must run on a clean PC, so nothing may need the Visual C++ or MinGW DLLs. For libraries too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MINGW)
    add_link_options(-static -static-libgcc -static-libstdc++)
endif()

option(BUILD_TESTING "Build the tests" ON)

# Dependencies ---------------------------------------------------------------
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "")
set(GLFW_BUILD_TESTS OFF CACHE BOOL "")
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "")
set(GLFW_INSTALL OFF CACHE BOOL "")
set(glew-cmake_BUILD_SHARED OFF CACHE BOOL "")
set(glew-cmake_BUILD_STATIC ON CACHE BOOL "")
set(ONLY_LIBS ON CACHE BOOL "")
set(JSON_BuildTests OFF CACHE BOOL "")

FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4)
FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.3)
FetchContent_Declare(glew
    GIT_REPOSITORY https://github.com/Perlmint/glew-cmake.git
    GIT_TAG glew-cmake-2.3.1)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.93.1-docking)
FetchContent_Declare(implot
    GIT_REPOSITORY https://github.com/epezent/implot.git
    GIT_TAG v1.1)
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0)
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)
FetchContent_Declare(tinygltf
    GIT_REPOSITORY https://github.com/syoyo/tinygltf.git
    GIT_TAG v2.9.7
    SOURCE_SUBDIR header-only)  # no such folder: skips its CMake project, we only need the header
FetchContent_Declare(tinyexr
    GIT_REPOSITORY https://github.com/syoyo/tinyexr.git
    GIT_TAG v1.0.13
    SOURCE_SUBDIR header-only)
FetchContent_Declare(draco  # decodes assets/models/BP Tauri.glb
    GIT_REPOSITORY https://github.com/google/draco.git
    GIT_TAG 1.5.7
    GIT_SHALLOW TRUE
    GIT_SUBMODULES "")

FetchContent_MakeAvailable(glfw glm glew imgui implot nlohmann_json stb tinygltf tinyexr draco)
# Builds only the Draco library, not its command-line tools, and keeps both out of `cmake --install`.
set_property(DIRECTORY ${draco_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL ON)
set_property(DIRECTORY ${glew_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL ON)

add_library(GLEW::GLEW ALIAS libglew_static)

find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

# imgui, implot and stb ship no CMake files.
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

add_library(implot STATIC
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp)
target_include_directories(implot PUBLIC ${implot_SOURCE_DIR})
target_link_libraries(implot PUBLIC imgui)

add_library(stb INTERFACE)
target_include_directories(stb INTERFACE ${stb_SOURCE_DIR})

# SYSTEM is searched last, so the json and stb copies bundled with tinygltf are never picked up.
add_library(tinygltf INTERFACE)
target_include_directories(tinygltf SYSTEM INTERFACE
    ${tinygltf_SOURCE_DIR} ${draco_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})  # draco_features.h is generated
if(TARGET draco_static)
    target_link_libraries(tinygltf INTERFACE draco_static)
else()
    target_link_libraries(tinygltf INTERFACE draco)  # its name on MSVC
endif()

# Project --------------------------------------------------------------------
if(MSVC)
    add_compile_options(/utf-8)
endif()

set(EMBEDDED_ASSETS ${CMAKE_BINARY_DIR}/generated/EmbeddedAssets.hpp)
file(GLOB EMBEDDED_FILES CONFIGURE_DEPENDS
    assets/shaders/*.vert assets/shaders/*.frag assets/shaders/*.glsl assets/presets/*.gplay.json assets/blender/*.py assets/asset_manifest.json)
add_custom_command(OUTPUT ${EMBEDDED_ASSETS}
    COMMAND ${CMAKE_COMMAND} -DASSETS=${CMAKE_SOURCE_DIR}/assets -DOUTPUT=${EMBEDDED_ASSETS} -P ${CMAKE_SOURCE_DIR}/cmake/EmbedAssets.cmake
    DEPENDS ${EMBEDDED_FILES} cmake/EmbedAssets.cmake
    VERBATIM)

# Headless core: physics, astronomy, serialization. Never link GL, GLFW or ImGui here.
add_library(gravity_core STATIC
    ${EMBEDDED_ASSETS}
    src/astronomy/GravityField.cpp
    src/astronomy/ObjectCatalog.cpp
    src/astronomy/OrbitalMechanics.cpp
    src/astronomy/PhenomenaManager.cpp
    src/astronomy/RelativisticEffects.cpp
    src/astronomy/SceneCatalog.cpp
    src/astronomy/StructureGenerator.cpp
    src/astronomy/SystemGenerator.cpp
    src/astronomy/WhatIf.cpp
    src/animation/Animation.cpp
    src/astronomy/Simulation.cpp
    src/core/AppSettings.cpp
    src/physics/SimulationBake.cpp
    src/core/AssetManifest.cpp
    src/core/AssetPaths.cpp
    src/core/CommandHistory.cpp
    src/core/FileIO.cpp
    src/core/KeyMap.cpp
    src/core/version.cpp
    src/export/RenderSettings.cpp
    src/physics/CollisionSystem.cpp
    src/physics/Integrator.cpp
    src/physics/Orbits.cpp
    src/physics/ParallelFor.cpp
    src/physics/PhysicsWorld.cpp
    src/physics/Octree.cpp
    src/serialization/SceneSerializer.cpp)
target_include_directories(gravity_core PUBLIC src PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_compile_definitions(gravity_core PRIVATE GRAVITY_VERSION="${PROJECT_VERSION}")
target_link_libraries(gravity_core PUBLIC glm::glm nlohmann_json::nlohmann_json Threads::Threads)
if(NOT MSVC)
    # Nobody reads errno after sqrt, and setting it keeps the force loop from being vectorized.
    target_compile_options(gravity_core PRIVATE -fno-math-errno)
endif()

# Files for other programs: pictures, videos, 3D scenes and data. Headless too.
add_library(gravity_export STATIC
    src/export/ChildProcess_win32.cpp
    src/export/BlenderExporter.cpp
    src/export/ExportManager.cpp
    src/export/Gltf.cpp
    src/export/ImageWriter.cpp
    src/export/VideoEncoder.cpp)
target_include_directories(gravity_export SYSTEM PRIVATE ${tinyexr_SOURCE_DIR})
target_link_libraries(gravity_export PUBLIC gravity_core PRIVATE stb tinygltf)

# Window and OpenGL code, separate from the executable so tests can link it.
add_library(gravity_rendering STATIC
    src/core/Window.cpp
    src/rendering/BloomPass.cpp
    src/rendering/Camera3D.cpp
    src/rendering/CelestialOverlayRenderer.cpp
    src/rendering/Framebuffer.cpp
    src/rendering/GlCheck.cpp
    src/rendering/GlHandle.cpp
    src/rendering/GridRenderer.cpp
    src/rendering/InstancedCircleRenderer.cpp
    src/rendering/LensingPass.cpp
    src/rendering/Model3D.cpp
    src/rendering/ModelManager.cpp
    src/rendering/ModelRenderer.cpp
    src/rendering/PhenomenaRenderer.cpp
    src/rendering/RenderQueue.cpp
    src/rendering/SceneRenderer.cpp
    src/rendering/ScienceOverlay.cpp
    src/rendering/MapOverlay.cpp
    src/rendering/Shader.cpp
    src/rendering/StarfieldRenderer.cpp
    src/rendering/Thumbnails.cpp
    src/rendering/TrailRenderer.cpp)
target_compile_definitions(gravity_rendering
    PUBLIC GLFW_INCLUDE_NONE)  # GLEW provides GL
target_link_libraries(gravity_rendering
    PUBLIC gravity_export glfw GLEW::GLEW OpenGL::GL
    PRIVATE stb dwmapi)

add_library(gravity_ui STATIC
    src/core/FileDialog_win32.cpp
    src/core/Input.cpp
    src/core/SystemStats_win32.cpp
    src/ui/AnimationUi.cpp
    src/ui/CameraEditorPanel.cpp
    src/ui/CommandBar.cpp
    src/ui/CommandPalette.cpp
    src/ui/Emblem.cpp
    src/ui/LaunchScreen.cpp
    src/ui/Motion.cpp
    src/ui/DopeSheetPanel.cpp
    src/ui/ExportModal.cpp
    src/ui/GraphEditorPanel.cpp
    src/ui/DiagnosticsPanel.cpp
    src/ui/ImGuiLayer.cpp
    src/ui/InspectorPanel.cpp
    src/ui/LibraryPanel.cpp
    src/ui/MainWorkstationUI.cpp
    src/ui/OutlinerPanel.cpp
    src/ui/PerformancePanel.cpp
    src/ui/RenderStudioPanel.cpp
    src/ui/SettingsWindow.cpp
    src/ui/SystemGeneratorModal.cpp
    src/ui/Theme.cpp
    src/ui/Tour.cpp
    src/ui/Transform.cpp
    src/ui/ViewportController.cpp
    src/ui/Widgets.cpp)
target_link_libraries(gravity_ui PUBLIC gravity_rendering imgui implot PRIVATE comdlg32 ole32 shell32 uuid psapi)

add_executable(GravityPlayground
    src/main.cpp
    src/core/Application.cpp)
target_link_libraries(GravityPlayground PRIVATE gravity_ui)
if(MSVC)
    target_link_options(GravityPlayground PRIVATE /ENTRY:mainCRTStartup)  # a window program that starts at main()
endif()

# File details and icon in Explorer.
if(EXISTS ${CMAKE_SOURCE_DIR}/assets/icon.ico)
    set(GRAVITY_ICON_LINE "GLFW_ICON ICON \"${CMAKE_SOURCE_DIR}/assets/icon.ico\"")  # GLFW takes the window's icon from this name
endif()
enable_language(RC)
configure_file(assets/app.rc ${CMAKE_BINARY_DIR}/generated/app.rc @ONLY)
target_sources(GravityPlayground PRIVATE ${CMAKE_BINARY_DIR}/generated/app.rc)

# The program finds its models beside itself, so the folder can be moved or packed as it is.
add_custom_command(TARGET GravityPlayground POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/models $<TARGET_FILE_DIR:GravityPlayground>/assets/models
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/thumbnails $<TARGET_FILE_DIR:GravityPlayground>/assets/thumbnails)
# Copying happens after linking, so link again when an asset changes.
file(GLOB GRAVITY_MODELS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/models/* ${CMAKE_SOURCE_DIR}/assets/thumbnails/*.png)
set_target_properties(GravityPlayground PROPERTIES WIN32_EXECUTABLE ON LINK_DEPENDS "${GRAVITY_MODELS}")

# Package --------------------------------------------------------------------
# `cmake --install build --prefix <folder>` makes a folder that runs on any PC; `cpack -C Release` zips it.
file(READ ${glew_SOURCE_DIR}/include/GL/glew.h GLEW_LICENSE)  # this copy of GLEW has no licence file
string(FIND "${GLEW_LICENSE}" "#ifndef" length)
string(SUBSTRING "${GLEW_LICENSE}" 0 ${length} GLEW_LICENSE)
set(LICENSES "")
foreach(file IN ITEMS ${draco_SOURCE_DIR}/LICENSE ${glfw_SOURCE_DIR}/LICENSE.md ${glm_SOURCE_DIR}/copying.txt
        ${imgui_SOURCE_DIR}/LICENSE.txt ${implot_SOURCE_DIR}/LICENSE ${nlohmann_json_SOURCE_DIR}/LICENSE.MIT
        ${stb_SOURCE_DIR}/LICENSE ${tinygltf_SOURCE_DIR}/LICENSE ${tinyexr_SOURCE_DIR}/LICENSE)
    file(READ ${file} text)
    cmake_path(GET file PARENT_PATH library)
    cmake_path(GET library FILENAME library)
    string(REPLACE "-src" "" library ${library})
    string(APPEND LICENSES "===== ${library} =====\n\n${text}\n\n")
endforeach()
file(WRITE ${CMAKE_BINARY_DIR}/generated/THIRD_PARTY_LICENSES.txt "${LICENSES}===== glew =====\n\n${GLEW_LICENSE}\n")

install(TARGETS GravityPlayground RUNTIME DESTINATION .)
install(DIRECTORY assets/models/ DESTINATION assets/models FILES_MATCHING PATTERN "*.glb")
install(DIRECTORY assets/thumbnails/ DESTINATION assets/thumbnails FILES_MATCHING PATTERN "*.png")
install(DIRECTORY assets/presets/ DESTINATION assets/presets FILES_MATCHING PATTERN "*.gplay.json")
install(FILES README.txt ATTRIBUTION.md ${CMAKE_BINARY_DIR}/generated/THIRD_PARTY_LICENSES.txt DESTINATION .)
install(FILES LICENSE DESTINATION . OPTIONAL)
set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_FILE_NAME GravityPlayground-win64)
include(CPack)

# Tests ----------------------------------------------------------------------
if(BUILD_TESTING)
    set(INSTALL_GTEST OFF CACHE BOOL "")
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0)
    FetchContent_MakeAvailable(googletest)

    enable_testing()
    include(GoogleTest)
    add_executable(gravity_tests
        src/rendering/Camera3D.cpp  # pure maths, so it can be tested without OpenGL
        src/rendering/ScienceOverlay.cpp
        src/rendering/MapOverlay.cpp
        src/ui/Transform.cpp
        tests/test_camera3d.cpp
        tests/test_science.cpp
        tests/test_transform.cpp
        tests/test_catalog.cpp
        tests/test_animation.cpp
        tests/test_bake.cpp
        tests/test_collisions.cpp
        tests/test_history.cpp
        tests/test_settings.cpp
        tests/test_export.cpp
        tests/test_generators.cpp
        tests/test_kepler.cpp
        tests/test_orbital_mechanics.cpp
        tests/test_orbits.cpp
        tests/test_performance_determinism.cpp
        tests/test_phenomena.cpp
        tests/test_physics_world.cpp
        tests/test_octree.cpp
        tests/test_relativistic.cpp
        tests/test_sanity.cpp
        tests/test_serialization.cpp
        tests/test_timestep.cpp)
    target_link_libraries(gravity_tests PRIVATE gravity_export stb GTest::gtest_main)
    target_compile_definitions(gravity_tests PRIVATE GRAVITY_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
    add_executable(gravity_render_tests tests/test_models.cpp tests/test_rendering.cpp tests/test_viewport.cpp
        tests/test_workstation.cpp)
    target_link_libraries(gravity_render_tests PRIVATE gravity_ui GTest::gtest_main)
    target_compile_definitions(gravity_render_tests PRIVATE GRAVITY_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
    add_dependencies(gravity_render_tests GravityPlayground)  # which copies the models they load
    add_executable(make_thumbnails EXCLUDE_FROM_ALL tests/make_thumbnails.cpp)
    target_link_libraries(make_thumbnails PRIVATE gravity_rendering)
    # `ctest -L headless` needs no window or graphics card. The others skip themselves without OpenGL 3.3.
    gtest_discover_tests(gravity_tests PROPERTIES LABELS headless)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
        add_test(NAME BlenderScript.IsValidPython COMMAND ${Python3_EXECUTABLE} -c
            "import ast,sys; ast.parse(open(sys.argv[1], encoding='utf-8').read())" ${CMAKE_SOURCE_DIR}/assets/blender/export_to_blender.py)
        set_tests_properties(BlenderScript.IsValidPython PROPERTIES LABELS headless)
    endif()
    gtest_discover_tests(gravity_render_tests PROPERTIES LABELS gpu)
endif()
