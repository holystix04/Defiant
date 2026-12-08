# The audio subsystem: The Collective's Miles code, over our own shim of the
# Miles functions it calls, which plays through miniaudio (PLAN.md M15).
defiant_module(Miles PACKAGE Miles
	SOURCES Src/UnMiles.cpp Src/MilesShim.cpp Src/Reverb.cpp Src/ReverbEnvironments.cpp Src/AudioLib.c
	INCLUDES ${CMAKE_SOURCE_DIR}/vendor/miniaudio
	MODULES Core Engine C3D)
