/*=============================================================================
	VulkanDrv.h: the Vulkan render device (PLAN.md M4, M13, M23).

	It draws what the Direct3D 7 device drew (HardwareDrv.h), with Vulkan
	1.3: dynamic rendering, synchronization2, and the depth tests, depth
	writes and depth bias as dynamic state. One frame is in flight.
=============================================================================*/

#ifndef _INC_VULKANDRV
#define _INC_VULKANDRV

// Vulkan and SDL first, so the engine's macros can't reach into them.
#include "VulkanLib.h"
#include "HardwareDrv.h"
#include <SDL3/SDL_vulkan.h>

/*-----------------------------------------------------------------------------
	Vulkan's parts.
-----------------------------------------------------------------------------*/

//
// Memory the CPU writes for one frame: vertices, indices, and texture data
// on its way to images. It is used again once the frame is done.
//
struct FVulkanStreamChunk
{
	VkBuffer		Buffer;
	VmaAllocation	Allocation;
	BYTE*			Data;
	DWORD			Size;
	DWORD			Used;
};

//
// A texture, as an image.
//
struct FVulkanTexture : public FHardwareTexture
{
	VkImage			Image;
	VmaAllocation	Allocation;
	VkImageView		View;
	VkDescriptorSet	Sets[SAMPLER_MAX];		// Made the first time each sampler is used,
	VkDescriptorPool SetPools[SAMPLER_MAX];	// from these pools.
	UBOOL			Ready;					// Its layout is for sampling.
};

/*-----------------------------------------------------------------------------
	UVulkanRenderDevice.
-----------------------------------------------------------------------------*/

class UVulkanRenderDevice : public UHardwareRenderDevice
{
	DECLARE_CLASS(UVulkanRenderDevice,UHardwareRenderDevice,CLASS_Config,VulkanDrv)

	// Vulkan.
	VkInstance			Instance;
	VkSurfaceKHR		WindowSurface;
	VkPhysicalDevice	PhysicalDevice;
	VkDevice			Device;
	VkQueue				Queue;
	DWORD				QueueFamily;
	VmaAllocator		Allocator;
	VkFormat			DepthFormat;
	VkSampleCountFlagBits Samples;		// MultiSamples, as far as the device goes.
	FLOAT				MaxAnisotropy;		// Anisotropy, as far as the device goes, or 0 for none.

	// The window's swapchain.
	VkSwapchainKHR		Swapchain;
	VkFormat			SwapchainFormat;
	VkExtent2D			SwapchainExtent;
	TArray<VkImage>		SwapchainImages;
	TArray<VkImageView>	SwapchainViews;
	TArray<VkSemaphore>	PresentSemaphores;	// One an image: its frame is drawn.

	// The frame, drawn here first.
	VkImage				ColorImage;
	VmaAllocation		ColorAllocation;
	VkImageView			ColorView;
	VkImage				DepthImage;
	VmaAllocation		DepthAllocation;
	VkImageView			DepthView;
	VkImage				SampledImage;		// With multisampling, the frame's samples, resolved into the color image.
	VmaAllocation		SampledAllocation;
	VkImageView			SampledView;

	// Commands and their synchronization.
	VkCommandPool		CommandPool;
	VkCommandBuffer		DrawCommands;
	VkCommandBuffer		UploadCommands;		// Texture uploads, submitted before the frame's drawing.
	VkCommandBuffer		OneTimeCommands;
	VkFence				FrameFence;
	VkSemaphore			AcquireSemaphore;
	UBOOL				FrameSubmitted;		// FrameFence is still to be waited for.

	// Memory for one frame.
	TArray<FVulkanStreamChunk> Stream;
	INT					StreamChunk;

	// Pipelines.
	VkDescriptorSetLayout	TextureSetLayout;
	VkPipelineLayout	SceneLayout;
	VkShaderModule		SceneVert, SceneFrag;
	TMap<DWORD,VkPipeline> ScenePipelines;
	VkPipelineLayout	PresentLayout;
	VkShaderModule		PresentVert, PresentFrag;
	VkPipeline			PresentPipeline;
	VkFormat			PresentPipelineFormat;
	VkSampler			Samplers[SAMPLER_MAX];
	VkSampler			PresentSampler;
	TArray<VkDescriptorPool> DescriptorPools;
	VkDescriptorSet		PresentSet;
	VkDescriptorPool	PresentSetPool;
	VkPipeline			BoundPipeline;

	// Constructors.
	UVulkanRenderDevice();
	void StaticConstructor();

	// UHardwareRenderDevice interface.
	const TCHAR* ApiName();
	DWORD BlitFlag();
	UBOOL StartDevice();
	void StopDevice();
	UBOOL DeviceStarted();
	void WaitIdle();
	void BeginFrame( FPlane ScreenClear );
	void EndFrame( UBOOL Blit );
	void ClearDepth();
	void ApplyState( const FHardwareDrawState& S );
	void DrawBatch( UBOOL Lines );
	UBOOL ReadFrame( TArray<DWORD>& Pixels );
	FHardwareTexture* CreateTexture( QWORD CacheID, UBOOL BC1, INT USize, INT VSize, INT Levels );
	void StartUpload( FHardwareTexture* Tex );
	BYTE* UploadLevel( FHardwareTexture* Tex, INT Level, INT RowSize, INT Rows, INT& Pitch );
	void FinishUpload( FHardwareTexture* Tex );
	void DestroyTexture( FHardwareTexture* Tex );

	// Vulkan (VulkanDevice.cpp).
	UBOOL CreateDevice();
	UBOOL CreateSwapchain();
	void DestroySwapchain();
	void CreateFrameImages();
	void DestroyFrameImages();
	VkPipeline GetScenePipeline( DWORD Key );
	void CreatePresentPipeline();
	VkShaderModule CreateShader( const uint32_t* Code, size_t Size );
	VkDescriptorSet AllocateSet( VkImageView View, VkSampler Sampler, VkDescriptorPool& Pool );
	VkDescriptorSet GetTextureSet( FVulkanTexture* Tex, INT Sampler );
	void WaitForFrame();
	void BeginUploads();
	BYTE* AllocateStream( DWORD Size, DWORD Align, VkBuffer& Buffer, DWORD& Offset );
	void FreeStream();
	void Barrier( VkCommandBuffer Commands, VkImage Image, VkImageAspectFlags Aspect, VkImageLayout OldLayout, VkImageLayout NewLayout, VkPipelineStageFlags2 SrcStage, VkAccessFlags2 SrcAccess, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess, INT Levels=1 );
	UBOOL Check( VkResult Result, const TCHAR* What );
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
