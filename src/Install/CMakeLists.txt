# The installer (PLAN.md §7, M28-M31, M41, M90): the game's data from the
# player's retail disc, checked against the manifest of its pressing. Each
# manifest in config/ is built in: disc-v1.0.sha1 (the European pressing)
# and disc-v1.0-us.sha1 (the US one).
set(_manifest_sources)
foreach(_pair "disc-v1.0;GInstallManifest" "disc-v1.0-us;GInstallManifestUs")
	list(GET _pair 0 _label)
	list(GET _pair 1 _name)
	set(_manifest ${CMAKE_SOURCE_DIR}/config/${_label}.sha1)
	set(_manifest_cpp ${CMAKE_CURRENT_BINARY_DIR}/Manifest_${_name}.cpp)
	add_custom_command(OUTPUT ${_manifest_cpp}
		COMMAND ${CMAKE_COMMAND} -DINPUT=${_manifest} -DOUTPUT=${_manifest_cpp}
			-DNAME=${_name} -DLABEL=${_label} -P ${CMAKE_SOURCE_DIR}/cmake/embed_lines.cmake
		DEPENDS ${_manifest} ${CMAKE_SOURCE_DIR}/cmake/embed_lines.cmake
		COMMENT "Building in the install manifest ${_label}")
	list(APPEND _manifest_sources ${_manifest_cpp})
endforeach()

defiant_module(Install PACKAGE Launch
	SOURCES Src/Install.cpp Src/Source.cpp Src/Cabinet.cpp Src/Hash.cpp ${_manifest_sources}
	INCLUDES Inc Src Unshield
	MODULES SDL3::SDL3-static unshield)
target_include_directories(Install INTERFACE Inc)
