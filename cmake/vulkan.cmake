# What VulkanDrv is built with (PLAN.md M23, M39):
# - the Vulkan headers (Apache-2.0 or MIT), through FetchContent, pinned to
#   an SDK release and its archive's hash; volk (vendor/volk) is of the same
#   release;
# - glslang, from the system or the Vulkan SDK, which compiles the shaders
#   to SPIR-V at build time. It is a tool of the build, not a part of the
#   game.

include(FetchContent)
include(${CMAKE_CURRENT_LIST_DIR}/downloads.cmake)

set(DEFIANT_VULKAN_SDK_VERSION 1.4.363.0)
set(DEFIANT_VULKAN_HEADERS_SHA256 4a078be12bef21cfebc09d878b77a63cff9d68f899254a0b00d0e37ef73e7f7e)

FetchContent_Declare(VulkanHeaders
	URL "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-${DEFIANT_VULKAN_SDK_VERSION}.tar.gz"
	URL_HASH SHA256=${DEFIANT_VULKAN_HEADERS_SHA256}
	DOWNLOAD_NAME "Vulkan-Headers-${DEFIANT_VULKAN_SDK_VERSION}.tar.gz"
	DOWNLOAD_DIR "${DEFIANT_DOWNLOADS}"
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(VulkanHeaders)

# glslang's validator, at least the version the shaders were written for.
set(DEFIANT_GLSLANG_MIN_VERSION 14.0.0)
find_program(DEFIANT_GLSLANG NAMES glslangValidator glslang
	HINTS "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin"
	REQUIRED)
execute_process(COMMAND "${DEFIANT_GLSLANG}" --version
	OUTPUT_VARIABLE _glslang_version_text
	RESULT_VARIABLE _glslang_result)
# "Glslang Version: 11:16.6.0": the part after the colon is the release.
if(NOT _glslang_result EQUAL 0 OR NOT _glslang_version_text MATCHES "Glslang Version: [0-9]+:([0-9]+\\.[0-9]+\\.[0-9]+)")
	message(FATAL_ERROR "Can't tell the version of ${DEFIANT_GLSLANG}")
endif()
if(CMAKE_MATCH_1 VERSION_LESS DEFIANT_GLSLANG_MIN_VERSION)
	message(FATAL_ERROR "glslang ${CMAKE_MATCH_1} is too old; VulkanDrv needs ${DEFIANT_GLSLANG_MIN_VERSION} or later")
endif()

# Compiles each GLSL shader in SHADERS (its stage from its extension) to
# SPIR-V, as a header that holds it in an array named after the file
# (Scene.vert gives SpvSceneVert), and adds the headers' directory to
# target's include path.
# Files the shaders include go in INCLUDES, so that changing one compiles
# them again. A shader of VARIANTS is one compiled a second time with a
# macro defined, under a name of its own: "SceneTraceEach=Shaders/
# SceneTrace.frag:QUERY_EACH" gives SpvSceneTraceEachFrag.
function(defiant_shaders target)
	cmake_parse_arguments(S "" "" "SHADERS;INCLUDES;VARIANTS" ${ARGN})
	list(TRANSFORM S_INCLUDES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
	set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders")
	set(headers)
	foreach(entry ${S_SHADERS} ${S_VARIANTS})
		set(shader "${entry}")
		set(define)
		get_filename_component(name "${shader}" NAME_WE)
		if(entry MATCHES "^([^=]+)=([^:]+):(.+)$")
			set(name "${CMAKE_MATCH_1}")
			set(shader "${CMAKE_MATCH_2}")
			set(define "-D${CMAKE_MATCH_3}")
		endif()
		get_filename_component(ext "${shader}" LAST_EXT)
		string(SUBSTRING "${ext}" 1 -1 stage)
		string(SUBSTRING "${stage}" 0 1 first)
		string(SUBSTRING "${stage}" 1 -1 rest)
		string(TOUPPER "${first}" first)
		set(var "Spv${name}${first}${rest}")
		set(header "${out_dir}/${var}.h")
		add_custom_command(
			OUTPUT "${header}"
			COMMAND "${CMAKE_COMMAND}" -E make_directory "${out_dir}"
			COMMAND "${DEFIANT_GLSLANG}" -V --target-env vulkan1.3 --quiet --vn "${var}" ${define}
				-o "${header}" "${CMAKE_CURRENT_SOURCE_DIR}/${shader}"
			DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${shader}" ${S_INCLUDES}
			COMMENT "SPIR-V of ${shader} ${define}"
			VERBATIM)
		list(APPEND headers "${header}")
	endforeach()
	add_custom_target(${target}_shaders DEPENDS ${headers})
	add_dependencies(${target} ${target}_shaders)
	target_include_directories(${target} PRIVATE "${out_dir}")
endfunction()
