# The Direct3D 12 render device (PLAN.md M77), on Windows only: what it
# draws is HardwareDrv's, as VulkanDrv's is. Its shaders are compiled to
# DXBC at build time by the Windows SDK's fxc, under Wine on a Linux host
# (cmake/msvc-wine/x64/fxc, with the SDK's d3dcompiler_47.dll).
defiant_module(D3D12Drv PACKAGE D3D12Drv
	SOURCES Src/D3D12Drv.cpp Src/D3D12Device.cpp
	INCLUDES Src
	MODULES Core Engine C3D Platform SDLDrv HardwareDrv SDL3::SDL3-static)

if(CMAKE_HOST_WIN32)
	find_program(DEFIANT_FXC fxc HINTS "$ENV{WindowsSdkVerBinPath}/x64" REQUIRED)
else()
	set(DEFIANT_FXC "${CMAKE_SOURCE_DIR}/cmake/msvc-wine/x64/fxc")
endif()

# Each shader's entry points, as a header of its bytecode named <Shader><Stage>.
set(_out_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders")
set(_headers)
foreach(_shader IN ITEMS Scene Present)
	foreach(_stage IN ITEMS VS PS)
		string(TOLOWER "${_stage}_5_0" _profile)
		set(_header "${_out_dir}/${_shader}${_stage}.h")
		add_custom_command(
			OUTPUT "${_header}"
			COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out_dir}"
			COMMAND "${DEFIANT_FXC}" /nologo /O3 /T ${_profile} /E ${_stage}Main
				/Vn ${_shader}${_stage} /Fh "${_header}" "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/${_shader}.hlsl"
			DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/${_shader}.hlsl"
			COMMENT "DXBC of ${_shader}.hlsl (${_stage})"
			VERBATIM)
		list(APPEND _headers "${_header}")
	endforeach()
endforeach()
add_custom_target(D3D12Drv_shaders DEPENDS ${_headers})
add_dependencies(D3D12Drv D3D12Drv_shaders)
target_include_directories(D3D12Drv PRIVATE "${_out_dir}")
