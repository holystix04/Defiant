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
	VkDeviceAddress	Address;	// The buffer's, when ray tracing builds from it.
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

//
// An acceleration structure, in a buffer of its own (PLAN.md M78).
//
struct FVulkanAccel
{
	VkAccelerationStructureKHR	Handle;
	VkBuffer					Buffer;
	VmaAllocation				Allocation;
	VkDeviceSize				Size;
	VkDeviceAddress				Address;	// What an instance refers to it by.
};

//
// A mesh's bottom level, kept from frame to frame for the same actor's
// mesh posed again (refitted), until it hasn't been drawn for a while.
//
// One of a frame's draws, or the depth cleared between two of them, kept
// until the frame's end.
//
struct FVulkanDraw
{
	UBOOL			ClearDepth;		// Not a draw: the depth is cleared.
	DWORD			PipelineKey;
	UBOOL			ZWrite;
	INT				ZFunc;
	INT				ZBias;
	VkDescriptorSet	Sets[2];
	FSceneConstants	Constants;
	VkBuffer		VertexBuffer, IndexBuffer;
	DWORD			VertexOffset, IndexOffset, NumIndices;
	INT				Surface;		// Which of the frame's light maps with shadows it draws (Trace.Surfaces), or INDEX_NONE.
};

//
struct FVulkanMeshAccel
{
	AActor*			Actor;
	INT				NumVerts, NumTris, NumMasked;
	DWORD			IndexCrc;		// Of its triangles' indices, the masked ones' too: a refit needs the same ones.
	DWORD			VertCrc;		// Of its corners, as they were when it was last built or refitted.
	FVulkanAccel	Accel;
	INT				Refits;			// Since it was last built.
	INT				LastFrame;		// The last frame it was drawn in.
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

	// Commands and their synchronization. A frame's commands and memory
	// come in two sets: one is recorded while the device draws the frame
	// before from the other (PLAN.md M93). They change places when a frame
	// is submitted, and the frame before is always done by then: the set
	// being recorded is never one the device still reads.
	VkCommandPool		CommandPool;
	VkCommandBuffer		DrawCommands;
	VkCommandBuffer		UploadCommands;		// Texture uploads and ray tracing's builds, submitted before the frame's drawing.
	VkCommandPool		FlightCommandPool;	// The other set's: the frame in flight's, until it is waited for.
	VkCommandBuffer		FlightDrawCommands;
	VkCommandBuffer		FlightUploadCommands;
	VkCommandPool		OneTimePool;		// ReadFrame's own.
	VkCommandBuffer		OneTimeCommands;
	VkFence				FrameFence;
	VkSemaphore			AcquireSemaphore;
	UBOOL				FrameSubmitted;		// FrameFence is still to be waited for.
	INT					RetiredAtSubmit;	// How many of RetiredTextures the frame in flight, or one before it, may use: those after them wait for the frame being recorded.
	TArray<FVulkanAccel> RetiredAccels;		// Acceleration structures, and buffers alone, to destroy once the frames that use them are done.
	INT					RetiredAtSubmitAccels;	// As RetiredAtSubmit, of RetiredAccels.

	// The GPU's clock, for FrameGpuMs: read when a frame's drawing begins
	// (0) and ends (1), and when its uploads begin (2), which come first.
	VkQueryPool			TimeQueries;		// Or none, if the queue has no clock.
	DOUBLE				TimeScale;			// Milliseconds a tick.
	QWORD				TimeMask;			// The bits of a reading that count.
	UBOOL				TimedUploads;		// The frame in flight had uploads.
	DWORD				StreamMemory;		// The properties of the memory the frame's last new chunk got, once logged.

	// Memory for one frame: the one being recorded, and the one in flight.
	TArray<FVulkanStreamChunk> Stream;
	INT					StreamChunk;
	TArray<FVulkanStreamChunk> FlightStream;

	// Pipelines.
	VkDescriptorSetLayout	TextureSetLayout;
	VkPipelineLayout	SceneLayout;
	VkShaderModule		SceneVert, SceneFrag;
	TMap<DWORD,VkPipeline> ScenePipelines;
	VkPipelineCache		PipelineCache;		// Kept in System/VulkanDrv.cache (PLAN.md M88).
	TArray<BYTE>		PipelineIdentity;	// The driver's, which the file must have been made with.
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

	// The frame's draws, in their order, which go into its commands only
	// at its end (IssueDraws): which shader a light map is drawn with
	// depends on what the frame's meshes turn out to be (PLAN.md M93).
	TArray<FVulkanDraw>	Draws;
	FVulkanDraw			DrawState;			// What ApplyState last set, for the draws that follow.

	// Ray tracing (VulkanTrace.cpp): the acceleration structures, built
	// from the scene HardwareDrv gathers, and what draws RTDEBUG.
	VkDeviceSize		ScratchAlignment;
	INT					TraceSerial;		// Trace.Serial the level's structures were built for.
	INT					TraceFrameCount;
	FVulkanAccel		WorldAccel;
	FVulkanAccel		WorldMaskedAccel;	// The Bsp's masked triangles, apart, since rays that test only movers and meshes test these.
	TArray<FVulkanAccel> MoverAccels;		// One each of Trace.Movers, by index.
	TArray<FVulkanMeshAccel> MeshAccels;
	FVulkanAccel		SceneAccel;			// The top level.
	INT					SceneCapacity;		// Instances it has room for.
	INT					SceneWanted;		// Instances the last frame had, or would have had.
	INT					SceneBuilt;			// Instances it was last built from, or INDEX_NONE if it hasn't been.
	DWORD				SceneBuiltCrc;		// Of those instances.
	UBOOL				SceneShortLogged;	// A frame had more instances than room, and it was logged.
	VkBuffer			ScratchBuffer;
	VmaAllocation		ScratchAllocation;
	VkDeviceSize		ScratchSize;
	VkDeviceAddress		ScratchAddress;
	VkDescriptorSetLayout TraceSetLayout;
	VkDescriptorPool	TracePool;
	VkDescriptorSet		TraceSet;
	VkPipelineLayout	TraceDebugLayout;
	VkShaderModule		TraceDebugFrag;
	VkPipeline			TraceDebugPipeline;
	VkShaderModule		SceneTraceFrag;		// The scene's fragment shader for light maps with shadows.
	VkShaderModule		SceneTraceEachFrag;	// The same with a ray query for every place that traces, for RTOPT EACHQUERY.

	// The masked textures' masks, one after another, in a buffer kept while
	// the level's masks stay the same (Trace.Serial and how many it has).
	VkBuffer			MaskBuffer;
	VmaAllocation		MaskAllocation;
	VkDeviceAddress		MaskAddress;
	TArray<DWORD>		MaskOffsets;		// Where each of Trace.Masks starts in it, in 32-bit words.
	INT					MaskSerial;

	// The frame's draws that trace shadows: whether they have started (and
	// with them, the top level they trace may no longer be made again this
	// frame), whether its set is bound, and the frame's lights, in its
	// memory, written once the frame's meshes are known.
	UBOOL				TraceDrawsStarted;
	UBOOL				TraceSetBound;
	struct FVulkanTraceLight* TraceLights;
	VkDeviceAddress		TraceLightsAddress;
	struct FVulkanTraceFrame* TraceFrameRecord;	// What the frame's records share, in its memory, written with its top level.
	TArray<void*>		TraceSurfaceRecords;	// The frame's light maps' records (FVulkanTraceSurface), in its memory, as Trace.Surfaces has them.
	TArray<QWORD>		TraceSurfaceAddresses;	// Where the shaders find each,
	TArray<DWORD>		TraceSurfaceTraced;		// and how many of its lights a ray could take light from (its Traced).
	VkDeviceAddress		TraceFrameAddress;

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
	void IssueDraws();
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
	void LoadPipelines();
	void SavePipelines();
	void CreatePresentPipeline();
	VkShaderModule CreateShader( const uint32_t* Code, size_t Size );
	VkDescriptorSet AllocateSet( VkImageView View, VkSampler Sampler, VkDescriptorPool& Pool );
	VkDescriptorSet GetTextureSet( FVulkanTexture* Tex, INT Sampler );
	void WaitForFrame();
	void BeginUploads();
	BYTE* AllocateStream( DWORD Size, DWORD Align, VkBuffer& Buffer, DWORD& Offset );
	void FreeStream();
	BYTE* AllocateTraceStream( DWORD Size, DWORD Align, VkDeviceAddress& Address );
	void Barrier( VkCommandBuffer Commands, VkImage Image, VkImageAspectFlags Aspect, VkImageLayout OldLayout, VkImageLayout NewLayout, VkPipelineStageFlags2 SrcStage, VkAccessFlags2 SrcAccess, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess, INT Levels=1 );
	UBOOL Check( VkResult Result, const TCHAR* What );

	// UHardwareRenderDevice interface: ray tracing.
	void TraceFrame();
	void ReleaseTraceLevel();
	QWORD TraceSurfaceData( const FTraceSurface& Surface );
	QWORD TraceActorData( const FTraceActorShadows& Actor );

	// Ray tracing (VulkanTrace.cpp).
	UBOOL CreateTraceSetLayout();
	UBOOL CreateTracing();
	void DestroyTracing();
	void GrowSceneAccel( INT Wanted );
	void StartTraceDraws();
	void WriteTraceLights();
	void WriteClearLights();
	void CreateAccel( VkAccelerationStructureTypeKHR Type, VkDeviceSize Size, FVulkanAccel& Accel );
	void DestroyAccel( FVulkanAccel& Accel );
	void RetireBuffer( VkBuffer Buffer, VmaAllocation Allocation );
	void ReleaseRetired( INT Count=MAXINT );
	void ReleaseMeshAccels( UBOOL All );
	void BuildTraceScene();
	void UploadTraceMasks();
	void ReleaseTraceMasks();
	void DrawTraceDebug();
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
