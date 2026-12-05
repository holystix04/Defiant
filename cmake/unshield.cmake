# libunshield (MIT, vendor/unshield) and the inflating half of zlib (zlib
# license, vendor/zlib), with which the installer reads the retail disc's
# InstallShield cabinets (PLAN.md M28, M39).
#
# Include this before the project's own compile options: they are built
# with their own settings, not with /Zp4 and the others the engine needs,
# and with their warnings off, being someone else's code. libunshield's
# configuration header and the MD5 it calls are ours (src/Install/Unshield,
# src/Install/Src/Hash.cpp).

set(_vendor "${CMAKE_CURRENT_LIST_DIR}/../vendor")
set(_no_warnings $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)

add_library(zlib_inflate STATIC
	${_vendor}/zlib/adler32.c
	${_vendor}/zlib/crc32.c
	${_vendor}/zlib/inffast.c
	${_vendor}/zlib/inflate.c
	${_vendor}/zlib/inftrees.c
	${_vendor}/zlib/zutil.c)
target_include_directories(zlib_inflate PUBLIC ${_vendor}/zlib)
target_compile_options(zlib_inflate PRIVATE ${_no_warnings})

add_library(unshield STATIC
	${_vendor}/unshield/lib/component.c
	${_vendor}/unshield/lib/converter.c
	${_vendor}/unshield/lib/directory.c
	${_vendor}/unshield/lib/file.c
	${_vendor}/unshield/lib/file_group.c
	${_vendor}/unshield/lib/helper.c
	${_vendor}/unshield/lib/libunshield.c
	${_vendor}/unshield/lib/log.c)
target_include_directories(unshield
	PUBLIC ${_vendor}/unshield/lib
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../src/Install/Unshield)
if(WIN32)
	# Its stand-ins for the POSIX headers it includes.
	target_include_directories(unshield PUBLIC ${_vendor}/unshield/win32_msvc)
endif()
target_compile_definitions(unshield PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
target_compile_options(unshield PRIVATE ${_no_warnings})
target_link_libraries(unshield PUBLIC zlib_inflate)
