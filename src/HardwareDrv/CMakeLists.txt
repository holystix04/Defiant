# What the hardware render devices share (PLAN.md M54, M77): Direct3D 7's
# render states, drawing and texture conversions, which VulkanDrv and
# D3D12Drv draw with their own APIs. It has no classes of its own to the
# engine, so its package name is never used.
defiant_module(HardwareDrv PACKAGE HardwareDrv
	SOURCES Src/HardwareDrv.cpp Src/TraceScene.cpp
	INCLUDES Inc
	MODULES Core Engine C3D Platform SDLDrv SDL3::SDL3-static)
target_include_directories(HardwareDrv INTERFACE Inc)
