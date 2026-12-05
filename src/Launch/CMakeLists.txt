# The game's executable, DS9.exe: the launcher, with every module linked in
# (PLAN.md M10). The modules' objects follow the launcher's in the order
# listed, which is also the order their static objects are made in.
if(WIN32)
	add_executable(DS9 WIN32 Src/Launch.cpp Res/DS9.rc)
else()
	add_executable(DS9 Src/Launch.cpp)
endif()
target_include_directories(DS9 PRIVATE Src)
target_compile_definitions(DS9 PRIVATE GPackage=GPackage_Launch)
target_link_libraries(DS9 PRIVATE
	Core Platform Install Engine Render SDLDrv NullDrv HardwareDrv VulkanDrv Fire IpDrv Miles Editor
	C3D
	SDL3::SDL3-static)
if(WIN32)
	target_link_libraries(DS9 PRIVATE D3D12Drv)
endif()
if(MSVC)
	target_link_options(DS9 PRIVATE /STACK:3000000 /NXCOMPAT:NO)
endif()


# What a player gets (PLAN.md M42, M72): the executable, a README that says
# to put the retail disc's image beside it, and the licenses of the
# third-party code linked in. The game installs its data from that image the
# first time it starts (src/Install). CI packages this folder.
#
#   cmake --install build/x64-msvc --prefix <folder>
install(TARGETS DS9 RUNTIME DESTINATION DS9TheFallen/System)
install(FILES ${CMAKE_SOURCE_DIR}/src/Install/README.txt DESTINATION DS9TheFallen)
foreach(_license IN ITEMS
		"miniaudio=${CMAKE_SOURCE_DIR}/vendor/miniaudio/LICENSE"
		"stb=${CMAKE_SOURCE_DIR}/vendor/stb/LICENSE"
		"unshield=${CMAKE_SOURCE_DIR}/vendor/unshield/LICENSE"
		"vma=${CMAKE_SOURCE_DIR}/vendor/vma/LICENSE.txt"
		"volk=${CMAKE_SOURCE_DIR}/vendor/volk/LICENSE.md"
		"zlib=${CMAKE_SOURCE_DIR}/vendor/zlib/LICENSE"
		"SDL3=${sdl3_SOURCE_DIR}/LICENSE.txt"
		"Vulkan-Headers=${vulkanheaders_SOURCE_DIR}/LICENSE.md"
		"Vulkan-Headers-Apache-2.0=${vulkanheaders_SOURCE_DIR}/LICENSES/Apache-2.0.txt"
		"Vulkan-Headers-MIT=${vulkanheaders_SOURCE_DIR}/LICENSES/MIT.txt")
	string(REPLACE "=" ";" _license "${_license}")
	list(GET _license 0 _name)
	list(GET _license 1 _file)
	install(FILES "${_file}" DESTINATION DS9TheFallen/Licenses RENAME "${_name}.txt")
endforeach()
