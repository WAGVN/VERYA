include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

# GLFW 3.4
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	glfw
	GIT_REPOSITORY https://github.com/glfw/glfw.git
	GIT_TAG 3.4
	GIT_SHALLOW TRUE
)

# GLM 1.0.1
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	glm
	GIT_REPOSITORY https://github.com/g-truc/glm.git
	GIT_TAG 1.0.1
	GIT_SHALLOW TRUE
)

# NVRHI (Vulkan-only static backend, auto-fetches Vulkan-Headers v1.4.352)
set(NVRHI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(NVRHI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_VULKAN ON CACHE BOOL "" FORCE)
set(NVRHI_WITH_DX12 OFF CACHE BOOL "" FORCE)
set(NVRHI_WITH_VALIDATION ON CACHE BOOL "" FORCE)
set(NVRHI_FETCH_VULKAN_HEADERS ON CACHE BOOL "" FORCE)
FetchContent_Declare(
	nvrhi
	GIT_REPOSITORY https://github.com/NVIDIA-RTX/NVRHI.git
	GIT_TAG 648f745142a929a1a61c91799a3be1f6969bbcf8
)

# nlohmann_json v3.11.3
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	nlohmann_json
	GIT_REPOSITORY https://github.com/nlohmann/json.git
	GIT_TAG v3.11.3
	GIT_SHALLOW TRUE
)

# pugixml v1.14
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PUGIXML_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	pugixml
	GIT_REPOSITORY https://github.com/zeux/pugixml.git
	GIT_TAG v1.14
	GIT_SHALLOW TRUE
)

# miniz 3.0.2
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(AMALGAMATE_SOURCES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	miniz
	GIT_REPOSITORY https://github.com/richgel999/miniz.git
	GIT_TAG 3.0.2
	GIT_SHALLOW TRUE
)

# Box2D v2.4.2
set(BOX2D_BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_TESTBED OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_DOCS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	box2d
	GIT_REPOSITORY https://github.com/erincatto/box2d.git
	GIT_TAG v2.4.2
	GIT_SHALLOW TRUE
)

# glslang 15.1.0 (in-process GLSL 450 -> SPIR-V compilation, no external SDK required)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(SKIP_GLSLANG_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(
	glslang
	GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
	GIT_TAG 15.1.0
	GIT_SHALLOW TRUE
)

# Lua v5.4.7 (source-only, built as static C library below)
FetchContent_Declare(
	lua
	GIT_REPOSITORY https://github.com/lua/lua.git
	GIT_TAG v5.4.7
	GIT_SHALLOW TRUE
)

# miniaudio 0.11.21 (header-only)
FetchContent_Declare(
	miniaudio
	GIT_REPOSITORY https://github.com/mackron/miniaudio.git
	GIT_TAG 0.11.21
	GIT_SHALLOW TRUE
)

# stb (header-only)
FetchContent_Declare(
	stb
	GIT_REPOSITORY https://github.com/nothings/stb.git
	GIT_TAG f54acd4e13430c5122cab4ca657705c84aa61b08
)

# Dear ImGui docking branch
FetchContent_Declare(
	imgui
	GIT_REPOSITORY https://github.com/ocornut/imgui.git
	GIT_TAG a8b2df20604bc8a7cac4887d3c6b75e72c4742db
)

# FFmpeg 8.1 official source repository (compiled statically with MSVC via cmake/build_ffmpeg_static.ps1)
FetchContent_Declare(
	ffmpeg_src
	GIT_REPOSITORY https://github.com/FFmpeg/FFmpeg.git
	GIT_TAG n8.1
	GIT_SHALLOW TRUE
)

# doctest v2.4.11
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
	doctest
	GIT_REPOSITORY https://github.com/doctest/doctest.git
	GIT_TAG v2.4.11
	GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(
	glfw
	glm
	nvrhi
	nlohmann_json
	pugixml
	miniz
	box2d
	glslang
	doctest
)

FetchContent_GetProperties(lua)
if(NOT lua_POPULATED)
	FetchContent_Populate(lua)
endif()

FetchContent_GetProperties(miniaudio)
if(NOT miniaudio_POPULATED)
	FetchContent_Populate(miniaudio)
endif()

FetchContent_GetProperties(stb)
if(NOT stb_POPULATED)
	FetchContent_Populate(stb)
endif()

FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
	FetchContent_Populate(imgui)
endif()

FetchContent_GetProperties(ffmpeg_src)
if(NOT ffmpeg_src_POPULATED)
	FetchContent_Populate(ffmpeg_src)
endif()

# Lua static library target
file(GLOB LUA_SOURCES "${lua_SOURCE_DIR}/*.c")
list(FILTER LUA_SOURCES EXCLUDE REGEX ".*/(lua|luac|onelua)\\.c$")
add_library(lua_static STATIC ${LUA_SOURCES})
target_include_directories(lua_static PUBLIC "${lua_SOURCE_DIR}")
if(MSVC)
	target_compile_options(lua_static PRIVATE /W2)
endif()

# Header-only INTERFACE targets for miniaudio and stb
add_library(miniaudio_headers INTERFACE)
target_include_directories(miniaudio_headers INTERFACE "${miniaudio_SOURCE_DIR}")

add_library(stb_headers INTERFACE)
target_include_directories(stb_headers INTERFACE "${stb_SOURCE_DIR}")

# ImGui static library (core + GLFW backend; NVRHI backend lives in editor/)
add_library(imgui_static STATIC
	"${imgui_SOURCE_DIR}/imgui.cpp"
	"${imgui_SOURCE_DIR}/imgui_demo.cpp"
	"${imgui_SOURCE_DIR}/imgui_draw.cpp"
	"${imgui_SOURCE_DIR}/imgui_tables.cpp"
	"${imgui_SOURCE_DIR}/imgui_widgets.cpp"
	"${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
)
target_include_directories(imgui_static PUBLIC
	"${imgui_SOURCE_DIR}"
	"${imgui_SOURCE_DIR}/backends"
)
target_link_libraries(imgui_static PUBLIC glfw)
target_compile_definitions(imgui_static PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
if(MSVC)
	target_compile_options(imgui_static PRIVATE /W3 /utf-8)
endif()

# FFmpeg 8.1 LGPL static libraries (compiled natively with MSVC; zero external DLLs required)
set(VERYA_FFMPEG_BUILD_DIR "${CMAKE_BINARY_DIR}/_deps/ffmpeg-static-build")
set(VERYA_FFMPEG_INSTALL_DIR "${CMAKE_BINARY_DIR}/_deps/ffmpeg-static-install")
set(VERYA_FFMPEG_STAMP "ffmpeg-8.1-msvc-x64-lgpl-static-v2")

if(WIN32)
	find_program(VERYA_POWERSHELL_EXE NAMES pwsh powershell REQUIRED)
	execute_process(
		COMMAND "${VERYA_POWERSHELL_EXE}" -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_ffmpeg_static.ps1"
			-SourceDir "${ffmpeg_src_SOURCE_DIR}"
			-BuildDir "${VERYA_FFMPEG_BUILD_DIR}"
			-InstallDir "${VERYA_FFMPEG_INSTALL_DIR}"
			-StampContent "${VERYA_FFMPEG_STAMP}"
		RESULT_VARIABLE VERYA_FFMPEG_BUILD_RESULT
	)
	if(NOT VERYA_FFMPEG_BUILD_RESULT EQUAL 0)
		message(FATAL_ERROR "Failed to build static FFmpeg 8.1 libraries (exit code ${VERYA_FFMPEG_BUILD_RESULT})")
	endif()
endif()

add_library(ffmpeg_libs INTERFACE)
target_include_directories(ffmpeg_libs INTERFACE "${VERYA_FFMPEG_INSTALL_DIR}/include")
target_link_libraries(ffmpeg_libs INTERFACE
	"${VERYA_FFMPEG_INSTALL_DIR}/lib/avformat.lib"
	"${VERYA_FFMPEG_INSTALL_DIR}/lib/avcodec.lib"
	"${VERYA_FFMPEG_INSTALL_DIR}/lib/swscale.lib"
	"${VERYA_FFMPEG_INSTALL_DIR}/lib/swresample.lib"
	"${VERYA_FFMPEG_INSTALL_DIR}/lib/avutil.lib"
)
if(WIN32)
	target_link_libraries(ffmpeg_libs INTERFACE Bcrypt)
endif()
if(MSVC)
	# FFmpeg static C archives are built with /MD; avoid LNK4098 in Debug (/MDd) links
	target_link_options(ffmpeg_libs INTERFACE $<$<CONFIG:Debug>:/NODEFAULTLIB:msvcrt.lib>)
endif()
