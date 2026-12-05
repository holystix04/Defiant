# The platform layer (PLAN.md M11, M16, M33): the launcher's crash handler,
# its console log and the intro movie, and the client over SDL3. The client
# is its own module, for the package its classes belong to: WinDrv, the
# package the retail inis and menus name (SDLDrv.h). The movie's sound goes
# through miniaudio, which the Miles module builds (AudioLib.h).
defiant_module(Platform PACKAGE Launch
	SOURCES
		$<IF:$<BOOL:${WIN32}>,Src/CrashWindows.cpp;Src/PlatformWindows.cpp,Src/CrashUnix.cpp;Src/PlatformUnix.cpp>
		Src/Movie.cpp Src/Cinepak.cpp
	INCLUDES Inc ${CMAKE_SOURCE_DIR}/src/Miles/Src ${CMAKE_SOURCE_DIR}/vendor/miniaudio
	MODULES Core SDL3::SDL3-static
	LIBS $<$<BOOL:${WIN32}>:dbghelp>)
target_include_directories(Platform INTERFACE Inc)

defiant_module(SDLDrv PACKAGE WinDrv
	SOURCES Src/SDLClient.cpp Src/SDLViewport.cpp
	INCLUDES Inc
	MODULES Core Engine C3D SDL3::SDL3-static)
