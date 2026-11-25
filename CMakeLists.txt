cmake_minimum_required(VERSION 3.20)
project(VapeUI LANGUAGES C CXX RC)
if(NOT WIN32)
 message(FATAL_ERROR "VapeInjecter requires Windows x64")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/imgui-1.61" CACHE PATH "User supplied ImGui 1.61 source")
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/glfw EXCLUDE_FROM_ALL)
# Keep the supplied dependency byte-for-byte intact. The backend adapter only
# adds a hook immediately before NewFrame so a fixed clock and synthetic input
# are applied before ImGui computes click edges, caret timing and Framerate.
file(READ "${IMGUI_DIR}/examples/opengl2_example/imgui_impl_glfw_gl2.cpp" GLFW_BACKEND)
string(REPLACE "ImGui::NewFrame();" "BeginUiFrame();" GLFW_BACKEND "${GLFW_BACKEND}")
string(REPLACE "glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);"
 "vape::SetAlphaBlend();" GLFW_BACKEND "${GLFW_BACKEND}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/glfw_backend.cpp"
 "#include \"frame_clock.hpp\"\n#include \"panel_renderer.hpp\"\n${GLFW_BACKEND}")
include(cmake/InputControls.cmake)
file(READ "${IMGUI_DIR}/imgui_draw.cpp" AUDITED_DRAW)
string(REPLACE "    font->RenderText(this, font_size, pos, col, clip_rect, text_begin, text_end, wrap_width, cpu_fine_clip_rect != NULL);"
 "    vape::AuditText(this, font, font_size, pos, clip_rect, text_begin, text_end, wrap_width);\n    font->RenderText(this, font_size, pos, col, clip_rect, text_begin, text_end, wrap_width, cpu_fine_clip_rect != NULL);"
 AUDITED_DRAW "${AUDITED_DRAW}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/audited_imgui_draw.cpp"
 "#include \"text_audit.hpp\"\n${AUDITED_DRAW}")
add_executable(VapeUI WIN32 src/application.cpp src/launcher_ui.cpp src/panel_renderer.cpp src/text_audit.cpp src/composition_probe.cpp src/client_discovery.cpp src/client_runtime.cpp src/bridge_download.cpp src/client_selection.cpp
 "${CMAKE_CURRENT_BINARY_DIR}/app_imgui.cpp" "${CMAKE_CURRENT_BINARY_DIR}/audited_imgui_draw.cpp"
 "${CMAKE_CURRENT_BINARY_DIR}/glfw_backend.cpp")
target_include_directories(VapeUI PRIVATE src "${IMGUI_DIR}" "${IMGUI_DIR}/examples/opengl2_example" "${IMGUI_DIR}/examples/libs/glfw/include")
set_target_properties(VapeUI PROPERTIES OUTPUT_NAME inject)
target_compile_definitions(VapeUI PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS IMGUI_USER_CONFIG="imgui_config.hpp")
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
 message(FATAL_ERROR "Build x64 to match the target executable")
endif()
target_link_libraries(VapeUI PRIVATE glfw opengl32 gdi32 user32 shell32 dwmapi winhttp bcrypt legacy_stdio_definitions)
if(MSVC)
 target_compile_options(VapeUI PRIVATE /W3 /utf-8 /bigobj /fp:precise)
endif()
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT VapeUI)
option(BUILD_NATIVE_BRIDGE "Build the optional native bridge with an external Java payload" OFF)
if(BUILD_NATIVE_BRIDGE)
 include(cmake/ClientBridge.cmake)
endif()
