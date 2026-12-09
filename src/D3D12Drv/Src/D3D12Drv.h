/*=============================================================================
	D3D12Drv.h: the Direct3D 12 render device, on Windows (PLAN.md M77).

	It draws what the Direct3D 7 device drew (HardwareDrv.h), as VulkanDrv
	does, with Direct3D 12 at feature level 11.0 and a flip-model swapchain
	on the SDL window. Direct3D 12 has no dynamic depth states, so a
	pipeline state is made for each blending, depth test, depth write and
	depth bias the game draws with. One frame is in flight.
=============================================================================*/

#ifndef _INC_D3D12DRV
#define _INC_D3D12DRV

// Windows' headers first (D3D12Lib.h).
#include "D3D12Lib.h"
#include "HardwareDrv.h"

// The swapchain's buffers.
#define D3D12_BACK_BUFFERS	3

/*-----------------------------------------------------------------------------
	Direct3D 12's parts.
-----------------------------------------------------------------------------*/

//
// Memory the CPU writes for one frame: vertices, indices, and texture data
// on its way to textures. It is used again once the frame is done.
//
struct FD3D12StreamChunk
{
	ID3D12Resource*	Buffer;
	BYTE*			Data;
	DWORD			Size;
	DWORD			Used;
};

//
// Memory textures are placed in, one after another. It goes when the last
// of them does, as they all do when the cache is flushed.
//
struct FD3D12TextureHeap
{
	ID3D12Heap*		Heap;
	UINT64			Size;
	UINT64			Used;
	INT				Textures;	// How many are in it.
};

//
// A texture, with its shader resource view in the device's heap.
//
struct FD3D12Texture : public FHardwareTexture
{
	ID3D12Resource*			Resource;
	FD3D12TextureHeap*		Heap;		// Where it is, or NULL for memory of its own.
	INT						Srv;
	D3D12_RESOURCE_STATES	State;
};

/*-----------------------------------------------------------------------------
	UD3D12RenderDevice.
-----------------------------------------------------------------------------*/

class UD3D12RenderDevice : public UHardwareRenderDevice
{
	DECLARE_CLASS(UD3D12RenderDevice,UHardwareRenderDevice,CLASS_Config,D3D12Drv)

	// Direct3D 12, from the system's DLLs, loaded when the device starts:
	// without them, the game still runs on Vulkan.
	HMODULE					D3D12Library;
	HMODULE					DxgiLibrary;
	PFN_D3D12_SERIALIZE_ROOT_SIGNATURE SerializeRootSignature;
	HWND					WindowHandle;
	IDXGIFactory4*			Factory;
	ID3D12Device*			Device;
	ID3D12CommandQueue*		Queue;
	ID3D12Fence*			Fence;
	HANDLE					FenceEvent;
	UINT64					FenceValue;			// The last one the queue was told to signal.
	UBOOL					SupportsTearing;	// Frames can be shown without waiting for the refresh.
	UINT					Samples;			// MultiSamples, as far as the device goes.
	UINT					MaxAnisotropy;		// Anisotropy, as far as the device goes, or 0 for none.
	UINT					RtvSize, DsvSize, SrvSize, SamplerSize;

	// The window's swapchain.
	IDXGISwapChain3*		Swapchain;
	INT						SwapchainX, SwapchainY;
	ID3D12Resource*			BackBuffers[D3D12_BACK_BUFFERS];

	// The frame, drawn here first.
	ID3D12Resource*			ColorImage;
	ID3D12Resource*			SampledImage;		// With multisampling, the frame's samples, resolved into the color image.
	ID3D12Resource*			DepthImage;
	ID3D12DescriptorHeap*	RtvHeap;			// The back buffers', then the color's, then the samples'.
	ID3D12DescriptorHeap*	DsvHeap;

	// Commands and their synchronization.
	ID3D12CommandAllocator*		DrawAllocator;
	ID3D12CommandAllocator*		UploadAllocator;
	ID3D12CommandAllocator*		OneTimeAllocator;
	ID3D12GraphicsCommandList*	DrawCommands;
	ID3D12GraphicsCommandList*	UploadCommands;	// Texture uploads, run before the frame's drawing.
	ID3D12GraphicsCommandList*	OneTimeCommands;
	UBOOL					FrameSubmitted;		// FenceValue is still to be waited for.

	// Memory for one frame.
	TArray<FD3D12StreamChunk> Stream;
	INT						StreamChunk;

	// Memory for textures.
	TArray<FD3D12TextureHeap*> TextureHeaps;

	// Descriptors the shaders see: the textures' and the frame's views, and
	// the samplers.
	ID3D12DescriptorHeap*	SrvHeap;
	TArray<INT>				FreeSrvs;
	INT						NextSrv;
	INT						ColorSrv;
	ID3D12DescriptorHeap*	SamplerHeap;

	// Pipelines.
	ID3D12RootSignature*	SceneSignature;
	ID3D12RootSignature*	PresentSignature;
	TMap<DWORD,ID3D12PipelineState*> ScenePipelines;
	ID3D12PipelineLibrary*	PipelineLibrary;	// Kept in System/D3D12Drv.cache, where the driver has one (PLAN.md M88).
	TArray<BYTE>			PipelineBlob;		// What it was made from, which it reads from as long as it lives.
	TArray<BYTE>			PipelineIdentity;	// The adapter's, which the file must have been made with.
	ID3D12PipelineState*	PresentPipeline;
	ID3D12PipelineState*	BoundPipeline;

	// Constructors.
	UD3D12RenderDevice();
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

	// Direct3D 12 (D3D12Device.cpp).
	UBOOL CreateDevice();
	UBOOL CreateRootSignatures();
	UBOOL UpdateSwapchain();
	void DestroySwapchain();
	void CreateFrameImages();
	void DestroyFrameImages();
	ID3D12PipelineState* GetScenePipeline( DWORD Key );
	void LoadPipelines();
	void SavePipelines();
	ID3D12Resource* CreateBuffer( D3D12_HEAP_TYPE Heap, UINT64 Size, D3D12_RESOURCE_STATES State );
	INT AllocateSrv();
	D3D12_CPU_DESCRIPTOR_HANDLE CpuHandle( ID3D12DescriptorHeap* Heap, UINT Size, INT Slot );
	D3D12_GPU_DESCRIPTOR_HANDLE GpuHandle( ID3D12DescriptorHeap* Heap, UINT Size, INT Slot );
	void Transition( ID3D12GraphicsCommandList* Commands, ID3D12Resource* Resource, D3D12_RESOURCE_STATES Before, D3D12_RESOURCE_STATES After );
	void Signal();
	void WaitForFrame();
	void BeginUploads();
	BYTE* AllocateStream( DWORD Size, DWORD Align, ID3D12Resource*& Buffer, DWORD& Offset );
	void FreeStream();
	UBOOL Check( HRESULT Result, const TCHAR* What );
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
