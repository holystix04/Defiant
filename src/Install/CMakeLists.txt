# The installer (PLAN.md §7, M28-M31, M41): the game's data from the
# player's retail disc, checked against the manifest, which is built in from
# config/disc-v1.0.sha1.
set(_manifest ${CMAKE_SOURCE_DIR}/config/disc-v1.0.sha1)
set(_manifest_cpp ${CMAKE_CURRENT_BINARY_DIR}/Manifest.cpp)
add_custom_command(OUTPUT ${_manifest_cpp}
	COMMAND ${CMAKE_COMMAND} -DINPUT=${_manifest} -DOUTPUT=${_manifest_cpp}
		-DNAME=GInstallManifest -DLABEL=disc-v1.0 -P ${CMAKE_SOURCE_DIR}/cmake/embed_lines.cmake
	DEPENDS ${_manifest} ${CMAKE_SOURCE_DIR}/cmake/embed_lines.cmake
	COMMENT "Building in the install manifest")

defiant_module(Install PACKAGE Launch
	SOURCES Src/Install.cpp Src/Source.cpp Src/Cabinet.cpp Src/Hash.cpp ${_manifest_cpp}
	INCLUDES Inc Src Unshield
	MODULES SDL3::SDL3-static unshield)
target_include_directories(Install INTERFACE Inc)
