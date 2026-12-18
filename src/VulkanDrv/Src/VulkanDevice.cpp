/*=============================================================================
	VulkanDevice.cpp: the Vulkan side of the device: the instance and the
	device, the window's swapchain, the frame's images, the pipelines,
	memory, textures, and getting a frame drawn and shown.
=============================================================================*/

#include "VulkanDrv.h"

// The shaders, compiled to SPIR-V at build time (cmake/vulkan.cmake).
#include "SpvSceneVert.h"
#include "SpvSceneFrag.h"
#include "SpvPresentVert.h"
#include "SpvPresentFrag.h"

// What memory for a frame comes in, at the least.
#define STREAM_CHUNK_SIZE	(4*1024*1024)

// Descriptor sets a pool holds.
#define SETS_PER_POOL		1024

// The frame's format: as the engine's FColor, so it is read as it is.
#define FRAME_FORMAT		VK_FORMAT_B8G8R8A8_UNORM

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

// No swapchain image.
#define NO_IMAGE	0xffffffff

//
// Text from SDL or Vulkan, in UTF-8, as the engine's.
//
static const TCHAR* FromUtf8( const char* In )
{
	static TCHAR Text[1024];
	return appFromUtf8( In, Text, ARRAY_COUNT(Text) );
}

//
// Logs a failed call. Returns whether it worked.
//
UBOOL UVulkanRenderDevice::Check( VkResult Result, const TCHAR* What )
{
	if( Result==VK_SUCCESS )
		return 1;
	debugf( NAME_Init, TEXT("Vulkan: %s failed (%i)"), What, (INT)Result );
	return 0;
}

//
// Changes an image's layout, and orders its use before and after.
//
void UVulkanRenderDevice::Barrier( VkCommandBuffer Commands, VkImage Image, VkImageAspectFlags Aspect, VkImageLayout OldLayout, VkImageLayout NewLayout, VkPipelineStageFlags2 SrcStage, VkAccessFlags2 SrcAccess, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess, INT Levels )
{
	VkImageMemoryBarrier2 B = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	B.srcStageMask			= SrcStage;
	B.srcAccessMask			= SrcAccess;
	B.dstStageMask			= DstStage;
	B.dstAccessMask			= DstAccess;
	B.oldLayout				= OldLayout;
	B.newLayout				= NewLayout;
	B.srcQueueFamilyIndex	= VK_QUEUE_FAMILY_IGNORED;
	B.dstQueueFamilyIndex	= VK_QUEUE_FAMILY_IGNORED;
	B.image					= Image;
	B.subresourceRange.aspectMask	= Aspect;
	B.subresourceRange.levelCount	= Levels;
	B.subresourceRange.layerCount	= 1;
	VkDependencyInfo D = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	D.imageMemoryBarrierCount	= 1;
	D.pImageMemoryBarriers		= &B;
	vkCmdPipelineBarrier2( Commands, &D );
}

VkShaderModule UVulkanRenderDevice::CreateShader( const uint32_t* Code, size_t Size )
{
	VkShaderModuleCreateInfo Info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
	Info.codeSize	= Size;
	Info.pCode		= (const uint32_t*)Code;
	VkShaderModule Module = VK_NULL_HANDLE;
	if( !Check( vkCreateShaderModule(Device, &Info, NULL, &Module), TEXT("vkCreateShaderModule") ) )
		appErrorf( TEXT("Vulkan: can't make the shaders") );
	return Module;
}

/*-----------------------------------------------------------------------------
	Ray tracing (PLAN.md M78).
-----------------------------------------------------------------------------*/

// The device extensions ray-traced shadows need: acceleration structures
// and the shaders' inline ray queries. Acceleration structures need
// deferred host operations to be enabled too, though they aren't used.
static const char* RayTracingExtensions[] =
{
	VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
	VK_KHR_RAY_QUERY_EXTENSION_NAME,
	VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
};

//
// The features ray-traced shadows need, in the structures that ask for them
// (Vulkan12 chained to the others): buffers by device address, which
// acceleration structures are built from, and descriptor indexing, by
// which a shader picks a mesh's buffers or a texture from an array.
// Ask fills them in to ask the device for them; to see what a device has,
// they are left blank and passed to vkGetPhysicalDeviceFeatures2.
//
struct FRayTracingFeatures
{
	VkPhysicalDeviceVulkan12Features					Vulkan12;
	VkPhysicalDeviceAccelerationStructureFeaturesKHR	AccelerationStructure;
	VkPhysicalDeviceRayQueryFeaturesKHR					RayQuery;

	FRayTracingFeatures()
	{
		Vulkan12				= { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		AccelerationStructure	= { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
		RayQuery				= { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
		Vulkan12.pNext				= &AccelerationStructure;
		AccelerationStructure.pNext	= &RayQuery;
	}
	void* Chain( void* Next )
	{
		RayQuery.pNext = Next;
		return &Vulkan12;
	}
	void Ask()
	{
		Vulkan12.bufferDeviceAddress						= VK_TRUE;
		Vulkan12.descriptorIndexing							= VK_TRUE;
		Vulkan12.runtimeDescriptorArray						= VK_TRUE;
		Vulkan12.shaderSampledImageArrayNonUniformIndexing	= VK_TRUE;
		Vulkan12.descriptorBindingPartiallyBound			= VK_TRUE;
		Vulkan12.descriptorBindingVariableDescriptorCount	= VK_TRUE;
		AccelerationStructure.accelerationStructure			= VK_TRUE;
		RayQuery.rayQuery									= VK_TRUE;
	}

	// The first feature that Asked has and Have doesn't, or NULL.
	static const TCHAR* Missing( const FRayTracingFeatures& Have )
	{
		FRayTracingFeatures Asked;
		Asked.Ask();
		#define FEATURE(Struct,Name) if( Asked.Struct.Name && !Have.Struct.Name ) return TEXT(#Name);
		FEATURE(Vulkan12,bufferDeviceAddress)
		FEATURE(Vulkan12,descriptorIndexing)
		FEATURE(Vulkan12,runtimeDescriptorArray)
		FEATURE(Vulkan12,shaderSampledImageArrayNonUniformIndexing)
		FEATURE(Vulkan12,descriptorBindingPartiallyBound)
		FEATURE(Vulkan12,descriptorBindingVariableDescriptorCount)
		FEATURE(AccelerationStructure,accelerationStructure)
		FEATURE(RayQuery,rayQuery)
		#undef FEATURE
		return NULL;
	}
};

//
// What a device, drawing with the queue family Family, lacks of what
// ray-traced shadows need: the first extension or feature missing, or NULL
// if it has them all.
//
static const TCHAR* MissingForRayTracing( VkPhysicalDevice Device, DWORD Family )
{
	Uint32 NumExts = 0;
	vkEnumerateDeviceExtensionProperties( Device, NULL, &NumExts, NULL );
	TArray<VkExtensionProperties> Exts( NumExts );
	if( NumExts )
		vkEnumerateDeviceExtensionProperties( Device, NULL, &NumExts, &Exts(0) );
	for( INT i=0; i<ARRAY_COUNT(RayTracingExtensions); i++ )
	{
		UBOOL Has = 0;
		for( DWORD j=0; j<NumExts && !Has; j++ )
			Has = strcmp( Exts(j).extensionName, RayTracingExtensions[i] )==0;
		if( !Has )
		{
			static TCHAR Name[VK_MAX_EXTENSION_NAME_SIZE];
			return appFromUtf8( RayTracingExtensions[i], Name, ARRAY_COUNT(Name) );
		}
	}
	FRayTracingFeatures Have;
	VkPhysicalDeviceFeatures2 Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	Features.pNext = Have.Chain( NULL );
	vkGetPhysicalDeviceFeatures2( Device, &Features );
	if( const TCHAR* Feature = FRayTracingFeatures::Missing(Have) )
		return Feature;

	// Acceleration structures are built on the queue that draws, which must
	// take compute work for it.
	Uint32 NumFamilies = 0;
	vkGetPhysicalDeviceQueueFamilyProperties( Device, &NumFamilies, NULL );
	TArray<VkQueueFamilyProperties> Families( NumFamilies );
	vkGetPhysicalDeviceQueueFamilyProperties( Device, &NumFamilies, &Families(0) );
	if( Family>=NumFamilies || !(Families(Family).queueFlags & VK_QUEUE_COMPUTE_BIT) )
		return TEXT("a queue that draws and computes");
	return NULL;
}

/*-----------------------------------------------------------------------------
	The instance and the device.
-----------------------------------------------------------------------------*/

//
// Makes the instance, picks a device that can draw on the window, and
// makes what the device draws with. Returns 0, with the reason logged, if
// Vulkan 1.3 can't be had.
//
UBOOL UVulkanRenderDevice::CreateDevice()
{
	guard(UVulkanRenderDevice::CreateDevice);

	// Vulkan, as SDL loaded it for the window.
	PFN_vkGetInstanceProcAddr GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
	if( !GetInstanceProcAddr )
	{
		debugf( NAME_Init, TEXT("Vulkan: not available (%s)"), FromUtf8(SDL_GetError()) );
		return 0;
	}
	volkInitializeCustom( GetInstanceProcAddr );
	DWORD Version = volkGetInstanceVersion();
	if( Version<VK_API_VERSION_1_3 )
	{
		debugf( NAME_Init, TEXT("Vulkan: version %i.%i, and 1.3 is needed"), VK_API_VERSION_MAJOR(Version), VK_API_VERSION_MINOR(Version) );
		return 0;
	}

	// The instance, with the extensions the window's surface needs.
	Uint32 NumExtensions = 0;
	const char* const* Extensions = SDL_Vulkan_GetInstanceExtensions( &NumExtensions );
	if( !Extensions )
	{
		debugf( NAME_Init, TEXT("Vulkan: no surface extensions (%s)"), FromUtf8(SDL_GetError()) );
		return 0;
	}
	VkApplicationInfo App = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
	App.pApplicationName	= "Defiant";
	App.pEngineName			= "Unreal";
	App.apiVersion			= VK_API_VERSION_1_3;
	VkInstanceCreateInfo InstanceInfo = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	InstanceInfo.pApplicationInfo			= &App;
	InstanceInfo.enabledExtensionCount		= NumExtensions;
	InstanceInfo.ppEnabledExtensionNames	= Extensions;
	if( !Check( vkCreateInstance(&InstanceInfo, NULL, &Instance), TEXT("vkCreateInstance") ) )
		return 0;
	volkLoadInstanceOnly( Instance );
	if( !SDL_Vulkan_CreateSurface( Window, Instance, NULL, &WindowSurface ) )
	{
		debugf( NAME_Init, TEXT("Vulkan: no surface for the window (%s)"), FromUtf8(SDL_GetError()) );
		return 0;
	}

	// The device: one with Vulkan 1.3's dynamic rendering and
	// synchronization2, a queue that draws and shows on the window, and a
	// swapchain; a discrete one over an integrated one over the rest, and
	// of two alike, one that can trace if RayTracedShadows asks.
	Uint32 NumDevices = 0;
	vkEnumeratePhysicalDevices( Instance, &NumDevices, NULL );
	TArray<VkPhysicalDevice> Devices( NumDevices );
	vkEnumeratePhysicalDevices( Instance, &NumDevices, &Devices(0) );
	INT BestScore = -1;
	for( DWORD i=0; i<NumDevices; i++ )
	{
		// Each device is logged with why it can't be used, if it can't,
		// for when the game picks another than the player expects.
		VkPhysicalDeviceProperties Props;
		vkGetPhysicalDeviceProperties( Devices(i), &Props );
		FString DeviceName = FromUtf8( Props.deviceName );
		const TCHAR* Type
		=	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU		? TEXT("discrete")
		:	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU	? TEXT("integrated")
		:	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU		? TEXT("virtual")
		:	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU				? TEXT("CPU")
		:																  TEXT("other");
		#define SKIP_DEVICE(Why) \
			{ debugf( NAME_Init, TEXT("Vulkan: device %i, %s (%s, Vulkan %i.%i): %s"), i, *DeviceName, Type, \
				VK_API_VERSION_MAJOR(Props.apiVersion), VK_API_VERSION_MINOR(Props.apiVersion), Why ); continue; }
		if( Props.apiVersion<VK_API_VERSION_1_3 )
			SKIP_DEVICE( TEXT("not Vulkan 1.3") )
		VkPhysicalDeviceVulkan13Features Features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
		VkPhysicalDeviceFeatures2 Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		Features.pNext = &Features13;
		vkGetPhysicalDeviceFeatures2( Devices(i), &Features );
		if( !Features13.dynamicRendering || !Features13.synchronization2 )
			SKIP_DEVICE( TEXT("no dynamic rendering or synchronization2") )
		Uint32 NumExts = 0;
		vkEnumerateDeviceExtensionProperties( Devices(i), NULL, &NumExts, NULL );
		TArray<VkExtensionProperties> Exts( NumExts );
		if( NumExts )
			vkEnumerateDeviceExtensionProperties( Devices(i), NULL, &NumExts, &Exts(0) );
		UBOOL HasSwapchain = 0;
		for( DWORD j=0; j<NumExts; j++ )
			HasSwapchain |= strcmp( Exts(j).extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME )==0;
		if( !HasSwapchain )
			SKIP_DEVICE( TEXT("no swapchain") )
		Uint32 NumFamilies = 0;
		vkGetPhysicalDeviceQueueFamilyProperties( Devices(i), &NumFamilies, NULL );
		TArray<VkQueueFamilyProperties> Families( NumFamilies );
		vkGetPhysicalDeviceQueueFamilyProperties( Devices(i), &NumFamilies, &Families(0) );
		UBOOL CanDraw = 0;
		for( DWORD j=0; j<NumFamilies && !CanDraw; j++ )
		{
			VkBool32 CanPresent = VK_FALSE;
			vkGetPhysicalDeviceSurfaceSupportKHR( Devices(i), j, WindowSurface, &CanPresent );
			if( (Families(j).queueFlags & VK_QUEUE_GRAPHICS_BIT) && CanPresent )
			{
				INT Score
				=	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU		? 6
				:	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU	? 4
				:	Props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU				? 0
				:																  2;
				if( RayTracedShadows && !MissingForRayTracing(Devices(i), j) )
					Score++;
				debugf( NAME_Init, TEXT("Vulkan: device %i, %s (%s, Vulkan %i.%i): can draw, score %i"), i, *DeviceName, Type,
					VK_API_VERSION_MAJOR(Props.apiVersion), VK_API_VERSION_MINOR(Props.apiVersion), Score );
				if( Score>BestScore )
				{
					BestScore		= Score;
					PhysicalDevice	= Devices(i);
					QueueFamily		= j;
				}
				CanDraw = 1;
			}
		}
		if( !CanDraw )
			SKIP_DEVICE( TEXT("can't draw on the window") )
		#undef SKIP_DEVICE
	}
	if( BestScore<0 )
	{
		debugf( NAME_Init, TEXT("Vulkan: no device has Vulkan 1.3 and can draw on the window") );
		return 0;
	}
	VkPhysicalDeviceVulkan12Properties Props12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
	VkPhysicalDeviceProperties2 Props2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
	Props2.pNext = &Props12;
	vkGetPhysicalDeviceProperties2( PhysicalDevice, &Props2 );
	VkPhysicalDeviceProperties& Props = Props2.properties;
	VkPhysicalDeviceMemoryProperties Memory;
	vkGetPhysicalDeviceMemoryProperties( PhysicalDevice, &Memory );
	QWORD VideoMemory = 0;
	for( DWORD i=0; i<Memory.memoryHeapCount; i++ )
		if( Memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT )
			VideoMemory = Max<QWORD>( VideoMemory, Memory.memoryHeaps[i].size );
	FString DriverName = FromUtf8( Props12.driverName );
	FString DriverInfo = FromUtf8( Props12.driverInfo );
	debugf( NAME_Init, TEXT("Vulkan: %s, Vulkan %i.%i.%i, driver %s %s, %i MB of device memory, vendor %04x device %04x"), FromUtf8(Props.deviceName),
		VK_API_VERSION_MAJOR(Props.apiVersion), VK_API_VERSION_MINOR(Props.apiVersion), VK_API_VERSION_PATCH(Props.apiVersion),
		*DriverName, *DriverInfo, (INT)(VideoMemory>>20), Props.vendorID, Props.deviceID );

	// The device.
	VkPhysicalDeviceFeatures Available;
	vkGetPhysicalDeviceFeatures( PhysicalDevice, &Available );
	SupportsBC = Available.textureCompressionBC;

	// Multisampling and anisotropic filtering, as far as asked and as far as
	// the device goes.
	VkSampleCountFlags Counts = Props.limits.framebufferColorSampleCounts & Props.limits.framebufferDepthSampleCounts;
	Samples = VK_SAMPLE_COUNT_1_BIT;
	for( INT Count=2; Count<=Min(MultiSamples,64); Count*=2 )
		if( Counts & Count )
			Samples = (VkSampleCountFlagBits)Count;
	MaxAnisotropy = Available.samplerAnisotropy && Anisotropy>1 ? Min( (FLOAT)Anisotropy, Props.limits.maxSamplerAnisotropy ) : 0.f;
	if( Samples!=VK_SAMPLE_COUNT_1_BIT || MaxAnisotropy>0.f )
		debugf( NAME_Init, TEXT("Vulkan: %i samples a pixel, anisotropic filtering %ix"), (INT)Samples, (INT)MaxAnisotropy );
	AlphaToCoverage = SmoothMaskedEdges && Samples!=VK_SAMPLE_COUNT_1_BIT;
	if( AlphaToCoverage )
		debugf( NAME_Init, TEXT("Vulkan: masked edges smoothed") );

	// Ray-traced shadows, if asked and the device can trace; if it can't,
	// the frame is drawn without them. Whether it can, the settings overlay
	// says.
	const TCHAR* Missing = MissingForRayTracing( PhysicalDevice, QueueFamily );
	if( Missing )
		appSprintf( NoRayTracing, TEXT("The graphics card can't trace rays: it lacks %s."), Missing );
	else
		NoRayTracing[0] = 0;
	if( RayTracedShadows )
	{
		RayTracing = Missing==NULL;
		if( RayTracing )
			debugf( NAME_Init, TEXT("Vulkan: ray-traced shadows on") );
		else
			debugf( NAME_Init, TEXT("Vulkan: no ray-traced shadows (the device lacks %s)"), Missing );
		if( RayTracing && RayTracedAO )
			debugf( NAME_Init, TEXT("Vulkan: ray-traced ambient occlusion on") );
		if( RayTracing && RayTracedSoftShadows )
			debugf( NAME_Init, TEXT("Vulkan: soft shadows on") );
		if( RayTracing && RayTracedBounce>0.f )
			debugf( NAME_Init, TEXT("Vulkan: bounce light on, %.2f strong"), RayTracedBounce );
	}
	else if( RayTracedAO || RayTracedSoftShadows )
	{
		// They are part of the ray-traced shadows (PLAN.md M79). Bounce
		// light is too (M80), but it is on by default, waiting for them.
		debugf( NAME_Init, TEXT("Vulkan: RayTracedAO and RayTracedSoftShadows need RayTracedShadows") );
	}

	FLOAT Priority = 1.f;
	VkDeviceQueueCreateInfo QueueInfo = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	QueueInfo.queueFamilyIndex	= QueueFamily;
	QueueInfo.queueCount		= 1;
	QueueInfo.pQueuePriorities	= &Priority;
	VkPhysicalDeviceVulkan13Features Features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	Features13.dynamicRendering	= VK_TRUE;
	Features13.synchronization2	= VK_TRUE;
	Features13.shaderDemoteToHelperInvocation = VK_TRUE;	// What glslang makes of the shaders' discard.
	FRayTracingFeatures RayTracingFeatures;
	if( RayTracing )
	{
		RayTracingFeatures.Ask();
		Features13.pNext = RayTracingFeatures.Chain( NULL );
	}
	VkPhysicalDeviceFeatures2 Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	Features.pNext = &Features13;
	Features.features.textureCompressionBC = SupportsBC;
	Features.features.samplerAnisotropy = MaxAnisotropy>0.f;
	TArray<const char*> DeviceExtensions;
	DeviceExtensions.AddItem( VK_KHR_SWAPCHAIN_EXTENSION_NAME );
	if( RayTracing )
		for( INT i=0; i<ARRAY_COUNT(RayTracingExtensions); i++ )
			DeviceExtensions.AddItem( RayTracingExtensions[i] );
	VkDeviceCreateInfo DeviceInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	DeviceInfo.pNext					= &Features;
	DeviceInfo.queueCreateInfoCount		= 1;
	DeviceInfo.pQueueCreateInfos		= &QueueInfo;
	DeviceInfo.enabledExtensionCount	= DeviceExtensions.Num();
	DeviceInfo.ppEnabledExtensionNames	= &DeviceExtensions(0);
	if( !Check( vkCreateDevice(PhysicalDevice, &DeviceInfo, NULL, &Device), TEXT("vkCreateDevice") ) )
		return 0;
	volkLoadDevice( Device );
	vkGetDeviceQueue( Device, QueueFamily, 0, &Queue );

	// Its memory, with buffers' device addresses for ray tracing, whose
	// acceleration structures are built from them.
	VmaVulkanFunctions Functions = {};
	Functions.vkGetInstanceProcAddr	= vkGetInstanceProcAddr;
	Functions.vkGetDeviceProcAddr	= vkGetDeviceProcAddr;
	VmaAllocatorCreateInfo AllocatorInfo = {};
	AllocatorInfo.physicalDevice	= PhysicalDevice;
	AllocatorInfo.device			= Device;
	AllocatorInfo.instance			= Instance;
	AllocatorInfo.vulkanApiVersion	= VK_API_VERSION_1_3;
	AllocatorInfo.pVulkanFunctions	= &Functions;
	if( RayTracing )
		AllocatorInfo.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
	if( !Check( vmaCreateAllocator(&AllocatorInfo, &Allocator), TEXT("vmaCreateAllocator") ) )
		return 0;

	// A depth format of 24 bits or more.
	static const VkFormat DepthFormats[] = { VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D24_UNORM_S8_UINT };
	DepthFormat = VK_FORMAT_UNDEFINED;
	for( INT i=0; i<ARRAY_COUNT(DepthFormats) && DepthFormat==VK_FORMAT_UNDEFINED; i++ )
	{
		VkFormatProperties FormatProps;
		vkGetPhysicalDeviceFormatProperties( PhysicalDevice, DepthFormats[i], &FormatProps );
		if( FormatProps.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT )
			DepthFormat = DepthFormats[i];
	}
	if( DepthFormat==VK_FORMAT_UNDEFINED )
	{
		debugf( NAME_Init, TEXT("Vulkan: no depth buffer format") );
		return 0;
	}

	// Commands and their synchronization. Each of a frame's two sets has a
	// pool, whose buffers are reset with it once its frame is done;
	// ReadFrame resets its own buffer on its own, which its pool must allow.
	VkCommandPoolCreateInfo PoolInfo = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	PoolInfo.queueFamilyIndex = QueueFamily;
	if
	(	!Check( vkCreateCommandPool(Device, &PoolInfo, NULL, &CommandPool), TEXT("vkCreateCommandPool") )
	||	!Check( vkCreateCommandPool(Device, &PoolInfo, NULL, &FlightCommandPool), TEXT("vkCreateCommandPool") ) )
		return 0;
	PoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	if( !Check( vkCreateCommandPool(Device, &PoolInfo, NULL, &OneTimePool), TEXT("vkCreateCommandPool") ) )
		return 0;
	VkCommandBuffer Buffers[2];
	VkCommandBufferAllocateInfo BufferInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	BufferInfo.commandPool			= CommandPool;
	BufferInfo.level				= VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	BufferInfo.commandBufferCount	= ARRAY_COUNT(Buffers);
	if( !Check( vkAllocateCommandBuffers(Device, &BufferInfo, Buffers), TEXT("vkAllocateCommandBuffers") ) )
		return 0;
	DrawCommands	= Buffers[0];
	UploadCommands	= Buffers[1];
	BufferInfo.commandPool = FlightCommandPool;
	if( !Check( vkAllocateCommandBuffers(Device, &BufferInfo, Buffers), TEXT("vkAllocateCommandBuffers") ) )
		return 0;
	FlightDrawCommands		= Buffers[0];
	FlightUploadCommands	= Buffers[1];
	BufferInfo.commandPool			= OneTimePool;
	BufferInfo.commandBufferCount	= 1;
	if( !Check( vkAllocateCommandBuffers(Device, &BufferInfo, &OneTimeCommands), TEXT("vkAllocateCommandBuffers") ) )
		return 0;
	RetiredAtSubmit = RetiredAtSubmitAccels = 0;
	VkFenceCreateInfo FenceInfo = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	VkSemaphoreCreateInfo SemaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
	if
	(	!Check( vkCreateFence(Device, &FenceInfo, NULL, &FrameFence), TEXT("vkCreateFence") )
	||	!Check( vkCreateSemaphore(Device, &SemaphoreInfo, NULL, &AcquireSemaphore), TEXT("vkCreateSemaphore") ) )
		return 0;

	// The GPU's clock, if the queue has one: without it, FrameGpuMs stays
	// unknown.
	Uint32 NumQueueFamilies = 0;
	vkGetPhysicalDeviceQueueFamilyProperties( PhysicalDevice, &NumQueueFamilies, NULL );
	TArray<VkQueueFamilyProperties> QueueFamilies( NumQueueFamilies );
	if( NumQueueFamilies )
		vkGetPhysicalDeviceQueueFamilyProperties( PhysicalDevice, &NumQueueFamilies, &QueueFamilies(0) );
	DWORD TimeBits = QueueFamily<NumQueueFamilies ? QueueFamilies(QueueFamily).timestampValidBits : 0;
	VkQueryPoolCreateInfo QueryInfo = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
	QueryInfo.queryType		= VK_QUERY_TYPE_TIMESTAMP;
	QueryInfo.queryCount	= 3;
	TimeQueries	 = VK_NULL_HANDLE;
	TimedUploads = 0;
	StreamMemory = 0;
	if( TimeBits && Props.limits.timestampPeriod>0.f && vkCreateQueryPool( Device, &QueryInfo, NULL, &TimeQueries )==VK_SUCCESS )
	{
		TimeScale = Props.limits.timestampPeriod * 1.e-6;
		TimeMask  = TimeBits>=64 ? ~(QWORD)0 : ((QWORD)1 << TimeBits) - 1;
	}
	else TimeQueries = VK_NULL_HANDLE;

	// The layouts: a texture a set, and the scene's constants.
	VkDescriptorSetLayoutBinding Binding = {};
	Binding.binding			= 0;
	Binding.descriptorType	= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	Binding.descriptorCount	= 1;
	Binding.stageFlags		= VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo SetLayoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	SetLayoutInfo.bindingCount	= 1;
	SetLayoutInfo.pBindings		= &Binding;
	if( !Check( vkCreateDescriptorSetLayout(Device, &SetLayoutInfo, NULL, &TextureSetLayout), TEXT("vkCreateDescriptorSetLayout") ) )
		return 0;

	// With ray tracing, a third set: the top level the light maps' shadows
	// are traced against.
	if( RayTracing && !CreateTraceSetLayout() )
	{
		debugf( NAME_Init, TEXT("Vulkan: no ray-traced shadows (what they draw with can't be made)") );
		appStrcpy( NoRayTracing, TEXT("The graphics card couldn't make what ray tracing draws with.") );
		RayTracing = 0;
	}
	VkDescriptorSetLayout SetLayouts[3] = { TextureSetLayout, TextureSetLayout, TraceSetLayout };
	VkPushConstantRange SceneRange = { VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(FSceneConstants) };
	VkPipelineLayoutCreateInfo LayoutInfo = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	LayoutInfo.setLayoutCount			= RayTracing ? 3 : 2;
	LayoutInfo.pSetLayouts				= SetLayouts;
	LayoutInfo.pushConstantRangeCount	= 1;
	LayoutInfo.pPushConstantRanges		= &SceneRange;
	if( !Check( vkCreatePipelineLayout(Device, &LayoutInfo, NULL, &SceneLayout), TEXT("vkCreatePipelineLayout") ) )
		return 0;
	VkPushConstantRange PresentRange = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(FLOAT) };
	LayoutInfo.setLayoutCount			= 1;
	LayoutInfo.pPushConstantRanges		= &PresentRange;
	if( !Check( vkCreatePipelineLayout(Device, &LayoutInfo, NULL, &PresentLayout), TEXT("vkCreatePipelineLayout") ) )
		return 0;
	SceneVert	= CreateShader( SpvSceneVert,   sizeof(SpvSceneVert) );
	SceneFrag	= CreateShader( SpvSceneFrag,   sizeof(SpvSceneFrag) );
	PresentVert	= CreateShader( SpvPresentVert, sizeof(SpvPresentVert) );
	PresentFrag	= CreateShader( SpvPresentFrag, sizeof(SpvPresentFrag) );

	// The samplers, as Direct3D's texture stages had them: wrapping,
	// filtered unless PF_NoSmooth, the nearest mipmap unless trilinear,
	// and a level-of-detail bias of -0.5. Anisotropy, if asked, filters the
	// filtered ones further.
	for( INT i=0; i<SAMPLER_MAX; i++ )
	{
		VkSamplerCreateInfo SamplerInfo = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		SamplerInfo.magFilter		= (i & SAMPLER_Point) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
		SamplerInfo.minFilter		= SamplerInfo.magFilter;
		SamplerInfo.mipmapMode		= UseTrilinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
		SamplerInfo.addressModeU	= VK_SAMPLER_ADDRESS_MODE_REPEAT;
		SamplerInfo.addressModeV	= VK_SAMPLER_ADDRESS_MODE_REPEAT;
		SamplerInfo.addressModeW	= VK_SAMPLER_ADDRESS_MODE_REPEAT;
		SamplerInfo.mipLodBias		= -0.5f;
		SamplerInfo.minLod			= 0.f;
		SamplerInfo.maxLod			= (i & SAMPLER_Mips) ? VK_LOD_CLAMP_NONE : 0.f;
		SamplerInfo.anisotropyEnable	= MaxAnisotropy>0.f && !(i & SAMPLER_Point);
		SamplerInfo.maxAnisotropy		= SamplerInfo.anisotropyEnable ? MaxAnisotropy : 1.f;
		if( !Check( vkCreateSampler(Device, &SamplerInfo, NULL, &Samplers[i]), TEXT("vkCreateSampler") ) )
			return 0;
	}
	VkSamplerCreateInfo SamplerInfo = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	SamplerInfo.magFilter		= VK_FILTER_LINEAR;
	SamplerInfo.minFilter		= VK_FILTER_LINEAR;
	SamplerInfo.addressModeU	= VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	SamplerInfo.addressModeV	= VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	SamplerInfo.addressModeW	= VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	if( !Check( vkCreateSampler(Device, &SamplerInfo, NULL, &PresentSampler), TEXT("vkCreateSampler") ) )
		return 0;

	// What tracing draws and builds with; without it, the frame is drawn
	// without shadows.
	if( RayTracing && !CreateTracing() )
	{
		debugf( NAME_Init, TEXT("Vulkan: no ray-traced shadows (what they draw with can't be made)") );
		DestroyTracing();
		RayTracing = 0;
	}

	// The pipelines the game has used before, made now rather than when a
	// frame first needs one.
	PipelineIdentity.Empty();
	PipelineIdentity.Add( 3*sizeof(DWORD) + VK_UUID_SIZE );
	DWORD DriverIds[3] = { Props.vendorID, Props.deviceID, Props.driverVersion };
	appMemcpy( &PipelineIdentity(0), DriverIds, sizeof(DriverIds) );
	appMemcpy( &PipelineIdentity(sizeof(DriverIds)), Props.pipelineCacheUUID, VK_UUID_SIZE );
	LoadPipelines();

	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Pipelines made ahead (PLAN.md M88).
-----------------------------------------------------------------------------*/

// What the scene's pipeline keys mean (see GetScenePipeline): changed
// whenever that changes, so that an old file is set aside.
#define VULKAN_PIPELINE_KEYS	1

static const TCHAR* VulkanPipelineFile = TEXT("VulkanDrv.cache");

//
// Makes the pipeline cache from the file, and from it, every pipeline the
// file lists that this device draws with.
//
void UVulkanRenderDevice::LoadPipelines()
{
	guard(UVulkanRenderDevice::LoadPipelines);
	FTime Start = appSeconds();
	FPipelineFile File;
	File.KeyVersion	= VULKAN_PIPELINE_KEYS;
	File.Identity	= PipelineIdentity;
	File.Load( VulkanPipelineFile, TEXT("Vulkan") );

	VkPipelineCacheCreateInfo Info = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
	Info.initialDataSize	= File.Blob.Num();
	Info.pInitialData		= File.Blob.Num() ? &File.Blob(0) : NULL;
	if( vkCreatePipelineCache( Device, &Info, NULL, &PipelineCache )!=VK_SUCCESS )
	{
		// The driver wouldn't take the data: start with none.
		Info.initialDataSize	= 0;
		Info.pInitialData		= NULL;
		File.Keys.Empty();
		if( !Check( vkCreatePipelineCache( Device, &Info, NULL, &PipelineCache ), TEXT("vkCreatePipelineCache") ) )
			PipelineCache = VK_NULL_HANDLE;
	}

	// Pipelines that trace shadows need a device that traces, and those with
	// alpha to coverage multisampling; they stay on the list for when the
	// device has them.
	PipelineKeys = File.Keys;
	INT Made = 0;
	for( INT i=0; i<PipelineKeys.Num(); i++ )
	{
		if( (PipelineKeys(i) & PIPELINE_Traced) && !RayTracing )
			continue;
		if( (PipelineKeys(i) & PIPELINE_AlphaToCoverage) && !AlphaToCoverage )
			continue;
		GetScenePipeline( PipelineKeys(i) );
		Made++;
	}
	NewPipelines = 0;
	if( PipelineKeys.Num() )
		debugf( NAME_Init, TEXT("Vulkan: made %i pipelines ahead in %.0f ms"), Made, (appSeconds()-Start)*1000.0 );
	unguard;
}

//
// Writes the pipeline cache and the keys to the file, if new pipelines were
// made since it was read or last written.
//
void UVulkanRenderDevice::SavePipelines()
{
	guard(UVulkanRenderDevice::SavePipelines);
	if( !Device || !PipelineCache || !NewPipelines )
		return;
	FPipelineFile File;
	File.KeyVersion	= VULKAN_PIPELINE_KEYS;
	File.Identity	= PipelineIdentity;
	File.Keys		= PipelineKeys;
	size_t Size = 0;
	if( vkGetPipelineCacheData( Device, PipelineCache, &Size, NULL )==VK_SUCCESS && Size )
	{
		File.Blob.Add( (INT)Size );
		if( vkGetPipelineCacheData( Device, PipelineCache, &Size, &File.Blob(0) )!=VK_SUCCESS )
			File.Blob.Empty();
		else
			File.Blob.Remove( (INT)Size, File.Blob.Num()-(INT)Size );
	}
	if( File.Save( VulkanPipelineFile, TEXT("Vulkan") ) )
		NewPipelines = 0;
	unguard;
}

//
// Lets go of everything Vulkan.
//
void UVulkanRenderDevice::StopDevice()
{
	guard(UVulkanRenderDevice::StopDevice);
	if( Device )
	{
		WaitIdle();
		if( !GIsCriticalError )
			SavePipelines();
		DestroyTracing();
		ReleaseTextures();
		DestroySwapchain();
		DestroyFrameImages();
		for( INT i=0; i<Stream.Num(); i++ )
			vmaDestroyBuffer( Allocator, Stream(i).Buffer, Stream(i).Allocation );
		for( INT i=0; i<FlightStream.Num(); i++ )
			vmaDestroyBuffer( Allocator, FlightStream(i).Buffer, FlightStream(i).Allocation );
		Stream.Empty();
		FlightStream.Empty();
		StreamChunk = 0;
		for( TMap<DWORD,VkPipeline>::TIterator It(ScenePipelines); It; ++It )
			vkDestroyPipeline( Device, It.Value(), NULL );
		ScenePipelines.Empty();
		if( PresentPipeline )
			vkDestroyPipeline( Device, PresentPipeline, NULL );
		PresentPipeline = VK_NULL_HANDLE;
		if( PipelineCache )
			vkDestroyPipelineCache( Device, PipelineCache, NULL );
		PipelineCache = VK_NULL_HANDLE;
		PipelineKeys.Empty();
		NewPipelines = 0;
		for( INT i=0; i<DescriptorPools.Num(); i++ )
			vkDestroyDescriptorPool( Device, DescriptorPools(i), NULL );
		DescriptorPools.Empty();
		for( INT i=0; i<SAMPLER_MAX; i++ )
			if( Samplers[i] )
				vkDestroySampler( Device, Samplers[i], NULL );
		if( PresentSampler )
			vkDestroySampler( Device, PresentSampler, NULL );
		VkShaderModule Shaders[] = { SceneVert, SceneFrag, PresentVert, PresentFrag };
		for( INT i=0; i<ARRAY_COUNT(Shaders); i++ )
			if( Shaders[i] )
				vkDestroyShaderModule( Device, Shaders[i], NULL );
		if( SceneLayout )
			vkDestroyPipelineLayout( Device, SceneLayout, NULL );
		if( PresentLayout )
			vkDestroyPipelineLayout( Device, PresentLayout, NULL );
		if( TextureSetLayout )
			vkDestroyDescriptorSetLayout( Device, TextureSetLayout, NULL );
		if( TraceSetLayout )
			vkDestroyDescriptorSetLayout( Device, TraceSetLayout, NULL );
		if( AcquireSemaphore )
			vkDestroySemaphore( Device, AcquireSemaphore, NULL );
		if( FrameFence )
			vkDestroyFence( Device, FrameFence, NULL );
		if( TimeQueries )
			vkDestroyQueryPool( Device, TimeQueries, NULL );
		if( CommandPool )
			vkDestroyCommandPool( Device, CommandPool, NULL );
		if( FlightCommandPool )
			vkDestroyCommandPool( Device, FlightCommandPool, NULL );
		if( OneTimePool )
			vkDestroyCommandPool( Device, OneTimePool, NULL );
		if( Allocator )
			vmaDestroyAllocator( Allocator );
		vkDestroyDevice( Device, NULL );
	}
	if( WindowSurface )
		SDL_Vulkan_DestroySurface( Instance, WindowSurface, NULL );
	if( Instance )
		vkDestroyInstance( Instance, NULL );

	// All of it is gone.
	Instance = VK_NULL_HANDLE; WindowSurface = VK_NULL_HANDLE; PhysicalDevice = VK_NULL_HANDLE; Device = VK_NULL_HANDLE;
	Allocator = NULL; CommandPool = FlightCommandPool = OneTimePool = VK_NULL_HANDLE; FrameFence = VK_NULL_HANDLE; AcquireSemaphore = VK_NULL_HANDLE;
	TimeQueries = VK_NULL_HANDLE;
	TextureSetLayout = VK_NULL_HANDLE; SceneLayout = VK_NULL_HANDLE; PresentLayout = VK_NULL_HANDLE; TraceSetLayout = VK_NULL_HANDLE;
	SceneVert = SceneFrag = PresentVert = PresentFrag = VK_NULL_HANDLE;
	for( INT i=0; i<SAMPLER_MAX; i++ )
		Samplers[i] = VK_NULL_HANDLE;
	PresentSampler = VK_NULL_HANDLE;
	FrameSubmitted = Uploading = InFrame = RayTracing = 0;
	unguard;
}

//
// Waits for the frame in flight, then lets its memory and the textures it
// was the last to use go.
//
void UVulkanRenderDevice::WaitForFrame()
{
	if( FrameSubmitted )
	{
		DOUBLE WaitStart = appRealSeconds();
		vkWaitForFences( Device, 1, &FrameFence, VK_TRUE, UINT64_MAX );
		vkResetFences( Device, 1, &FrameFence );
		FrameWaitMs = (FLOAT)( (appRealSeconds() - WaitStart) * 1000.0 );

		// How long it took the GPU, from its first command to its last, and
		// how much of that went before its drawing.
		QWORD Times[3] = { 0, 0, 0 };
		if
		(	TimeQueries
		&&	vkGetQueryPoolResults( Device, TimeQueries, 0, TimedUploads ? 3 : 2, sizeof(Times), Times, sizeof(Times[0]), VK_QUERY_RESULT_64_BIT )==VK_SUCCESS )
		{
			FrameGpuMs	 = (FLOAT)( ((Times[1] - Times[TimedUploads ? 2 : 0]) & TimeMask) * TimeScale );
			FrameBuildMs = TimedUploads ? (FLOAT)( ((Times[0] - Times[2]) & TimeMask) * TimeScale ) : 0.f;
		}

		// Its set can be recorded again, and the textures taken out of the
		// cache before it was submitted can go, with the acceleration
		// structures let go of by then. (Those since may be in the frame
		// being recorded.)
		vkResetCommandPool( Device, FlightCommandPool, 0 );
		FrameSubmitted = 0;
		FreeStream();
		RetireTextures( RetiredAtSubmit );
		ReleaseRetired( RetiredAtSubmitAccels );
		RetiredAtSubmit = RetiredAtSubmitAccels = 0;
	}
}

//
// Waits until the device is done with everything it was given.
//
void UVulkanRenderDevice::WaitIdle()
{
	WaitForFrame();
	vkDeviceWaitIdle( Device );
}

/*-----------------------------------------------------------------------------
	The swapchain.
-----------------------------------------------------------------------------*/

//
// Makes the swapchain for the window as it is now. Returns 0 if there is
// nothing to show on (a minimized window).
//
UBOOL UVulkanRenderDevice::CreateSwapchain()
{
	guard(UVulkanRenderDevice::CreateSwapchain);
	SwapchainStale = 0;
	VkSurfaceCapabilitiesKHR Caps;
	if( !Check( vkGetPhysicalDeviceSurfaceCapabilitiesKHR(PhysicalDevice, WindowSurface, &Caps), TEXT("vkGetPhysicalDeviceSurfaceCapabilitiesKHR") ) )
		return 0;

	// The window's size.
	VkExtent2D Extent = Caps.currentExtent;
	if( Extent.width==0xffffffff )
	{
		INT W=0, H=0;
		SDL_GetWindowSizeInPixels( Window, &W, &H );
		Extent.width	= Clamp<DWORD>( W, Caps.minImageExtent.width,  Caps.maxImageExtent.width );
		Extent.height	= Clamp<DWORD>( H, Caps.minImageExtent.height, Caps.maxImageExtent.height );
	}
	if( !Extent.width || !Extent.height )
		return 0;

	// Eight bits a channel, without sRGB's conversion: the frame is in the
	// game's own colors.
	Uint32 NumFormats = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR( PhysicalDevice, WindowSurface, &NumFormats, NULL );
	if( !NumFormats )
		return 0;
	TArray<VkSurfaceFormatKHR> Formats( NumFormats );
	vkGetPhysicalDeviceSurfaceFormatsKHR( PhysicalDevice, WindowSurface, &NumFormats, &Formats(0) );
	VkSurfaceFormatKHR Format = Formats(0);
	for( DWORD i=0; i<NumFormats; i++ )
		if
		(	(Formats(i).format==VK_FORMAT_B8G8R8A8_UNORM || Formats(i).format==VK_FORMAT_R8G8B8A8_UNORM)
		&&	Formats(i).colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR )
		{
			Format = Formats(i);
			break;
		}

	// Waiting for the display's refresh with UseVSync; otherwise not.
	Uint32 NumModes = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR( PhysicalDevice, WindowSurface, &NumModes, NULL );
	TArray<VkPresentModeKHR> Modes( NumModes );
	if( NumModes )
		vkGetPhysicalDeviceSurfacePresentModesKHR( PhysicalDevice, WindowSurface, &NumModes, &Modes(0) );
	VkPresentModeKHR Mode = VK_PRESENT_MODE_FIFO_KHR;
	if( !UseVSync )
	{
		for( DWORD i=0; i<NumModes; i++ )
			if( Modes(i)==VK_PRESENT_MODE_MAILBOX_KHR )
				Mode = VK_PRESENT_MODE_MAILBOX_KHR;
		for( DWORD i=0; i<NumModes && Mode==VK_PRESENT_MODE_FIFO_KHR; i++ )
			if( Modes(i)==VK_PRESENT_MODE_IMMEDIATE_KHR )
				Mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
	}

	// The swapchain, in place of the old one.
	DWORD NumImages = Caps.minImageCount + 1;
	if( Caps.maxImageCount && NumImages>Caps.maxImageCount )
		NumImages = Caps.maxImageCount;
	VkSwapchainCreateInfoKHR Info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
	Info.surface			= WindowSurface;
	Info.minImageCount		= NumImages;
	Info.imageFormat		= Format.format;
	Info.imageColorSpace	= Format.colorSpace;
	Info.imageExtent		= Extent;
	Info.imageArrayLayers	= 1;
	Info.imageUsage			= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	Info.imageSharingMode	= VK_SHARING_MODE_EXCLUSIVE;
	Info.preTransform		= Caps.currentTransform;
	Info.compositeAlpha		= (Caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : (VkCompositeAlphaFlagBitsKHR)(Caps.supportedCompositeAlpha & -(INT)Caps.supportedCompositeAlpha);
	Info.presentMode		= Mode;
	Info.clipped			= VK_TRUE;
	Info.oldSwapchain		= Swapchain;
	VkSwapchainKHR NewSwapchain = VK_NULL_HANDLE;
	VkResult Result = vkCreateSwapchainKHR( Device, &Info, NULL, &NewSwapchain );
	DestroySwapchain();
	if( !Check( Result, TEXT("vkCreateSwapchainKHR") ) )
		return 0;
	Swapchain		= NewSwapchain;
	SwapchainFormat	= Format.format;
	SwapchainExtent	= Extent;

	// Its images.
	Uint32 Count = 0;
	vkGetSwapchainImagesKHR( Device, Swapchain, &Count, NULL );
	SwapchainImages.Empty();
	SwapchainImages.Add( Count );
	vkGetSwapchainImagesKHR( Device, Swapchain, &Count, &SwapchainImages(0) );
	for( DWORD i=0; i<Count; i++ )
	{
		VkImageViewCreateInfo ViewInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		ViewInfo.image		= SwapchainImages(i);
		ViewInfo.viewType	= VK_IMAGE_VIEW_TYPE_2D;
		ViewInfo.format		= SwapchainFormat;
		ViewInfo.subresourceRange.aspectMask	= VK_IMAGE_ASPECT_COLOR_BIT;
		ViewInfo.subresourceRange.levelCount	= 1;
		ViewInfo.subresourceRange.layerCount	= 1;
		VkImageView View = VK_NULL_HANDLE;
		Check( vkCreateImageView(Device, &ViewInfo, NULL, &View), TEXT("vkCreateImageView") );
		SwapchainViews.AddItem( View );
		VkSemaphoreCreateInfo SemaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		VkSemaphore Semaphore = VK_NULL_HANDLE;
		Check( vkCreateSemaphore(Device, &SemaphoreInfo, NULL, &Semaphore), TEXT("vkCreateSemaphore") );
		PresentSemaphores.AddItem( Semaphore );
	}
	if( PresentPipelineFormat!=SwapchainFormat )
		CreatePresentPipeline();
	const TCHAR* ModeName
	=	Mode==VK_PRESENT_MODE_MAILBOX_KHR	? TEXT("mailbox")
	:	Mode==VK_PRESENT_MODE_IMMEDIATE_KHR	? TEXT("immediate")
	:										  TEXT("FIFO, waiting for the display");
	const TCHAR* FormatName
	=	Format.format==VK_FORMAT_B8G8R8A8_UNORM	? TEXT("B8G8R8A8")
	:	Format.format==VK_FORMAT_R8G8B8A8_UNORM	? TEXT("R8G8B8A8")
	:											  TEXT("another");
	debugf( NAME_Init, TEXT("Vulkan: swapchain %ix%i, %i images, format %s (%i), present mode %s"), Extent.width, Extent.height, Count, FormatName, (INT)Format.format, ModeName );
	return 1;
	unguard;
}

//
// Lets go of the swapchain. (The device must be idle.)
//
void UVulkanRenderDevice::DestroySwapchain()
{
	for( INT i=0; i<SwapchainViews.Num(); i++ )
		vkDestroyImageView( Device, SwapchainViews(i), NULL );
	for( INT i=0; i<PresentSemaphores.Num(); i++ )
		vkDestroySemaphore( Device, PresentSemaphores(i), NULL );
	SwapchainViews.Empty();
	PresentSemaphores.Empty();
	SwapchainImages.Empty();
	if( Swapchain )
		vkDestroySwapchainKHR( Device, Swapchain, NULL );
	Swapchain = VK_NULL_HANDLE;
}

/*-----------------------------------------------------------------------------
	The frame's images.
-----------------------------------------------------------------------------*/

//
// Makes the color and depth images at the viewport's size, and with
// multisampling, the image of the color's samples.
//
void UVulkanRenderDevice::CreateFrameImages()
{
	guard(UVulkanRenderDevice::CreateFrameImages);
	FrameX = Max( Viewport->SizeX, 1 );
	FrameY = Max( Viewport->SizeY, 1 );
	enum { IMAGE_Color, IMAGE_Depth, IMAGE_Sampled };
	for( INT Kind=IMAGE_Color; Kind<=(Samples!=VK_SAMPLE_COUNT_1_BIT ? IMAGE_Sampled : IMAGE_Depth); Kind++ )
	{
		VkImageCreateInfo Info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		Info.imageType		= VK_IMAGE_TYPE_2D;
		Info.format			= Kind==IMAGE_Depth ? DepthFormat : FRAME_FORMAT;
		Info.extent			= { (DWORD)FrameX, (DWORD)FrameY, 1 };
		Info.mipLevels		= 1;
		Info.arrayLayers	= 1;
		Info.samples		= Kind==IMAGE_Color ? VK_SAMPLE_COUNT_1_BIT : Samples;
		Info.tiling			= VK_IMAGE_TILING_OPTIMAL;
		Info.usage			= Kind==IMAGE_Depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
							: Kind==IMAGE_Sampled ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
							: VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		VmaAllocationCreateInfo AllocInfo = {};
		AllocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
		VkImage&		Image		= Kind==IMAGE_Depth ? DepthImage : Kind==IMAGE_Sampled ? SampledImage : ColorImage;
		VmaAllocation&	Allocation	= Kind==IMAGE_Depth ? DepthAllocation : Kind==IMAGE_Sampled ? SampledAllocation : ColorAllocation;
		VkImageView&	View		= Kind==IMAGE_Depth ? DepthView : Kind==IMAGE_Sampled ? SampledView : ColorView;
		if( !Check( vmaCreateImage(Allocator, &Info, &AllocInfo, &Image, &Allocation, NULL), TEXT("vmaCreateImage") ) )
			appErrorf( TEXT("Vulkan: can't make a %ix%i frame"), FrameX, FrameY );
		VkImageViewCreateInfo ViewInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		ViewInfo.image		= Image;
		ViewInfo.viewType	= VK_IMAGE_VIEW_TYPE_2D;
		ViewInfo.format		= Info.format;
		ViewInfo.subresourceRange.aspectMask	= Kind==IMAGE_Depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
		ViewInfo.subresourceRange.levelCount	= 1;
		ViewInfo.subresourceRange.layerCount	= 1;
		Check( vkCreateImageView(Device, &ViewInfo, NULL, &View), TEXT("vkCreateImageView") );
	}
	ColorReady = 0;
	PresentSet = AllocateSet( ColorView, PresentSampler, PresentSetPool );
	unguard;
}

//
// Lets go of the frame's images. (The device must be idle.)
//
void UVulkanRenderDevice::DestroyFrameImages()
{
	if( PresentSet )
		vkFreeDescriptorSets( Device, PresentSetPool, 1, &PresentSet );
	PresentSet = VK_NULL_HANDLE;
	if( ColorView )
		vkDestroyImageView( Device, ColorView, NULL );
	if( DepthView )
		vkDestroyImageView( Device, DepthView, NULL );
	if( SampledView )
		vkDestroyImageView( Device, SampledView, NULL );
	if( ColorImage )
		vmaDestroyImage( Allocator, ColorImage, ColorAllocation );
	if( DepthImage )
		vmaDestroyImage( Allocator, DepthImage, DepthAllocation );
	if( SampledImage )
		vmaDestroyImage( Allocator, SampledImage, SampledAllocation );
	ColorView = DepthView = SampledView = VK_NULL_HANDLE;
	ColorImage = DepthImage = SampledImage = VK_NULL_HANDLE;
	ColorAllocation = DepthAllocation = SampledAllocation = NULL;
	ColorReady = 0;
	FrameX = FrameY = 0;
}

/*-----------------------------------------------------------------------------
	Pipelines.
-----------------------------------------------------------------------------*/

//
// The scene's pipeline for a key (see PipelineKey): its blending, whether
// it draws lines, and whether it traces shadows.
//
VkPipeline UVulkanRenderDevice::GetScenePipeline( DWORD Key )
{
	guard(UVulkanRenderDevice::GetScenePipeline);
	if( VkPipeline* Found = ScenePipelines.Find(Key) )
		return *Found;

	// Direct3D's blend factors.
	static const VkBlendFactor Factors[] =
	{
		VK_BLEND_FACTOR_ZERO,
		VK_BLEND_FACTOR_ONE,
		VK_BLEND_FACTOR_SRC_COLOR,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
		VK_BLEND_FACTOR_SRC_ALPHA,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
		VK_BLEND_FACTOR_DST_COLOR,
	};
	UBOOL Lines = Key & 1;
	UBOOL Blend = (Key>>1) & 1;
	VkBlendFactor Src  = Factors[(Key>>2) & 7];
	VkBlendFactor Dest = Factors[(Key>>5) & 7];

	VkPipelineShaderStageCreateInfo ShaderStages[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
	ShaderStages[0].stage		= VK_SHADER_STAGE_VERTEX_BIT;
	ShaderStages[0].module	= SceneVert;
	ShaderStages[0].pName		= "main";
	ShaderStages[1].stage		= VK_SHADER_STAGE_FRAGMENT_BIT;
	ShaderStages[1].module	= (Key & PIPELINE_Traced) && SceneTraceFrag ? ((Key & PIPELINE_TracedEach) ? SceneTraceEachFrag : SceneTraceFrag) : SceneFrag;
	ShaderStages[1].pName		= "main";

	VkVertexInputBindingDescription VertexBinding = { 0, sizeof(FHardwareVertex), VK_VERTEX_INPUT_RATE_VERTEX };
	VkVertexInputAttributeDescription Attributes[] =
	{
		{ 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, (uint32_t)STRUCT_OFFSET(FHardwareVertex,SX)       },
		{ 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, (uint32_t)STRUCT_OFFSET(FHardwareVertex,U0)       },
		{ 2, 0, VK_FORMAT_B8G8R8A8_UNORM,      (uint32_t)STRUCT_OFFSET(FHardwareVertex,Diffuse)  },
		{ 3, 0, VK_FORMAT_B8G8R8A8_UNORM,      (uint32_t)STRUCT_OFFSET(FHardwareVertex,Specular) },
		{ 4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, (uint32_t)STRUCT_OFFSET(FHardwareVertex,Shares)   },
		{ 5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, (uint32_t)STRUCT_OFFSET(FHardwareVertex,Short)    },
		{ 6, 0, VK_FORMAT_B8G8R8A8_UNORM,      (uint32_t)STRUCT_OFFSET(FHardwareVertex,Over)     },
	};
	VkPipelineVertexInputStateCreateInfo VertexInput = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	VertexInput.vertexBindingDescriptionCount	= 1;
	VertexInput.pVertexBindingDescriptions		= &VertexBinding;
	VertexInput.vertexAttributeDescriptionCount	= ARRAY_COUNT(Attributes);
	VertexInput.pVertexAttributeDescriptions	= Attributes;

	VkPipelineInputAssemblyStateCreateInfo InputAssembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	InputAssembly.topology = Lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	VkPipelineViewportStateCreateInfo ViewportState = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	ViewportState.viewportCount	= 1;
	ViewportState.scissorCount	= 1;

	VkPipelineRasterizationStateCreateInfo Raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	Raster.polygonMode	= VK_POLYGON_MODE_FILL;
	Raster.cullMode		= VK_CULL_MODE_NONE;
	Raster.frontFace	= VK_FRONT_FACE_COUNTER_CLOCKWISE;
	Raster.lineWidth	= 1.f;

	VkPipelineMultisampleStateCreateInfo Multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	Multisample.rasterizationSamples = Samples;
	Multisample.alphaToCoverageEnable = (Key & PIPELINE_AlphaToCoverage) ? VK_TRUE : VK_FALSE;

	VkPipelineDepthStencilStateCreateInfo DepthStencil = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
	DepthStencil.depthTestEnable = VK_TRUE;

	VkPipelineColorBlendAttachmentState BlendAttachment = {};
	BlendAttachment.blendEnable			= Blend;
	BlendAttachment.srcColorBlendFactor	= Src;
	BlendAttachment.dstColorBlendFactor	= Dest;
	BlendAttachment.colorBlendOp		= VK_BLEND_OP_ADD;
	BlendAttachment.srcAlphaBlendFactor	= Src;
	BlendAttachment.dstAlphaBlendFactor	= Dest;
	BlendAttachment.alphaBlendOp		= VK_BLEND_OP_ADD;
	BlendAttachment.colorWriteMask		= VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo BlendState = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	BlendState.attachmentCount	= 1;
	BlendState.pAttachments		= &BlendAttachment;

	VkDynamicState DynamicStates[] =
	{
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR,
		VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
		VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
		VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
		VK_DYNAMIC_STATE_DEPTH_BIAS,
	};
	VkPipelineDynamicStateCreateInfo Dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	Dynamic.dynamicStateCount	= ARRAY_COUNT(DynamicStates);
	Dynamic.pDynamicStates		= DynamicStates;

	VkFormat ColorFormat = FRAME_FORMAT;
	VkPipelineRenderingCreateInfo Rendering = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	Rendering.colorAttachmentCount		= 1;
	Rendering.pColorAttachmentFormats	= &ColorFormat;
	Rendering.depthAttachmentFormat		= DepthFormat;

	VkGraphicsPipelineCreateInfo Info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	Info.pNext					= &Rendering;
	Info.stageCount				= 2;
	Info.pStages				= ShaderStages;
	Info.pVertexInputState		= &VertexInput;
	Info.pInputAssemblyState	= &InputAssembly;
	Info.pViewportState			= &ViewportState;
	Info.pRasterizationState	= &Raster;
	Info.pMultisampleState		= &Multisample;
	Info.pDepthStencilState		= &DepthStencil;
	Info.pColorBlendState		= &BlendState;
	Info.pDynamicState			= &Dynamic;
	Info.layout					= SceneLayout;
	VkPipeline Pipeline = VK_NULL_HANDLE;
	if( !Check( vkCreateGraphicsPipelines(Device, PipelineCache, 1, &Info, NULL, &Pipeline), TEXT("vkCreateGraphicsPipelines") ) )
		appErrorf( TEXT("Vulkan: can't make a pipeline") );
	ScenePipelines.Set( Key, Pipeline );
	if( !(Key & PIPELINE_TracedEach) )
		NotePipeline( Key );
	return Pipeline;
	unguard;
}

//
// Makes the pipeline that puts the frame on the swapchain's images.
//
void UVulkanRenderDevice::CreatePresentPipeline()
{
	guard(UVulkanRenderDevice::CreatePresentPipeline);
	if( PresentPipeline )
		vkDestroyPipeline( Device, PresentPipeline, NULL );

	VkPipelineShaderStageCreateInfo ShaderStages[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
	ShaderStages[0].stage		= VK_SHADER_STAGE_VERTEX_BIT;
	ShaderStages[0].module	= PresentVert;
	ShaderStages[0].pName		= "main";
	ShaderStages[1].stage		= VK_SHADER_STAGE_FRAGMENT_BIT;
	ShaderStages[1].module	= PresentFrag;
	ShaderStages[1].pName		= "main";
	VkPipelineVertexInputStateCreateInfo VertexInput = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	VkPipelineInputAssemblyStateCreateInfo InputAssembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	InputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo ViewportState = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	ViewportState.viewportCount	= 1;
	ViewportState.scissorCount	= 1;
	VkPipelineRasterizationStateCreateInfo Raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	Raster.polygonMode	= VK_POLYGON_MODE_FILL;
	Raster.cullMode		= VK_CULL_MODE_NONE;
	Raster.lineWidth	= 1.f;
	VkPipelineMultisampleStateCreateInfo Multisample = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	Multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
	VkPipelineColorBlendAttachmentState BlendAttachment = {};
	BlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo BlendState = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	BlendState.attachmentCount	= 1;
	BlendState.pAttachments		= &BlendAttachment;
	VkDynamicState DynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo Dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	Dynamic.dynamicStateCount	= ARRAY_COUNT(DynamicStates);
	Dynamic.pDynamicStates		= DynamicStates;
	VkPipelineRenderingCreateInfo Rendering = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	Rendering.colorAttachmentCount		= 1;
	Rendering.pColorAttachmentFormats	= &SwapchainFormat;
	VkGraphicsPipelineCreateInfo Info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	Info.pNext					= &Rendering;
	Info.stageCount				= 2;
	Info.pStages				= ShaderStages;
	Info.pVertexInputState		= &VertexInput;
	Info.pInputAssemblyState	= &InputAssembly;
	Info.pViewportState			= &ViewportState;
	Info.pRasterizationState	= &Raster;
	Info.pMultisampleState		= &Multisample;
	Info.pColorBlendState		= &BlendState;
	Info.pDynamicState			= &Dynamic;
	Info.layout					= PresentLayout;
	if( !Check( vkCreateGraphicsPipelines(Device, PipelineCache, 1, &Info, NULL, &PresentPipeline), TEXT("vkCreateGraphicsPipelines") ) )
		appErrorf( TEXT("Vulkan: can't make the pipeline that shows the frame") );
	PresentPipelineFormat = SwapchainFormat;
	unguard;
}

//
// A descriptor set with one texture, from a pool with room.
//
VkDescriptorSet UVulkanRenderDevice::AllocateSet( VkImageView View, VkSampler Sampler, VkDescriptorPool& Pool )
{
	guard(UVulkanRenderDevice::AllocateSet);
	VkDescriptorSet Set = VK_NULL_HANDLE;
	VkDescriptorSetAllocateInfo Info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	Info.descriptorSetCount	= 1;
	Info.pSetLayouts		= &TextureSetLayout;
	for( INT i=DescriptorPools.Num()-1; i>=0 && !Set; i-- )
	{
		Info.descriptorPool = DescriptorPools(i);
		if( vkAllocateDescriptorSets(Device, &Info, &Set)!=VK_SUCCESS )
			Set = VK_NULL_HANDLE;
		else
			Pool = DescriptorPools(i);
	}
	if( !Set )
	{
		VkDescriptorPoolSize Size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SETS_PER_POOL };
		VkDescriptorPoolCreateInfo PoolInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
		PoolInfo.flags			= VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
		PoolInfo.maxSets		= SETS_PER_POOL;
		PoolInfo.poolSizeCount	= 1;
		PoolInfo.pPoolSizes		= &Size;
		VkDescriptorPool NewPool = VK_NULL_HANDLE;
		if( !Check( vkCreateDescriptorPool(Device, &PoolInfo, NULL, &NewPool), TEXT("vkCreateDescriptorPool") ) )
			appErrorf( TEXT("Vulkan: out of descriptor pools") );
		DescriptorPools.AddItem( NewPool );
		Info.descriptorPool = NewPool;
		if( !Check( vkAllocateDescriptorSets(Device, &Info, &Set), TEXT("vkAllocateDescriptorSets") ) )
			appErrorf( TEXT("Vulkan: out of descriptor sets") );
		Pool = NewPool;
	}
	VkDescriptorImageInfo ImageInfo = { Sampler, View, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	VkWriteDescriptorSet Write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	Write.dstSet			= Set;
	Write.descriptorCount	= 1;
	Write.descriptorType	= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	Write.pImageInfo		= &ImageInfo;
	vkUpdateDescriptorSets( Device, 1, &Write, 0, NULL );
	return Set;
	unguard;
}

/*-----------------------------------------------------------------------------
	A frame's memory.
-----------------------------------------------------------------------------*/

//
// Room for Size bytes the CPU writes and the device reads during the frame
// being recorded. Returns where to write them; Buffer and Offset are where
// the device finds them.
//
BYTE* UVulkanRenderDevice::AllocateStream( DWORD Size, DWORD Alignment, VkBuffer& Buffer, DWORD& Offset )
{
	guard(UVulkanRenderDevice::AllocateStream);
	for( ; StreamChunk<Stream.Num(); StreamChunk++ )
	{
		FVulkanStreamChunk& Chunk = Stream(StreamChunk);
		DWORD Start = Align( Chunk.Used, Alignment );
		if( Start+Size<=Chunk.Size )
		{
			Chunk.Used	= Start + Size;
			Buffer		= Chunk.Buffer;
			Offset		= Start;
			return Chunk.Data + Start;
		}
	}

	// Another chunk.
	FVulkanStreamChunk Chunk;
	appMemzero( &Chunk, sizeof(Chunk) );
	Chunk.Size = Max<DWORD>( STREAM_CHUNK_SIZE, Align(Size,STREAM_CHUNK_SIZE) );
	VkBufferCreateInfo Info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	Info.size	= Chunk.Size;
	Info.usage	= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	if( RayTracing )
		Info.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT|VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
	VmaAllocationCreateInfo AllocInfo = {};

	// Written in order and never read back. With ray tracing the shaders
	// read the frame's records, lights and tables from it at every pixel:
	// VMA puts it in the card's own memory where the CPU can write that,
	// and the log says which it got (PLAN.md M93).
	AllocInfo.usage			= VMA_MEMORY_USAGE_AUTO;
	AllocInfo.flags			= VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT|VMA_ALLOCATION_CREATE_MAPPED_BIT;
	AllocInfo.requiredFlags	= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VmaAllocationInfo Result;
	if( !Check( vmaCreateBuffer(Allocator, &Info, &AllocInfo, &Chunk.Buffer, &Chunk.Allocation, &Result), TEXT("vmaCreateBuffer") ) )
		appErrorf( TEXT("Vulkan: out of memory for a frame") );
	VkMemoryPropertyFlags Memory = 0;
	vmaGetAllocationMemoryProperties( Allocator, Chunk.Allocation, &Memory );
	if( RayTracing && StreamMemory!=(DWORD)Memory+1 )
	{
		StreamMemory = (DWORD)Memory + 1;
		debugf( NAME_Init, TEXT("Vulkan: the frame's memory is %s (memory type %i)"),
			(Memory & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ? TEXT("the graphics card's") : TEXT("the system's"), (INT)Result.memoryType );
	}
	Chunk.Data	= (BYTE*)Result.pMappedData;
	Chunk.Used	= Size;
	if( RayTracing )
	{
		// Acceleration structures are built from it by its address, and the
		// shaders that trace find their records in it by theirs.
		VkBufferDeviceAddressInfo AddressInfo = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
		AddressInfo.buffer	= Chunk.Buffer;
		Chunk.Address		= vkGetBufferDeviceAddress( Device, &AddressInfo );
	}
	Buffer		= Chunk.Buffer;
	Offset		= 0;
	StreamChunk	= Stream.Num();
	Stream.AddItem( Chunk );
	return Chunk.Data;
	unguard;
}

//
// The frame in flight is done with its memory.
//
void UVulkanRenderDevice::FreeStream()
{
	for( INT i=0; i<FlightStream.Num(); i++ )
		FlightStream(i).Used = 0;
}

/*-----------------------------------------------------------------------------
	Textures.
-----------------------------------------------------------------------------*/

//
// Makes a texture's image; its contents come with an upload.
//
FHardwareTexture* UVulkanRenderDevice::CreateTexture( QWORD CacheID, UBOOL BC1, INT USize, INT VSize, INT Levels )
{
	guard(UVulkanRenderDevice::CreateTexture);
	FVulkanTexture* Tex = new FVulkanTexture;
	appMemzero( Tex, sizeof(*Tex) );
	Tex->CacheID	= CacheID;
	Tex->BC1		= BC1;
	Tex->USize		= USize;
	Tex->VSize		= VSize;
	Tex->Levels		= Levels;
	VkFormat Format	= BC1 ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK : VK_FORMAT_B8G8R8A8_UNORM;

	VkImageCreateInfo Info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	Info.imageType		= VK_IMAGE_TYPE_2D;
	Info.format			= Format;
	Info.extent			= { (DWORD)USize, (DWORD)VSize, 1 };
	Info.mipLevels		= Levels;
	Info.arrayLayers	= 1;
	Info.samples		= VK_SAMPLE_COUNT_1_BIT;
	Info.tiling			= VK_IMAGE_TILING_OPTIMAL;
	Info.usage			= VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	VmaAllocationCreateInfo AllocInfo = {};
	AllocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
	if( !Check( vmaCreateImage(Allocator, &Info, &AllocInfo, &Tex->Image, &Tex->Allocation, NULL), TEXT("vmaCreateImage") ) )
		appErrorf( TEXT("Vulkan: out of memory for a %ix%i texture"), USize, VSize );
	VkImageViewCreateInfo ViewInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	ViewInfo.image		= Tex->Image;
	ViewInfo.viewType	= VK_IMAGE_VIEW_TYPE_2D;
	ViewInfo.format		= Format;
	ViewInfo.subresourceRange.aspectMask	= VK_IMAGE_ASPECT_COLOR_BIT;
	ViewInfo.subresourceRange.levelCount	= Levels;
	ViewInfo.subresourceRange.layerCount	= 1;
	Check( vkCreateImageView(Device, &ViewInfo, NULL, &Tex->View), TEXT("vkCreateImageView") );
	return Tex;
	unguard;
}

//
// Starts recording the uploads that come before the next frame's drawing,
// if they haven't started.
//
void UVulkanRenderDevice::BeginUploads()
{
	if( !Uploading )
	{
		VkCommandBufferBeginInfo Begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
		Begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkBeginCommandBuffer( UploadCommands, &Begin );
		Uploading = 1;
		if( TimeQueries )
		{
			vkCmdResetQueryPool( UploadCommands, TimeQueries, 2, 1 );
			vkCmdWriteTimestamp( UploadCommands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, TimeQueries, 2 );
		}
	}
}

//
// Gets a texture ready to have its levels written.
//
void UVulkanRenderDevice::StartUpload( FHardwareTexture* InTex )
{
	FVulkanTexture* Tex = (FVulkanTexture*)InTex;
	BeginUploads();
	Barrier
	(
		UploadCommands, Tex->Image, VK_IMAGE_ASPECT_COLOR_BIT,
		Tex->Ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_NONE,
		VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		Tex->Levels
	);
}

//
// Copies a level of a texture from the frame's memory. Returns where to put
// it, row after row; it must be there before the frame is submitted.
//
BYTE* UVulkanRenderDevice::UploadLevel( FHardwareTexture* InTex, INT Level, INT RowSize, INT Rows, INT& Pitch )
{
	guard(UVulkanRenderDevice::UploadLevel);
	FVulkanTexture* Tex = (FVulkanTexture*)InTex;
	VkBuffer Buffer;
	DWORD Offset;
	Pitch = RowSize;
	BYTE* Data = AllocateStream( RowSize * Rows, 16, Buffer, Offset );
	VkBufferImageCopy Copy = {};
	Copy.bufferOffset					= Offset;
	Copy.imageSubresource.aspectMask	= VK_IMAGE_ASPECT_COLOR_BIT;
	Copy.imageSubresource.mipLevel		= Level;
	Copy.imageSubresource.layerCount	= 1;
	Copy.imageExtent					= { (DWORD)Max(Tex->USize>>Level,1), (DWORD)Max(Tex->VSize>>Level,1), 1 };
	vkCmdCopyBufferToImage( UploadCommands, Buffer, Tex->Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &Copy );
	StatUploads++;
	return Data;
	unguard;
}

//
// A texture's levels are written: it can be sampled.
//
void UVulkanRenderDevice::FinishUpload( FHardwareTexture* InTex )
{
	FVulkanTexture* Tex = (FVulkanTexture*)InTex;
	Barrier
	(
		UploadCommands, Tex->Image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
		Tex->Levels
	);
	Tex->Ready = 1;
}

//
// The texture with one of the samplers, as a descriptor set.
//
VkDescriptorSet UVulkanRenderDevice::GetTextureSet( FVulkanTexture* Tex, INT Sampler )
{
	if( !Tex->Sets[Sampler] )
		Tex->Sets[Sampler] = AllocateSet( Tex->View, Samplers[Sampler], Tex->SetPools[Sampler] );
	return Tex->Sets[Sampler];
}

//
// Lets go of a texture. (No frame in flight may use it.)
//
void UVulkanRenderDevice::DestroyTexture( FHardwareTexture* InTex )
{
	FVulkanTexture* Tex = (FVulkanTexture*)InTex;
	for( INT i=0; i<SAMPLER_MAX; i++ )
		if( Tex->Sets[i] )
			vkFreeDescriptorSets( Device, Tex->SetPools[i], 1, &Tex->Sets[i] );
	vkDestroyImageView( Device, Tex->View, NULL );
	vmaDestroyImage( Allocator, Tex->Image, Tex->Allocation );
	delete Tex;
}

/*-----------------------------------------------------------------------------
	A frame.
-----------------------------------------------------------------------------*/

//
// Starts drawing a frame: the depth cleared, and the color too if asked.
//
void UVulkanRenderDevice::BeginFrame( FPlane ScreenClear )
{
	guard(UVulkanRenderDevice::BeginFrame);

	// The device may still be drawing the last frame while this one is
	// recorded, in the other set of commands and memory: EndFrame waits for
	// it. (PLAN.md M93; RTOPT ONEFRAME waits here, as it was.)
	if( TraceOneFrame )
		WaitForFrame();
	if( !ColorImage || FrameX!=Viewport->SizeX || FrameY!=Viewport->SizeY )
	{
		WaitIdle();
		DestroyFrameImages();
		CreateFrameImages();
	}

	VkCommandBufferBeginInfo Begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	Begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer( DrawCommands, &Begin );
	if( TimeQueries )
	{
		vkCmdResetQueryPool( DrawCommands, TimeQueries, 0, 2 );
		vkCmdWriteTimestamp( DrawCommands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, TimeQueries, 0 );
	}
	UBOOL Clear = (LockFlags & LOCKR_ClearScreen) || !ColorReady;
	Barrier
	(
		DrawCommands, ColorImage, VK_IMAGE_ASPECT_COLOR_BIT,
		Clear || SampledImage ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_NONE,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
	);

	// With multisampling, the samples are drawn on, kept from frame to
	// frame as the color is without it, and resolved into the color at the
	// frame's end.
	if( SampledImage )
		Barrier
		(
			DrawCommands, SampledImage, VK_IMAGE_ASPECT_COLOR_BIT,
			Clear ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
		);
	Barrier
	(
		DrawCommands, DepthImage, VK_IMAGE_ASPECT_DEPTH_BIT,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_NONE,
		VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
	);
	ColorReady = 0;

	// The color is cleared as Direct3D cleared it, to the color's bytes.
	FColor ClearColor( ScreenClear );
	VkRenderingAttachmentInfo ColorAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	ColorAttachment.imageView	= SampledImage ? SampledView : ColorView;
	ColorAttachment.imageLayout	= VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	if( SampledImage )
	{
		ColorAttachment.resolveMode			= VK_RESOLVE_MODE_AVERAGE_BIT;
		ColorAttachment.resolveImageView	= ColorView;
		ColorAttachment.resolveImageLayout	= VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	}
	ColorAttachment.loadOp		= Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
	ColorAttachment.storeOp		= VK_ATTACHMENT_STORE_OP_STORE;
	ColorAttachment.clearValue.color.float32[0] = ClearColor.R / 255.f;
	ColorAttachment.clearValue.color.float32[1] = ClearColor.G / 255.f;
	ColorAttachment.clearValue.color.float32[2] = ClearColor.B / 255.f;
	ColorAttachment.clearValue.color.float32[3] = 0.f;
	VkRenderingAttachmentInfo DepthAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	DepthAttachment.imageView	= DepthView;
	DepthAttachment.imageLayout	= VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
	DepthAttachment.loadOp		= VK_ATTACHMENT_LOAD_OP_CLEAR;
	DepthAttachment.storeOp		= VK_ATTACHMENT_STORE_OP_DONT_CARE;
	DepthAttachment.clearValue.depthStencil.depth = 1.f;
	VkRenderingInfo Rendering = { VK_STRUCTURE_TYPE_RENDERING_INFO };
	Rendering.renderArea.extent		= { (DWORD)FrameX, (DWORD)FrameY };
	Rendering.layerCount			= 1;
	Rendering.colorAttachmentCount	= 1;
	Rendering.pColorAttachments		= &ColorAttachment;
	Rendering.pDepthAttachment		= &DepthAttachment;
	vkCmdBeginRendering( DrawCommands, &Rendering );

	// Direct3D 7's pixel centers are on whole coordinates, Vulkan's on
	// halves: the viewport is half a pixel over, as the reference device's.
	VkViewport View = { 0.5f, 0.5f, (FLOAT)FrameX, (FLOAT)FrameY, 0.f, 1.f };
	VkRect2D Scissor = { { 0, 0 }, { (DWORD)FrameX, (DWORD)FrameY } };
	vkCmdSetViewport( DrawCommands, 0, 1, &View );
	vkCmdSetScissor( DrawCommands, 0, 1, &Scissor );
	BoundPipeline	= VK_NULL_HANDLE;

	// No draw has traced shadows yet.
	TraceDrawsStarted	= 0;
	TraceSetBound		= 0;
	TraceLights			= NULL;
	TraceLightsAddress	= 0;
	TraceFrameRecord	= NULL;
	TraceFrameAddress	= 0;
	TraceSurfaceRecords.Empty( TraceSurfaceRecords.Num() );
	TraceSurfaceAddresses.Empty( TraceSurfaceAddresses.Num() );
	TraceSurfaceTraced.Empty( TraceSurfaceTraced.Num() );
	Draws.Empty( Draws.Num() );
	unguard;
}

//
// Finishes the frame, and shows it on the window if Blit.
//
void UVulkanRenderDevice::EndFrame( UBOOL Blit )
{
	guard(UVulkanRenderDevice::EndFrame);
	IssueDraws();
	vkCmdEndRendering( DrawCommands );

	// The frame is recorded but for showing it. The one before must be done
	// before this one is submitted: there is one fence and one clock, and
	// the set this one leaves free is the next one's.
	WaitForFrame();

	// An image of the swapchain to show it on, unless the window is
	// minimized.
	uint32_t ImageIndex = NO_IMAGE;
	if( Blit )
	{
		if( SwapchainStale || !Swapchain )
		{
			vkDeviceWaitIdle( Device );
			CreateSwapchain();
		}
		if( Swapchain )
		{
			VkResult Result = vkAcquireNextImageKHR( Device, Swapchain, UINT64_MAX, AcquireSemaphore, VK_NULL_HANDLE, &ImageIndex );
			if( Result==VK_SUBOPTIMAL_KHR )
				SwapchainStale = 1;
			else if( Result!=VK_SUCCESS )
			{
				if( Result==VK_ERROR_OUT_OF_DATE_KHR )
					SwapchainStale = 1;
				else
					Check( Result, TEXT("vkAcquireNextImageKHR") );
				ImageIndex = NO_IMAGE;
			}
		}
	}

	// The frame is kept, for sampling and reading.
	Barrier
	(
		DrawCommands, ColorImage, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT|VK_ACCESS_2_TRANSFER_READ_BIT
	);
	ColorReady = 1;

	// On the window: scaled to fit, keeping its shape, black around it,
	// with the brightness.
	if( ImageIndex!=NO_IMAGE )
	{
		VkImage Image = SwapchainImages(ImageIndex);
		Barrier
		(
			DrawCommands, Image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_NONE,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
		);
		VkRenderingAttachmentInfo Attachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
		Attachment.imageView	= SwapchainViews(ImageIndex);
		Attachment.imageLayout	= VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		Attachment.loadOp		= VK_ATTACHMENT_LOAD_OP_CLEAR;
		Attachment.storeOp		= VK_ATTACHMENT_STORE_OP_STORE;
		VkRenderingInfo Rendering = { VK_STRUCTURE_TYPE_RENDERING_INFO };
		Rendering.renderArea.extent		= SwapchainExtent;
		Rendering.layerCount			= 1;
		Rendering.colorAttachmentCount	= 1;
		Rendering.pColorAttachments		= &Attachment;
		vkCmdBeginRendering( DrawCommands, &Rendering );
		FLOAT Scale = Min( SwapchainExtent.width / (FLOAT)FrameX, SwapchainExtent.height / (FLOAT)FrameY );
		FLOAT W = FrameX * Scale, H = FrameY * Scale;
		VkViewport View = { (FLOAT)appFloor((SwapchainExtent.width-W)/2), (FLOAT)appFloor((SwapchainExtent.height-H)/2), W, H, 0.f, 1.f };
		VkRect2D Scissor = { { 0, 0 }, SwapchainExtent };
		vkCmdSetViewport( DrawCommands, 0, 1, &View );
		vkCmdSetScissor( DrawCommands, 0, 1, &Scissor );
		vkCmdBindPipeline( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, PresentPipeline );
		vkCmdBindDescriptorSets( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, PresentLayout, 0, 1, &PresentSet, 0, NULL );
		FLOAT InvGamma = 1.f / Gamma;
		vkCmdPushConstants( DrawCommands, PresentLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(InvGamma), &InvGamma );
		vkCmdDraw( DrawCommands, 3, 1, 0, 0 );
		vkCmdEndRendering( DrawCommands );
		Barrier
		(
			DrawCommands, Image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
			VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
			VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE
		);
	}
	if( TimeQueries )
		vkCmdWriteTimestamp( DrawCommands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, TimeQueries, 1 );
	vkEndCommandBuffer( DrawCommands );

	// The uploads, then the drawing.
	VkCommandBufferSubmitInfo Commands[2];
	INT NumCommands = 0;
	TimedUploads = Uploading;
	if( Uploading )
	{
		vkEndCommandBuffer( UploadCommands );
		Commands[NumCommands] = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
		Commands[NumCommands++].commandBuffer = UploadCommands;
		Uploading = 0;
	}
	Commands[NumCommands] = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	Commands[NumCommands++].commandBuffer = DrawCommands;
	VkSemaphoreSubmitInfo Wait = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	Wait.semaphore	= AcquireSemaphore;
	Wait.stageMask	= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkSemaphoreSubmitInfo Signal = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	Signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	VkSubmitInfo2 Submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	Submit.commandBufferInfoCount	= NumCommands;
	Submit.pCommandBufferInfos		= Commands;
	if( ImageIndex!=NO_IMAGE )
	{
		Signal.semaphore						= PresentSemaphores(ImageIndex);
		Submit.waitSemaphoreInfoCount			= 1;
		Submit.pWaitSemaphoreInfos				= &Wait;
		Submit.signalSemaphoreInfoCount			= 1;
		Submit.pSignalSemaphoreInfos			= &Signal;
	}
	VkResult Result = vkQueueSubmit2( Queue, 1, &Submit, FrameFence );
	if( Result!=VK_SUCCESS )
		appErrorf( TEXT("Vulkan: the frame failed (%i)"), (INT)Result );
	FrameSubmitted			= 1;
	RetiredAtSubmit			= RetiredTextures.Num();
	RetiredAtSubmitAccels	= RetiredAccels.Num();

	// The sets change places: the next frame is recorded in the one the
	// frame before this one had.
	Exchange( CommandPool, FlightCommandPool );
	Exchange( DrawCommands, FlightDrawCommands );
	Exchange( UploadCommands, FlightUploadCommands );
	ExchangeArray( Stream, FlightStream );
	StreamChunk = 0;

	// Shown.
	if( ImageIndex!=NO_IMAGE )
	{
		VkPresentInfoKHR Present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
		Present.waitSemaphoreCount	= 1;
		Present.pWaitSemaphores		= &PresentSemaphores(ImageIndex);
		Present.swapchainCount		= 1;
		Present.pSwapchains			= &Swapchain;
		Present.pImageIndices		= &ImageIndex;
		Result = vkQueuePresentKHR( Queue, &Present );
		if( Result==VK_SUBOPTIMAL_KHR || Result==VK_ERROR_OUT_OF_DATE_KHR )
			SwapchainStale = 1;
		else
			Check( Result, TEXT("vkQueuePresentKHR") );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
