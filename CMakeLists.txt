# Defiant: the game built from source with a current compiler (PLAN.md §4):
# 64-bit Windows with MSVC and 64-bit Linux with GCC or Clang, every module linked into the one executable (M10),
# <build>/system/DS9.exe on Windows and <build>/system/DS9 on Linux.
#
#   cmake --preset x64-gcc && cmake --build --preset x64-gcc
#
# (x64-clang for Clang; x64-msvc-wine for Windows from a Linux host,
# x64-msvc on a Windows host.) Nothing comes from
# the game install: the build needs only the source, the toolchain and what
# CMake fetches.

cmake_minimum_required(VERSION 3.25)
if(WIN32)
	project(Defiant LANGUAGES C CXX RC)
else()
	project(Defiant LANGUAGES C CXX)
endif()

if(WIN32 AND NOT MSVC)
	message(FATAL_ERROR "Defiant builds for Windows with MSVC (PLAN.md M9)")
elseif(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
	message(FATAL_ERROR "Defiant builds for 64-bit Windows and 64-bit Linux (PLAN.md M3)")
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 13)
	message(FATAL_ERROR "Defiant needs GCC 13 or later (PLAN.md M9)")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 17)
	message(FATAL_ERROR "Defiant needs Clang 17 or later (PLAN.md M9)")
endif()

find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)

# Third-party libraries built with their own settings, before ours. MSVC's
# C runtime is linked into them statically too, as into ours: the modules
# are one executable (M10), so nothing shares a runtime DLL, and the game
# runs without the Visual C++ redistributable installed (M72).
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
include(cmake/sdl3.cmake)
include(cmake/vulkan.cmake)
include(cmake/unshield.cmake)

set(DEFIANT_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(DEFIANT_TOOLS "${CMAKE_CURRENT_SOURCE_DIR}/tools")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/system")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/system")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
	# Compiler settings for all of the code.
	# - /EHa: a fault inside a try block reaches the crash handler's
	#   translator before the stack unwinds (CrashWindows.cpp, M16).
	# - /permissive: the code is VC6-era C++, which relies on the older
	#   template and conversion rules.
	# - /utf-8: our own comments may use UTF-8; game text is in the packages.
	# - No /Zp4: classes have C++'s natural layout, which the loader gives
	#   script's too (UProperty::Link), and UClass::Link checks that they
	#   agree (PLAN.md M44, M57).
	add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/EHa;/permissive;/utf-8;/W4;/Zi>")
	add_compile_definitions(WIN32 _WINDOWS NDEBUG _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
	# (CMake's default /EHsc gives way to /EHa above.)
	string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")

	# Link settings.
	# - debug information (a PDB and a map, beside the executable in the
	#   build);
	# - a fixed base, so runs are as repeatable as the original's.
	add_link_options(/DEBUG /MAP /DYNAMICBASE:NO /INCREMENTAL:NO /OPT:REF /OPT:NOICF)
else()
	# GCC and Clang (PLAN.md M9), with what the VC6-era code takes for
	# granted:
	# - -fno-strict-aliasing: it reads one type through a pointer to
	#   another (floats as DWORDs, structs as byte arrays);
	# - -fwrapv: signed arithmetic wraps, as hashes and checksums expect;
	# - -fno-delete-null-pointer-checks: it tests `this` and references
	#   against NULL, which the optimizer may otherwise take as never true;
	# - -ffp-contract=off: no fused multiply-adds, which would round
	#   differently from MSVC's x64 build (PLAN.md M60);
	# - -fsigned-char: characters are signed, as on Windows;
	# - -fno-lifetime-dse: what a destructor stores stays stored.
	#   Properties end a value's life by calling its destructor themselves
	#   (UArrayProperty::DestroyValue), and the C++ destructor that runs
	#   later relies on the cleared pointer; without it, GCC and Clang 23
	#   drop the clearing and the array is freed twice. (Older Clangs have
	#   neither the flag nor the optimization.)
	# - -g: symbols for the crash handler's backtrace (CrashUnix.cpp, M16).
	add_compile_options(
		-fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks
		-ffp-contract=off -fsigned-char -g)
	include(CheckCXXCompilerFlag)
	check_cxx_compiler_flag(-fno-lifetime-dse DEFIANT_NO_LIFETIME_DSE)
	if(DEFIANT_NO_LIFETIME_DSE)
		add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-fno-lifetime-dse>")
	endif()
	# -Wall, but for what Epic's code does throughout, by design:
	# - comparing INT with DWORD (-Wsign-compare);
	# - initializer lists in an order of their own (-Wreorder): members are
	#   initialized in the order they are declared in, whatever the list says;
	# - a class's function hiding its base's of the same name
	#   (-Woverloaded-virtual), such as Serialize and Modify;
	# - private members nothing reads (-Wunused-private-field), which hold
	#   their place in a layout that script shares.
	# What else they warn of is fixed, or listed in config/warnings/, which
	# tools/check compares the builds' warnings with.
	add_compile_options(
		"$<$<COMPILE_LANGUAGE:C,CXX>:-Wall>"
		"$<$<COMPILE_LANGUAGE:CXX>:-Wno-sign-compare;-Wno-reorder;-Wno-overloaded-virtual>"
		"$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:Clang>>:-Wno-unused-private-field>")
	add_compile_definitions(NDEBUG)
	# The C++ runtime is linked in statically, so that the executable needs
	# only the system's C library (and what SDL and Vulkan load at run time).
	add_link_options(-static-libstdc++ -static-libgcc -rdynamic)
	set(THREADS_PREFER_PTHREAD_FLAG ON)
	find_package(Threads REQUIRED)
	link_libraries(Threads::Threads ${CMAKE_DL_LIBS})
endif()

# One module: what was a DLL, now the objects built from `SOURCES`, linked
# into the executable with every other module's. `PACKAGE` is the package its
# native code is for (IMPLEMENT_PACKAGE). Each module still has its own
# GPackage, which Localize's calls and IMPLEMENT_CLASS take for "this
# module's package": in its sources, the name stands for GPackage_<Package>.
# The modules in `MODULES` give it their include directories; the system
# libraries in `LIBS` go on the executable's link. Include directories in
# vendor/ are the system's, whose headers' warnings are their authors' to
# fix, not ours.
function(defiant_module name)
	cmake_parse_arguments(M "" "PACKAGE" "SOURCES;MODULES;LIBS;INCLUDES;DEFINES" ${ARGN})
	add_library(${name} OBJECT ${M_SOURCES})
	set(vendored ${M_INCLUDES})
	list(FILTER vendored INCLUDE REGEX "^${CMAKE_SOURCE_DIR}/vendor/")
	list(FILTER M_INCLUDES EXCLUDE REGEX "^${CMAKE_SOURCE_DIR}/vendor/")
	target_include_directories(${name} PRIVATE ${M_INCLUDES})
	target_include_directories(${name} SYSTEM PRIVATE ${vendored})
	target_compile_definitions(${name} PRIVATE ${M_DEFINES} GPackage=GPackage_${M_PACKAGE})
	target_link_libraries(${name} PRIVATE ${M_MODULES} PUBLIC ${M_LIBS})
endfunction()

add_subdirectory(src/C3D)
add_subdirectory(src/Core)
add_subdirectory(src/Platform)
add_subdirectory(src/Install)
add_subdirectory(src/Engine)
add_subdirectory(src/Render)
add_subdirectory(src/NullDrv)
add_subdirectory(src/HardwareDrv)
add_subdirectory(src/VulkanDrv)
if(WIN32)
	add_subdirectory(src/D3D12Drv)
endif()
add_subdirectory(src/Fire)
add_subdirectory(src/IpDrv)
add_subdirectory(src/Miles)
add_subdirectory(src/Editor)
add_subdirectory(src/Launch)
