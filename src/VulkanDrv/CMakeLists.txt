# The Vulkan render device (PLAN.md M4, M13, M23): Vulkan 1.3 with dynamic
# rendering and synchronization2, its functions through volk, its memory
# through VMA, and its shaders compiled to SPIR-V at build time. What it
# draws is HardwareDrv's; with RayTracedShadows, it builds acceleration
# structures from the scene HardwareDrv gathers, and traces shadows on the
# light maps and the meshes against them, through masked surfaces' holes
# (PLAN.md M78).
defiant_module(VulkanDrv PACKAGE VulkanDrv
	SOURCES Src/VulkanDrv.cpp Src/VulkanDevice.cpp Src/VulkanTrace.cpp Src/VulkanLib.cpp Src/VolkLib.c
	INCLUDES Src ${CMAKE_SOURCE_DIR}/vendor/volk ${CMAKE_SOURCE_DIR}/vendor/vma
	MODULES Core Engine C3D Platform SDLDrv HardwareDrv SDL3::SDL3-static Vulkan::Headers)
defiant_shaders(VulkanDrv
	SHADERS Shaders/Scene.vert Shaders/Scene.frag Shaders/SceneTrace.frag Shaders/Present.vert Shaders/Present.frag Shaders/TraceDebug.frag
	INCLUDES Shaders/Scene.glsl Shaders/SceneMain.glsl Shaders/TraceMask.glsl
	VARIANTS SceneTraceEach=Shaders/SceneTrace.frag:QUERY_EACH)
