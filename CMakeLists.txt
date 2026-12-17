cmake_minimum_required(VERSION 3.24)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)

project(Verya VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(VERYA_BUILD_TESTS "Build Verya unit and integration tests" ON)
option(VERYA_BUILD_EDITOR "Build Verya Editor and CLI tools" ON)

# Put all built executables in a consistent bin directory per config
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

include(cmake/ThirdParty.cmake)

function(verya_configure_target target_name)
	target_compile_features(${target_name} PUBLIC cxx_std_20)
	if(WIN32)
		target_compile_definitions(${target_name} PUBLIC
			WIN32_LEAN_AND_MEAN
			NOMINMAX
			_CRT_SECURE_NO_WARNINGS
		)
	endif()
	if(MSVC)
		target_compile_options(${target_name} PRIVATE /W4 /utf-8 /permissive- /MP)
	else()
		target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
	endif()
endfunction()

# Determine Vulkan-Headers target exported by NVRHI
set(VERYA_VULKAN_HEADERS_TARGET "")
if(TARGET Vulkan::Headers)
	set(VERYA_VULKAN_HEADERS_TARGET Vulkan::Headers)
elseif(TARGET Vulkan-Headers)
	set(VERYA_VULKAN_HEADERS_TARGET Vulkan-Headers)
endif()

# ==============================================================================
# Build-time Shader Baker (GLSL 450 -> Embedded Vulkan SPIR-V)
# ==============================================================================
add_executable(verya_shader_baker
	"${CMAKE_CURRENT_SOURCE_DIR}/tools/shader_baker/main.cpp"
)
verya_configure_target(verya_shader_baker)
target_link_libraries(verya_shader_baker PRIVATE
	glslang
	SPIRV
	glslang-default-resource-limits
)

file(GLOB VERYA_SHADER_FILES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
	"${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
)
set(VERYA_EMBEDDED_SHADERS_HEADER "${CMAKE_BINARY_DIR}/generated/verya/generated/EmbeddedShaders.h")
add_custom_command(
	OUTPUT "${VERYA_EMBEDDED_SHADERS_HEADER}"
	COMMAND $<TARGET_FILE:verya_shader_baker> "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${VERYA_EMBEDDED_SHADERS_HEADER}"
	DEPENDS verya_shader_baker ${VERYA_SHADER_FILES}
	COMMENT "Baking GLSL shaders into embedded Vulkan SPIR-V header"
	VERBATIM
)
add_custom_target(verya_bake_shaders DEPENDS "${VERYA_EMBEDDED_SHADERS_HEADER}")

# ==============================================================================
# verya_core (Static Engine Library)
# ==============================================================================
file(GLOB_RECURSE VERYA_CORE_HEADERS CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/engine/include/*.h"
)
file(GLOB_RECURSE VERYA_CORE_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/engine/src/*.cpp"
)

add_library(verya_core STATIC ${VERYA_CORE_HEADERS} ${VERYA_CORE_SOURCES} "${VERYA_EMBEDDED_SHADERS_HEADER}")
add_dependencies(verya_core verya_bake_shaders)
verya_configure_target(verya_core)
target_include_directories(verya_core PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/engine/include"
)
target_include_directories(verya_core PRIVATE
	"${CMAKE_BINARY_DIR}/generated"
)
target_compile_definitions(verya_core PUBLIC
	VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1
	GLFW_INCLUDE_NONE
)

target_link_libraries(verya_core PUBLIC
	glfw
	glm::glm
	nvrhi
	nvrhi_vk
	${VERYA_VULKAN_HEADERS_TARGET}
	nlohmann_json::nlohmann_json
	pugixml::pugixml
	miniz
	box2d
	lua_static
	miniaudio_headers
	stb_headers
	glslang
	SPIRV
	glslang-default-resource-limits
)

if(WIN32)
	target_link_libraries(verya_core PUBLIC Dbghelp)
endif()
target_link_libraries(verya_core PRIVATE ffmpeg_libs)

# ==============================================================================
# verya_runtime (Standalone Game Executable - ZERO Editor Dependencies)
# ==============================================================================
file(GLOB_RECURSE VERYA_RUNTIME_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/runtime/*.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/runtime/*.cpp"
)
add_executable(verya_runtime ${VERYA_RUNTIME_SOURCES})
verya_configure_target(verya_runtime)
target_link_libraries(verya_runtime PRIVATE verya_core)

# ==============================================================================
# verya_bench (Headless GPU/CPU Performance Benchmark CLI)
# ==============================================================================
add_executable(verya_bench
	"${CMAKE_CURRENT_SOURCE_DIR}/tools/bench/main.cpp"
)
verya_configure_target(verya_bench)
target_link_libraries(verya_bench PRIVATE verya_core)

# ==============================================================================
# Editor Core, Editor GUI & CLI
# ==============================================================================
if(VERYA_BUILD_EDITOR)
	file(GLOB_RECURSE VERYA_EDITOR_CORE_SOURCES CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/editor_core/include/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/editor_core/src/*.cpp"
	)
	add_library(verya_editor_core STATIC ${VERYA_EDITOR_CORE_SOURCES})
	verya_configure_target(verya_editor_core)
	target_include_directories(verya_editor_core PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}/editor_core/include"
	)
	target_link_libraries(verya_editor_core PUBLIC verya_core)
	if(WIN32)
		target_link_libraries(verya_editor_core PUBLIC Ole32 Shell32 Uuid)
	endif()

	file(GLOB_RECURSE VERYA_EDITOR_SOURCES CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/editor/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/editor/*.cpp"
	)
	add_executable(verya_editor ${VERYA_EDITOR_SOURCES})
	verya_configure_target(verya_editor)
	target_link_libraries(verya_editor PRIVATE verya_editor_core imgui_static)

	file(GLOB_RECURSE VERYA_CLI_SOURCES CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/cli/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/cli/*.cpp"
	)
	add_executable(verya_cli ${VERYA_CLI_SOURCES})
	verya_configure_target(verya_cli)
	target_link_libraries(verya_cli PRIVATE verya_editor_core)
endif()

# ==============================================================================
# Automated Unit & Integration Tests
# ==============================================================================
if(VERYA_BUILD_TESTS)
	enable_testing()
	file(GLOB_RECURSE VERYA_TEST_SOURCES CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
	)
	add_executable(verya_tests ${VERYA_TEST_SOURCES})
	verya_configure_target(verya_tests)
	target_compile_definitions(verya_tests PRIVATE VERYA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
	target_link_libraries(verya_tests PRIVATE verya_core doctest::doctest)
	if(VERYA_BUILD_EDITOR)
		target_link_libraries(verya_tests PRIVATE verya_editor_core)
	endif()

	add_test(NAME verya_unit_tests COMMAND verya_tests)
endif()
