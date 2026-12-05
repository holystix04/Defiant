# CMake toolchain file: the Windows builds on a Linux host, with MSVC running
# under Wine (PLAN.md M21). tools/setup_msvc installs MSVC; the wrappers in
# cmake/msvc-wine/x64/ run its tools in their own Wine prefix. The target is
# 64-bit Windows.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

set(_tools "${CMAKE_CURRENT_LIST_DIR}/msvc-wine/x64")
if(DEFINED ENV{DEFIANT_CACHE})
	set(_cache "$ENV{DEFIANT_CACHE}")
else()
	set(_cache "$ENV{HOME}/.cache/defiant")
endif()
if(NOT EXISTS "${_cache}/msvc/bin/x64/cl")
	message(FATAL_ERROR "MSVC is not installed in ${_cache}/msvc; run tools/setup_msvc")
endif()

set(CMAKE_C_COMPILER "${_tools}/cl")
set(CMAKE_CXX_COMPILER "${_tools}/cl")
set(CMAKE_RC_COMPILER "${_tools}/rc")
set(CMAKE_LINKER "${_tools}/link")
set(CMAKE_AR "${_tools}/lib")
set(CMAKE_MT "${_tools}/mt")
