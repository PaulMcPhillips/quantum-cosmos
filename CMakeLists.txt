cmake_minimum_required(VERSION 3.24)
# The version of the project. tools/package.ps1 reads this line, and the programs show it with --version.
# Raise it before each release.
project(QuantumCosmos VERSION 1.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# CMake downloads the source of each library into the build folder. It installs nothing.
include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glm URL https://github.com/g-truc/glm/archive/refs/tags/1.0.3.tar.gz DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_Declare(glfw URL https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz DOWNLOAD_EXTRACT_TIMESTAMP ON)
# The "docking" branch of Dear ImGui has panels that the user can move and combine. The editor needs this.
FetchContent_Declare(imgui URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1-docking.tar.gz DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(glm glfw imgui)

if(MSVC)
  add_compile_options(/MP /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX)
  # Windows then gives all programs file names in UTF-8. See the comment in this file.
  set(MANIFEST ${CMAKE_SOURCE_DIR}/engine/platform/utf8.manifest)
endif()

# The program has three layers. A layer knows only the layers above it in this file:
#   physics  ->  engine  ->  game, editor
# The test "layers" checks this rule.

# 1. The physics library. It has no graphics code.
file(GLOB PHYSICS CONFIGURE_DEPENDS engine/core/*.cpp engine/core/*.h engine/physics/*.cpp engine/physics/*.h)
add_library(qc_physics STATIC ${PHYSICS})
target_link_libraries(qc_physics PUBLIC glm::glm)
target_include_directories(qc_physics PUBLIC ${CMAKE_SOURCE_DIR})
# Every part of the program can show the version. PUBLIC, thus the game and the editor also see it.
target_compile_definitions(qc_physics PUBLIC QC_VERSION="${PROJECT_VERSION}")
# The program looks for its data in the folder of the program and in the current folder. The path of the
# source folder is the last chance, because a build folder can be on a different disk. A package for other
# people must not hold this path: build it with -DQC_PORTABLE=ON.
option(QC_PORTABLE "Do not compile the path of the source folder into the program" OFF)
if(NOT QC_PORTABLE)
  target_compile_definitions(qc_physics PRIVATE QC_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
if(MSVC)
  target_compile_options(qc_physics PRIVATE /W3 /arch:AVX2)
endif()

# 2. The engine: pictures, spaces, window and controls. It has no rules of a game.
file(GLOB ENGINE CONFIGURE_DEPENDS engine/render/*.cpp engine/render/*.h engine/world/*.cpp engine/world/*.h
     engine/spaces/*.cpp engine/spaces/*.h engine/platform/*.cpp engine/platform/*.h engine/ui/*.cpp engine/ui/*.h)
add_library(qc_engine STATIC ${ENGINE}
  ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(qc_engine PUBLIC third_party ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(qc_engine PUBLIC qc_physics glfw)
# Dear ImGui then tells engine/platform/robot.cpp where each button is. The robot uses this for tests.
target_compile_definitions(qc_engine PUBLIC IMGUI_ENABLE_TEST_ENGINE)

# 3. The game "Quantum Cosmos".
file(GLOB GAME CONFIGURE_DEPENDS game/*.cpp game/*.h game/scenes/*.cpp game/scenes/*.h)
add_executable(QuantumCosmos ${GAME} ${MANIFEST})
target_link_libraries(QuantumCosmos PRIVATE qc_engine)

# 4. The editor "Cosmos Editor".
file(GLOB EDITOR CONFIGURE_DEPENDS editor/*.cpp editor/*.h)
if(EDITOR)
  add_executable(CosmosEditor ${EDITOR} ${MANIFEST})
  target_link_libraries(CosmosEditor PRIVATE qc_engine)
endif()

# 5. A tool that converts public map files into textures. "tools/fetch_data.py maps" uses it.
add_executable(maptool tools/maptool.cpp ${MANIFEST})
target_include_directories(maptool PRIVATE third_party)

# 6. The unit tests. "ctest -j 6" runs the groups in parallel.
enable_testing()
add_executable(qc_tests tests/tests.cpp game/missions.cpp ${MANIFEST})
target_link_libraries(qc_tests PRIVATE qc_physics)
# Each file in tests/robot is also a test: a robot opens the complete program without a window and uses the menus
# with the mouse. These tests need a graphics card. "ctest -L robot" starts only them.
file(GLOB ROBOT CONFIGURE_DEPENDS tests/robot/*.txt)
foreach(file ${ROBOT})
  get_filename_component(name ${file} NAME_WE)
  add_test(NAME robot_${name} COMMAND QuantumCosmos --play ${file} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(robot_${name} PROPERTIES LABELS robot TIMEOUT 300)
endforeach()
# The editor opens every kind of space, runs it, saves a file and opens it again.
if(EDITOR)
  add_test(NAME editor COMMAND CosmosEditor --tour test.world.json WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(editor PROPERTIES LABELS robot TIMEOUT 300)
endif()
# The groups of the unit tests. They read the folders data and wiki, thus they run in the project folder.
# A portable build holds no path of this project, and then only this working folder finds the files.
foreach(group folding assembly tissue embryo cell files layers wiki orbits relativity ephemeris moons quantum tdse nuclear nucleus eclipse structure galaxy chemistry reactions soup life lipids accretion formation impacts plates drift collide sandbox moonbirth systems game extreme rules restart damage)
  add_test(NAME ${group} COMMAND qc_tests ${group} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endforeach()
