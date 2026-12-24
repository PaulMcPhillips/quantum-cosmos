cmake_minimum_required(VERSION 3.24)
project(QuantumCosmos LANGUAGES C CXX)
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
FetchContent_Declare(imgui URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_MakeAvailable(glm glfw imgui)

if(MSVC)
  add_compile_options(/MP /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX)
endif()

# Windows then gives all programs file names in UTF-8. See the comment in this file.
if(MSVC)
  set(MANIFEST ${CMAKE_SOURCE_DIR}/src/app/utf8.manifest)
endif()

# 1. The physics library. It has no graphics code.
file(GLOB CORE CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
add_library(qc_core STATIC ${CORE})
target_link_libraries(qc_core PUBLIC glm::glm)
target_compile_definitions(qc_core PRIVATE QC_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(MSVC)
  target_compile_options(qc_core PRIVATE /W3 /arch:AVX2)
endif()

# 2. The program.
file(GLOB APP CONFIGURE_DEPENDS src/app/*.cpp src/gfx/*.cpp src/scenes/*.cpp src/app/*.h src/gfx/*.h src/scenes/*.h)
if(APP)
  add_executable(QuantumCosmos ${APP} ${MANIFEST}
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(QuantumCosmos PRIVATE src third_party ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_link_libraries(QuantumCosmos PRIVATE qc_core glfw)
  # Dear ImGui then tells src/app/robot.cpp where each button is. The robot uses this for tests.
  target_compile_definitions(QuantumCosmos PRIVATE IMGUI_ENABLE_TEST_ENGINE)
endif()

# 3. A tool that converts public map files into textures. "tools/fetch_data.py maps" uses it.
add_executable(maptool tools/maptool.cpp ${MANIFEST})
target_include_directories(maptool PRIVATE third_party)

# 4. The unit tests. "ctest -j 6" runs the groups in parallel.
enable_testing()
add_executable(qc_tests tests/tests.cpp ${MANIFEST})
target_link_libraries(qc_tests PRIVATE qc_core)
# Each file in tests/robot is also a test: a robot opens the complete program without a window and uses the menus
# with the mouse. These tests need a graphics card. "ctest -L robot" starts only them.
file(GLOB ROBOT CONFIGURE_DEPENDS tests/robot/*.txt)
foreach(file ${ROBOT})
  get_filename_component(name ${file} NAME_WE)
  add_test(NAME robot_${name} COMMAND QuantumCosmos --play ${file} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(robot_${name} PROPERTIES LABELS robot TIMEOUT 300)
endforeach()
foreach(group orbits relativity ephemeris moons quantum tdse nuclear nucleus eclipse structure galaxy chemistry reactions soup life lipids accretion formation impacts plates drift collide sandbox moonbirth systems game extreme rules restart damage)
  add_test(NAME ${group} COMMAND qc_tests ${group})
endforeach()
