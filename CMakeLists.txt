cmake_minimum_required(VERSION 3.24)
# The version of the project. tools/package.ps1 reads this line, and the programs show it with --version.
# Raise it before each release.
project(QuantumCosmos VERSION 1.3.0 LANGUAGES C CXX)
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
if(EMSCRIPTEN)
  # The browser build gets GLFW from Emscripten itself (-sUSE_GLFW=3), thus it does not build GLFW here.
  FetchContent_MakeAvailable(glm imgui)
else()
  FetchContent_MakeAvailable(glm glfw imgui)
endif()

if(MSVC)
  # The last name is for other computers. The compiler of 2026 makes a std::mutex without a call into the C++
  # runtime. A runtime older than version 14.38 does not know such a mutex, and the program then crashes at the
  # start. This name brings the old way back, and it works with old and new runtimes.
  add_compile_options(/MP /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX
    /D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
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
if(EMSCRIPTEN)
  # The gravity of the discs uses AVX2 instructions (8 pairs at the same time). WebAssembly has SIMD with
  # 128 bits, and Emscripten translates the AVX2 instructions to it. Thus the physics needs no change.
  target_compile_options(qc_physics PRIVATE -msimd128 -mavx2 -mfma)
endif()

# The parts 2 to 6 are for Windows. A browser has no OpenGL 4.5, thus the browser build (part 7) uses only
# the physics library above and its own small renderer. The lines are not indented, to keep the file simple.
if(NOT EMSCRIPTEN)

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

# 5. A tool that converts public map files into textures. tools/fetch_data.py and tools/fetch-seasons.ps1 use it.
add_executable(maptool tools/maptool.cpp ${MANIFEST})
target_include_directories(maptool PRIVATE third_party)

# 6. The unit tests. "ctest -j 6" runs the groups in parallel.
enable_testing()
add_executable(qc_tests tests/tests.cpp game/missions.cpp ${MANIFEST})
target_link_libraries(qc_tests PRIVATE qc_physics)
# Each file in tests/robot is also a test: a robot opens the complete program without a window and uses the menus
# with the mouse. These tests need a graphics card. "ctest -L robot" starts only them.
file(GLOB ROBOT CONFIGURE_DEPENDS tests/robot/*.txt)
# The snow needs the large maps, and these are not in Git. Without the map pack the two scripts of the snow cannot pass.
if(NOT EXISTS ${CMAKE_SOURCE_DIR}/assets/textures/h_earth.png)
  message(STATUS "No map pack in assets/textures: the robot tests of the seasons are left out")
  list(FILTER ROBOT EXCLUDE REGEX "/seasons[^/]*[.]txt$")
endif()
foreach(file ${ROBOT})
  get_filename_component(name ${file} NAME_WE)
  add_test(NAME robot_${name} COMMAND QuantumCosmos --play ${file} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(robot_${name} PROPERTIES LABELS robot TIMEOUT 300)
endforeach()
# The fall of the flat Earth is a large calculation with many threads. Thus "ctest -j" starts fewer tests beside it.
set_tests_properties(robot_earth robot_flat_earth PROPERTIES PROCESSORS 3)
# The editor opens every kind of space, runs it, saves a file and opens it again.
if(EDITOR)
  add_test(NAME editor COMMAND CosmosEditor --tour test.world.json WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(editor PROPERTIES LABELS robot TIMEOUT 300)
endif()
# The groups of the unit tests. They read the folders data and wiki, thus they run in the project folder.
# A portable build holds no path of this project, and then only this working folder finds the files.
foreach(group folding assembly tissue embryo cell files layers wiki orbits relativity ephemeris moons quantum tdse nuclear nucleus eclipse structure galaxy chemistry reactions soup life lipids accretion formation impacts plates drift collide sandbox moonbirth systems game extreme rules restart damage weather worlds handles live earth seasons cloudlook shapes ink lifecycle pacing steady quality wormparts flat evolution)
  add_test(NAME ${group} COMMAND qc_tests ${group} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endforeach()

endif() # not EMSCRIPTEN

# 7. The browser version: the solar system with the same physics, drawn with WebGL2.
# Build it with tools/build-web.ps1. It needs the Emscripten SDK.
if(EMSCRIPTEN)
  add_executable(quantumcosmos web/main.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(quantumcosmos PRIVATE ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_link_libraries(quantumcosmos PRIVATE qc_physics)
  # Dear ImGui must use GLSL ES, because WebGL2 is OpenGL ES 3.0.
  target_compile_definitions(quantumcosmos PRIVATE IMGUI_IMPL_OPENGL_ES3)
  target_compile_options(quantumcosmos PRIVATE -O2)
  # The data files go into the virtual file system of the page. Only the files of the solar system are
  # needed: 3.5 MB. The maps of the planets (220 MB) stay out.
  set(WEB_DATA planets.csv moons.csv stars.bin star_names.csv comets.csv)
  set(WEB_PRELOAD "")
  # "SHELL:" keeps the two words together. Without it, CMake sees five equal flags --preload-file and
  # removes four of them, thus em++ reads four file names as input files.
  foreach(f ${WEB_DATA})
    list(APPEND WEB_PRELOAD "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/data/${f}@/data/${f}")
  endforeach()
  target_link_options(quantumcosmos PRIVATE
    -O2 -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=1
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=134217728 -sSTACK_SIZE=1048576
    -sEXIT_RUNTIME=0 -sASSERTIONS=0 --shell-file ${CMAKE_SOURCE_DIR}/web/shell.html ${WEB_PRELOAD})
  set_target_properties(quantumcosmos PROPERTIES SUFFIX ".html")
  # The page around the program is an input of the link step. Without this line a change in it builds
  # nothing, because Ninja does not know the connection.
  set_property(TARGET quantumcosmos APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/web/shell.html)
endif()
