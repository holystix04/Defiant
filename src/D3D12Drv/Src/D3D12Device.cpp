/*=============================================================================
	D3D12Device.cpp: the Direct3D 12 side of the device: the device and its
	queue, the window's swapchain, the frame's images, the pipeline states,
	memory, textures, and getting a frame drawn and shown.
=============================================================================*/

#include "D3D12Drv.h"

// The shaders, compiled at build time by the Windows SDK's fxc
// (src/D3D12Drv/CMakeLists.txt).
#include "SceneVS.h"
#include "ScenePS.h"
#include "PresentVS.h"
#include "PresentPS.h"

// What memory for a frame comes in, at the least.
#define STREAM_CHUNK_SIZE	(4*1024*1024)

// What memory for textures comes in.
#define TEXTURE_HEAP_SIZE	(64*1024*1024)

// The shader resource views the device has room for: the textures', and
// the frame's.
#define MAX_SRVS			65536

// The frame's format: as the engine's FColor, so it is read as it is.
#define FRAME_FORMAT		DXGI_FORMAT_B8G8R8A8_UNORM

// The depth buffer's.
#define DEPTH_FORMAT		DXGI_FORMAT_D32_FLOAT

// What the RTV heap holds after the swapchain's buffers.
enum
{
	RTV_Color		= D3D12_BACK_BUFFERS,
	RTV_Sampled,
	RTV_MAX,
};

// The scene's root parameters.
enum
{
	ROOT_Constants,
	ROOT_Texture0,
	ROOT_Sampler0,
	ROOT_Texture1,
	ROOT_Sampler1,
	ROOT_MAX,
};

// An interface's IID and where to put it, for the functions that make one.
#define PPV(Pointer) __uuidof(**(&Pointer)), (void**)&(Pointer)

// Lets go of an interface, if there is one.
template<class T> inline void SafeRelease( T*& Pointer )
{
	if( Pointer )
		Pointer->Release();
	Pointer = NULL;
}

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

//
// Logs a failed call. Returns whether it worked.
//
UBOOL UD3D12RenderDevice::Check( HRESULT Result, const TCHAR* What )
{
	if( SUCCEEDED(Result) )
		return 1;
	debugf( NAME_Init, TEXT("Direct3D 12: %s failed (0x%08x)"), What, (DWORD)Result );
	return 0;
}

D3D12_CPU_DESCRIPTOR_HANDLE UD3D12RenderDevice::CpuHandle( ID3D12DescriptorHeap* Heap, UINT Size, INT Slot )
{
	D3D12_CPU_DESCRIPTOR_HANDLE Handle = Heap->GetCPUDescriptorHandleForHeapStart();
	Handle.ptr += (SIZE_T)Slot * Size;
	return Handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE UD3D12RenderDevice::GpuHandle( ID3D12DescriptorHeap* Heap, UINT Size, INT Slot )
{
	D3D12_GPU_DESCRIPTOR_HANDLE Handle = Heap->GetGPUDescriptorHandleForHeapStart();
	Handle.ptr += (UINT64)Slot * Size;
	return Handle;
}

//
// Orders a resource's use before and after a change of its state.
//
void UD3D12RenderDevice::Transition( ID3D12GraphicsCommandList* Commands, ID3D12Resource* Resource, D3D12_RESOURCE_STATES Before, D3D12_RESOURCE_STATES After )
{
	D3D12_RESOURCE_BARRIER Barrier = {};
	Barrier.Type					= D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	Barrier.Transition.pResource	= Resource;
	Barrier.Transition.Subresource	= D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	Barrier.Transition.StateBefore	= Before;
	Barrier.Transition.StateAfter	= After;
	Commands->ResourceBarrier( 1, &Barrier );
}

//
// A buffer, in memory of its own.
//
ID3D12Resource* UD3D12RenderDevice::CreateBuffer( D3D12_HEAP_TYPE HeapType, UINT64 Size, D3D12_RESOURCE_STATES State )
{
	D3D12_HEAP_PROPERTIES Heap = {};
	Heap.Type = HeapType;
	D3D12_RESOURCE_DESC Desc = {};
	Desc.Dimension			= D3D12_RESOURCE_DIMENSION_BUFFER;
	Desc.Width				= Size;
	Desc.Height				= 1;
	Desc.DepthOrArraySize	= 1;
	Desc.MipLevels			= 1;
	Desc.SampleDesc.Count	= 1;
	Desc.Layout				= D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	ID3D12Resource* Buffer = NULL;
	if( !Check( Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, PPV(Buffer)), TEXT("CreateCommittedResource") ) )
		return NULL;
	return Buffer;
}

//
// A slot for a shader resource view in the heap the shaders see.
//
INT UD3D12RenderDevice::AllocateSrv()
{
	if( FreeSrvs.Num() )
	{
		INT Srv = FreeSrvs.Last();
		FreeSrvs.Remove( FreeSrvs.Num()-1 );
		return Srv;
	}
	if( NextSrv>=MAX_SRVS )
		appErrorf( TEXT("Direct3D 12: more than %i textures"), MAX_SRVS );
	return NextSrv++;
}

/*-----------------------------------------------------------------------------
	The device.
-----------------------------------------------------------------------------*/

//
// Text from Windows, in UTF-16, as the engine's.
//
static const TCHAR* FromWide( const WCHAR* In )
{
	static TCHAR Text[256];
	char Utf8[3*ARRAY_COUNT(Text)];
	if( !WideCharToMultiByte( CP_UTF8, 0, In, -1, Utf8, sizeof(Utf8), NULL, NULL ) )
		Utf8[0] = 0;
	return appFromUtf8( Utf8, Text, ARRAY_COUNT(Text) );
}

//
// Loads Direct3D 12, picks the adapter, and makes the device and what it
// draws with. Returns 0, with the reason logged, if it can't.
//
UBOOL UD3D12RenderDevice::CreateDevice()
{
	guard(UD3D12RenderDevice::CreateDevice);

	// The window's handle.
	WindowHandle = (HWND)SDL_GetPointerProperty( SDL_GetWindowProperties(Window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL );
	if( !WindowHandle )
	{
		debugf( NAME_Init, TEXT("Direct3D 12: the window has no handle") );
		return 0;
	}

	// The system's Direct3D 12 and DXGI.
	D3D12Library = LoadLibraryA( "d3d12.dll" );
	DxgiLibrary  = LoadLibraryA( "dxgi.dll" );
	if( !D3D12Library || !DxgiLibrary )
	{
		debugf( NAME_Init, TEXT("Direct3D 12: not available on this system") );
		return 0;
	}
	typedef HRESULT (WINAPI* PFN_CREATE_DXGI_FACTORY2)( UINT, REFIID, void** );
	PFN_D3D12_CREATE_DEVICE CreateDevice12 = (PFN_D3D12_CREATE_DEVICE)(void*)GetProcAddress( D3D12Library, "D3D12CreateDevice" );
	PFN_D3D12_GET_DEBUG_INTERFACE GetDebugInterface = (PFN_D3D12_GET_DEBUG_INTERFACE)(void*)GetProcAddress( D3D12Library, "D3D12GetDebugInterface" );
	SerializeRootSignature = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)(void*)GetProcAddress( D3D12Library, "D3D12SerializeRootSignature" );
	PFN_CREATE_DXGI_FACTORY2 CreateFactory = (PFN_CREATE_DXGI_FACTORY2)(void*)GetProcAddress( DxgiLibrary, "CreateDXGIFactory2" );
	if( !CreateDevice12 || !SerializeRootSignature || !CreateFactory )
	{
		debugf( NAME_Init, TEXT("Direct3D 12: the system's DLLs lack its functions") );
		return 0;
	}

	// Direct3D's own checks, if asked for (-d3d12debug).
	UBOOL Debug = ParseParam( appCmdLine(), TEXT("d3d12debug") );
	if( Debug && GetDebugInterface )
	{
		ID3D12Debug* DebugInterface = NULL;
		if( SUCCEEDED( GetDebugInterface( PPV(DebugInterface) ) ) )
		{
			DebugInterface->EnableDebugLayer();
			DebugInterface->Release();
			debugf( NAME_Init, TEXT("Direct3D 12: debug layer on") );
		}
	}
	if( !Check( CreateFactory( Debug ? DXGI_CREATE_FACTORY_DEBUG : 0, PPV(Factory) ), TEXT("CreateDXGIFactory2") ) )
		return 0;

	// The adapter: the fastest that has feature level 11.0, as the system
	// ranks them, over the software ones.
	IDXGIFactory6* Factory6 = NULL;
	Factory->QueryInterface( PPV(Factory6) );
	for( INT Pass=0; Pass<2 && !Device; Pass++ )
	{
		for( UINT i=0; !Device; i++ )
		{
			IDXGIAdapter1* Adapter = NULL;
			HRESULT Found = Factory6
				? Factory6->EnumAdapterByGpuPreference( i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, PPV(Adapter) )
				: Factory->EnumAdapters1( i, &Adapter );
			if( Found==DXGI_ERROR_NOT_FOUND || !Adapter )
				break;
			DXGI_ADAPTER_DESC1 Desc;
			Adapter->GetDesc1( &Desc );
			UBOOL Software = (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)!=0;
			if( Software==(Pass==1) )
			{
				// Each adapter tried is logged, for when the game picks
				// another than the player expects.
				HRESULT Created = CreateDevice12( Adapter, D3D_FEATURE_LEVEL_11_0, PPV(Device) );
				if( SUCCEEDED(Created) )
				{
					// The pipeline file's identity: the adapter. Direct3D
					// checks the driver itself.
					DWORD Ids[4] = { Desc.VendorId, Desc.DeviceId, Desc.SubSysId, Desc.Revision };
					PipelineIdentity.Empty();
					PipelineIdentity.Add( sizeof(Ids) );
					appMemcpy( &PipelineIdentity(0), Ids, sizeof(Ids) );
				}
				debugf( NAME_Init, TEXT("Direct3D 12: %s%s, vendor %04x device %04x, %i MB of video memory: %s"),
					FromWide(Desc.Description), Software ? TEXT(" (software)") : TEXT(""), Desc.VendorId, Desc.DeviceId,
					(INT)(Desc.DedicatedVideoMemory>>20), SUCCEEDED(Created) ? TEXT("chosen") : TEXT("no feature level 11.0") );
			}
			Adapter->Release();
		}
	}
	SafeRelease( Factory6 );
	if( !Device )
	{
		debugf( NAME_Init, TEXT("Direct3D 12: no adapter has feature level 11.0") );
		return 0;
	}

	// Its queue, and the fence that says when a frame is done.
	D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
	QueueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	if
	(	!Check( Device->CreateCommandQueue(&QueueDesc, PPV(Queue)), TEXT("CreateCommandQueue") )
	||	!Check( Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, PPV(Fence)), TEXT("CreateFence") ) )
		return 0;
	FenceEvent = CreateEventA( NULL, FALSE, FALSE, NULL );
	FenceValue = 0;

	// Frames shown without waiting for the refresh, when VSync is off. Alt
	// and Enter are the game's, not DXGI's.
	SupportsTearing = 0;
	IDXGIFactory5* Factory5 = NULL;
	if( SUCCEEDED( Factory->QueryInterface( PPV(Factory5) ) ) )
	{
		BOOL Tearing = FALSE;
		if( SUCCEEDED( Factory5->CheckFeatureSupport( DXGI_FEATURE_PRESENT_ALLOW_TEARING, &Tearing, sizeof(Tearing) ) ) )
			SupportsTearing = Tearing!=FALSE;
		Factory5->Release();
	}
	Factory->MakeWindowAssociation( WindowHandle, DXGI_MWA_NO_ALT_ENTER );

	// Multisampling and anisotropic filtering, as far as asked and as far as
	// the device goes.
	Samples = 1;
	for( UINT Count=2; Count<=(UINT)Min(MultiSamples,32); Count*=2 )
	{
		D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS Color = { FRAME_FORMAT, Count }, Depth = { DEPTH_FORMAT, Count };
		if
		(	SUCCEEDED( Device->CheckFeatureSupport( D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &Color, sizeof(Color) ) ) && Color.NumQualityLevels
		&&	SUCCEEDED( Device->CheckFeatureSupport( D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &Depth, sizeof(Depth) ) ) && Depth.NumQualityLevels )
			Samples = Count;
	}
	MaxAnisotropy = Anisotropy>1 ? Min( Anisotropy, D3D12_MAX_MAXANISOTROPY ) : 0;
	if( Samples!=1 || MaxAnisotropy )
		debugf( NAME_Init, TEXT("Direct3D 12: %i samples a pixel, anisotropic filtering %ix"), Samples, MaxAnisotropy );
	AlphaToCoverage = SmoothMaskedEdges && Samples>1;
	if( AlphaToCoverage )
		debugf( NAME_Init, TEXT("Direct3D 12: masked edges smoothed") );

	// Compressed textures: every feature level 11.0 device takes BC1.
	SupportsBC = 1;

	// Ray tracing would need DXR, Shader Model 6.5 and DXC (PLAN.md M78);
	// this device draws without it.
	if( RayTracedShadows || RayTracedAO || RayTracedSoftShadows )
		debugf( NAME_Init, TEXT("Direct3D 12: no ray-traced shadows (only VulkanDrv traces them)") );
	appStrcpy( NoRayTracing, TEXT("Only Vulkan traces rays: pick it as the render device.") );

	// The descriptor heaps.
	RtvSize		= Device->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_RTV );
	DsvSize		= Device->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_DSV );
	SrvSize		= Device->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
	SamplerSize	= Device->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER );
	D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = {};
	HeapDesc.Type			= D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	HeapDesc.NumDescriptors	= RTV_MAX;
	if( !Check( Device->CreateDescriptorHeap(&HeapDesc, PPV(RtvHeap)), TEXT("CreateDescriptorHeap") ) )
		return 0;
	HeapDesc.Type			= D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	HeapDesc.NumDescriptors	= 1;
	if( !Check( Device->CreateDescriptorHeap(&HeapDesc, PPV(DsvHeap)), TEXT("CreateDescriptorHeap") ) )
		return 0;
	HeapDesc.Type			= D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	HeapDesc.NumDescriptors	= MAX_SRVS;
	HeapDesc.Flags			= D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	if( !Check( Device->CreateDescriptorHeap(&HeapDesc, PPV(SrvHeap)), TEXT("CreateDescriptorHeap") ) )
		return 0;
	HeapDesc.Type			= D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
	HeapDesc.NumDescriptors	= SAMPLER_MAX;
	if( !Check( Device->CreateDescriptorHeap(&HeapDesc, PPV(SamplerHeap)), TEXT("CreateDescriptorHeap") ) )
		return 0;
	NextSrv = 0;
	FreeSrvs.Empty();
	ColorSrv = INDEX_NONE;

	// The samplers, as Direct3D's texture stages had them: wrapping,
	// filtered unless PF_NoSmooth, the nearest mipmap unless trilinear,
	// and a level-of-detail bias of -0.5. Anisotropy, if asked, filters the
	// filtered ones further (between mipmaps too, as Direct3D 12 does).
	for( INT i=0; i<SAMPLER_MAX; i++ )
	{
		D3D12_SAMPLER_DESC Sampler = {};
		if( i & SAMPLER_Point )
			Sampler.Filter = UseTrilinear ? D3D12_FILTER_MIN_MAG_POINT_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
		else if( MaxAnisotropy )
			Sampler.Filter = D3D12_FILTER_ANISOTROPIC;
		else
			Sampler.Filter = UseTrilinear ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
		Sampler.AddressU		= D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		Sampler.AddressV		= D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		Sampler.AddressW		= D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		Sampler.MipLODBias		= -0.5f;
		Sampler.MaxAnisotropy	= (i & SAMPLER_Point) || !MaxAnisotropy ? 1 : MaxAnisotropy;
		Sampler.ComparisonFunc	= D3D12_COMPARISON_FUNC_NEVER;
		Sampler.MinLOD			= 0.f;
		Sampler.MaxLOD			= (i & SAMPLER_Mips) ? D3D12_FLOAT32_MAX : 0.f;
		Device->CreateSampler( &Sampler, CpuHandle(SamplerHeap, SamplerSize, i) );
	}

	// Commands.
	if
	(	!Check( Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, PPV(DrawAllocator)), TEXT("CreateCommandAllocator") )
	||	!Check( Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, PPV(UploadAllocator)), TEXT("CreateCommandAllocator") )
	||	!Check( Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, PPV(OneTimeAllocator)), TEXT("CreateCommandAllocator") )
	||	!Check( Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, DrawAllocator, NULL, PPV(DrawCommands)), TEXT("CreateCommandList") )
	||	!Check( Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, UploadAllocator, NULL, PPV(UploadCommands)), TEXT("CreateCommandList") )
	||	!Check( Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, OneTimeAllocator, NULL, PPV(OneTimeCommands)), TEXT("CreateCommandList") ) )
		return 0;
	DrawCommands->Close();
	UploadCommands->Close();
	OneTimeCommands->Close();

	// The root signatures and the pipeline that shows the frame.
	if( !CreateRootSignatures() )
		return 0;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
	Desc.pRootSignature						= PresentSignature;
	Desc.VS									= { PresentVS, sizeof(PresentVS) };
	Desc.PS									= { PresentPS, sizeof(PresentPS) };
	Desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	Desc.SampleMask							= UINT_MAX;
	Desc.RasterizerState.FillMode			= D3D12_FILL_MODE_SOLID;
	Desc.RasterizerState.CullMode			= D3D12_CULL_MODE_NONE;
	Desc.RasterizerState.DepthClipEnable	= TRUE;
	Desc.PrimitiveTopologyType				= D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	Desc.NumRenderTargets					= 1;
	Desc.RTVFormats[0]						= FRAME_FORMAT;
	Desc.SampleDesc.Count					= 1;
	if( !Check( Device->CreateGraphicsPipelineState(&Desc, PPV(PresentPipeline)), TEXT("CreateGraphicsPipelineState") ) )
		return 0;

	// The pipelines the game has used before, made now rather than when a
	// frame first needs one.
	LoadPipelines();
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Pipelines made ahead (PLAN.md M88).
-----------------------------------------------------------------------------*/

// What the scene's pipeline keys mean (see ApplyState and
// GetScenePipeline): changed whenever that changes, so that an old file is
// set aside.
#define D3D12_PIPELINE_KEYS		2

static const TCHAR* D3D12PipelineFile = TEXT("D3D12Drv.cache");

//
// Makes the pipeline library from the file, and from it, every pipeline the
// file lists. Direct3D 12 checks the library against the driver itself;
// where it has no libraries, the pipelines are still made ahead.
//
void UD3D12RenderDevice::LoadPipelines()
{
	guard(UD3D12RenderDevice::LoadPipelines);
	FTime Start = appSeconds();
	FPipelineFile File;
	File.KeyVersion	= D3D12_PIPELINE_KEYS;
	File.Identity	= PipelineIdentity;
	File.Load( D3D12PipelineFile, TEXT("Direct3D 12") );

	ID3D12Device1* Device1 = NULL;
	if( SUCCEEDED( Device->QueryInterface( PPV(Device1) ) ) )
	{
		PipelineBlob = File.Blob;
		HRESULT Result = PipelineBlob.Num()
			? Device1->CreatePipelineLibrary( &PipelineBlob(0), PipelineBlob.Num(), PPV(PipelineLibrary) )
			: E_INVALIDARG;
		if( FAILED(Result) )
		{
			// The driver changed, or the library is damaged: start with an
			// empty one. The keys still say what to make.
			if( PipelineBlob.Num() )
				debugf( NAME_Init, TEXT("Direct3D 12: the pipeline library in %s doesn't fit this driver (%08X); starting a new one"), D3D12PipelineFile, (DWORD)Result );
			PipelineLibrary = NULL;
			PipelineBlob.Empty();
			Result = Device1->CreatePipelineLibrary( NULL, 0, PPV(PipelineLibrary) );
			if( FAILED(Result) )
			{
				debugf( NAME_Init, TEXT("Direct3D 12: no pipeline library (%08X)"), (DWORD)Result );
				PipelineLibrary = NULL;
			}
		}
		Device1->Release();
	}

	PipelineKeys = File.Keys;
	// Pipelines with alpha to coverage need multisampling; they stay on the
	// list for when the device has it.
	INT Made = 0;
	for( INT i=0; i<PipelineKeys.Num(); i++ )
	{
		if( (PipelineKeys(i) & PIPELINE_AlphaToCoverage) && !AlphaToCoverage )
			continue;
		GetScenePipeline( PipelineKeys(i) );
		Made++;
	}
	NewPipelines = 0;
	if( PipelineKeys.Num() )
		debugf( NAME_Init, TEXT("Direct3D 12: made %i pipelines ahead in %.0f ms"), Made, (appSeconds()-Start)*1000.0 );
	unguard;
}

//
// Writes the pipeline library and the keys to the file, if new pipelines
// were made since it was read or last written.
//
void UD3D12RenderDevice::SavePipelines()
{
	guard(UD3D12RenderDevice::SavePipelines);
	if( !Device || !NewPipelines )
		return;
	FPipelineFile File;
	File.KeyVersion	= D3D12_PIPELINE_KEYS;
	File.Identity	= PipelineIdentity;
	File.Keys		= PipelineKeys;
	if( PipelineLibrary )
	{
		SIZE_T Size = PipelineLibrary->GetSerializedSize();
		File.Blob.Add( (INT)Size );
		if( Size && FAILED( PipelineLibrary->Serialize( &File.Blob(0), Size ) ) )
			File.Blob.Empty();
	}
	if( File.Save( D3D12PipelineFile, TEXT("Direct3D 12") ) )
		NewPipelines = 0;
	unguard;
}

//
// The root signatures: the scene's, with its constants and a texture and a
// sampler for each stage, and the one that shows the frame.
//
UBOOL UD3D12RenderDevice::CreateRootSignatures()
{
	guard(UD3D12RenderDevice::CreateRootSignatures);
	for( INT Which=0; Which<2; Which++ )
	{
		D3D12_DESCRIPTOR_RANGE Ranges[4] = {};
		D3D12_ROOT_PARAMETER Params[ROOT_MAX] = {};
		D3D12_STATIC_SAMPLER_DESC Static = {};
		D3D12_ROOT_SIGNATURE_DESC Desc = {};
		if( Which==0 )
		{
			// The scene's.
			Params[ROOT_Constants].ParameterType				= D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
			Params[ROOT_Constants].Constants.Num32BitValues		= sizeof(FSceneConstants) / 4;
			Params[ROOT_Constants].ShaderVisibility				= D3D12_SHADER_VISIBILITY_ALL;
			for( INT Stage=0; Stage<2; Stage++ )
			{
				D3D12_DESCRIPTOR_RANGE& Texture = Ranges[Stage*2];
				Texture.RangeType			= D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
				Texture.NumDescriptors		= 1;
				Texture.BaseShaderRegister	= Stage;
				D3D12_DESCRIPTOR_RANGE& Sampler = Ranges[Stage*2+1];
				Sampler.RangeType			= D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
				Sampler.NumDescriptors		= 1;
				Sampler.BaseShaderRegister	= Stage;
				for( INT i=0; i<2; i++ )
				{
					D3D12_ROOT_PARAMETER& Param = Params[ROOT_Texture0 + Stage*2 + i];
					Param.ParameterType							= D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
					Param.DescriptorTable.NumDescriptorRanges	= 1;
					Param.DescriptorTable.pDescriptorRanges		= &Ranges[Stage*2 + i];
					Param.ShaderVisibility						= D3D12_SHADER_VISIBILITY_PIXEL;
				}
			}
			Desc.NumParameters	= ROOT_MAX;
			Desc.Flags			= D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
		}
		else
		{
			// The one that shows the frame: its gamma, the frame, and a
			// filtering sampler.
			Params[0].ParameterType						= D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
			Params[0].Constants.Num32BitValues			= 1;
			Params[0].ShaderVisibility					= D3D12_SHADER_VISIBILITY_PIXEL;
			Ranges[0].RangeType							= D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
			Ranges[0].NumDescriptors					= 1;
			Params[1].ParameterType						= D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
			Params[1].DescriptorTable.NumDescriptorRanges	= 1;
			Params[1].DescriptorTable.pDescriptorRanges	= &Ranges[0];
			Params[1].ShaderVisibility					= D3D12_SHADER_VISIBILITY_PIXEL;
			Static.Filter			= D3D12_FILTER_MIN_MAG_MIP_LINEAR;
			Static.AddressU			= D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			Static.AddressV			= D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			Static.AddressW			= D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
			Static.MaxLOD			= D3D12_FLOAT32_MAX;
			Static.ShaderVisibility	= D3D12_SHADER_VISIBILITY_PIXEL;
			Desc.NumParameters		= 2;
			Desc.NumStaticSamplers	= 1;
			Desc.pStaticSamplers	= &Static;
		}
		Desc.pParameters = Params;
		ID3DBlob* Blob = NULL;
		ID3DBlob* Errors = NULL;
		HRESULT Result = SerializeRootSignature( &Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, &Errors );
		SafeRelease( Errors );
		if( !Check( Result, TEXT("D3D12SerializeRootSignature") ) )
			return 0;
		ID3D12RootSignature*& Signature = Which==0 ? SceneSignature : PresentSignature;
		Result = Device->CreateRootSignature( 0, Blob->GetBufferPointer(), Blob->GetBufferSize(), PPV(Signature) );
		Blob->Release();
		if( !Check( Result, TEXT("CreateRootSignature") ) )
			return 0;
	}
	return 1;
	unguard;
}

//
// Lets go of everything Direct3D 12.
//
void UD3D12RenderDevice::StopDevice()
{
	guard(UD3D12RenderDevice::StopDevice);
	if( Device )
	{
		WaitIdle();
		if( !GIsCriticalError )
			SavePipelines();
		ReleaseTextures();
		DestroySwapchain();
		DestroyFrameImages();
		FreeStream();
		for( INT i=0; i<Stream.Num(); i++ )
			Stream(i).Buffer->Release();
		Stream.Empty();
		for( INT i=0; i<TextureHeaps.Num(); i++ )
		{
			TextureHeaps(i)->Heap->Release();
			delete TextureHeaps(i);
		}
		TextureHeaps.Empty();
		for( TMap<DWORD,ID3D12PipelineState*>::TIterator It(ScenePipelines); It; ++It )
			It.Value()->Release();
		ScenePipelines.Empty();
	}
	SafeRelease( PipelineLibrary );
	PipelineBlob.Empty();
	PipelineKeys.Empty();
	NewPipelines = 0;
	SafeRelease( PresentPipeline );
	SafeRelease( SceneSignature );
	SafeRelease( PresentSignature );
	SafeRelease( DrawCommands );
	SafeRelease( UploadCommands );
	SafeRelease( OneTimeCommands );
	SafeRelease( DrawAllocator );
	SafeRelease( UploadAllocator );
	SafeRelease( OneTimeAllocator );
	SafeRelease( SrvHeap );
	SafeRelease( SamplerHeap );
	SafeRelease( RtvHeap );
	SafeRelease( DsvHeap );
	SafeRelease( Fence );
	SafeRelease( Queue );
	SafeRelease( Device );
	SafeRelease( Factory );
	if( FenceEvent )
		CloseHandle( FenceEvent );
	FenceEvent = NULL;
	if( D3D12Library )
		FreeLibrary( D3D12Library );
	if( DxgiLibrary )
		FreeLibrary( DxgiLibrary );
	D3D12Library = DxgiLibrary = NULL;
	SerializeRootSignature = NULL;
	FreeSrvs.Empty();
	NextSrv = 0;
	BoundPipeline = NULL;
	FrameSubmitted = Uploading = InFrame = 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Waiting.
-----------------------------------------------------------------------------*/

//
// Tells the queue to signal the fence once it has done what it was given.
//
void UD3D12RenderDevice::Signal()
{
	if( !Check( Queue->Signal( Fence, ++FenceValue ), TEXT("Signal") ) )
		appErrorf( TEXT("Direct3D 12: the device was lost (0x%08x)"), (DWORD)Device->GetDeviceRemovedReason() );
}

//
// Waits for the frame in flight, then lets its memory and the textures it
// was the last to use go.
//
void UD3D12RenderDevice::WaitForFrame()
{
	if( FrameSubmitted )
	{
		if( Fence->GetCompletedValue()<FenceValue )
		{
			Fence->SetEventOnCompletion( FenceValue, FenceEvent );
			WaitForSingleObject( FenceEvent, INFINITE );
		}
		DrawAllocator->Reset();
		UploadAllocator->Reset();
		FrameSubmitted = 0;
		FreeStream();
		RetireTextures();
	}
}

//
// Waits until the queue is done with everything it was given.
//
void UD3D12RenderDevice::WaitIdle()
{
	// Nothing was given to a queue that didn't get made.
	if( !Queue || !Fence || !FenceEvent )
		return;
	WaitForFrame();
	Signal();
	if( Fence->GetCompletedValue()<FenceValue )
	{
		Fence->SetEventOnCompletion( FenceValue, FenceEvent );
		WaitForSingleObject( FenceEvent, INFINITE );
	}
}

/*-----------------------------------------------------------------------------
	The swapchain.
-----------------------------------------------------------------------------*/

//
// Makes the swapchain, or sizes it to the window as it is now. Returns 0 if
// there is nothing to show on (a minimized window). The queue must be done
// with the old one's buffers.
//
UBOOL UD3D12RenderDevice::UpdateSwapchain()
{
	guard(UD3D12RenderDevice::UpdateSwapchain);
	SwapchainStale = 0;
	INT Width=0, Height=0;
	SDL_GetWindowSizeInPixels( Window, &Width, &Height );
	if( Width<=0 || Height<=0 )
		return 0;
	if( Swapchain && Width==SwapchainX && Height==SwapchainY )
		return 1;

	// Its buffers go first.
	for( INT i=0; i<D3D12_BACK_BUFFERS; i++ )
		SafeRelease( BackBuffers[i] );
	UINT Flags = SupportsTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
	if( Swapchain )
	{
		if( !Check( Swapchain->ResizeBuffers(D3D12_BACK_BUFFERS, Width, Height, FRAME_FORMAT, Flags), TEXT("ResizeBuffers") ) )
		{
			DestroySwapchain();
			return 0;
		}
	}
	else
	{
		// Eight bits a channel, without sRGB's conversion: the frame is in
		// the game's own colors.
		DXGI_SWAP_CHAIN_DESC1 Desc = {};
		Desc.Width				= Width;
		Desc.Height				= Height;
		Desc.Format				= FRAME_FORMAT;
		Desc.SampleDesc.Count	= 1;
		Desc.BufferUsage		= DXGI_USAGE_RENDER_TARGET_OUTPUT;
		Desc.BufferCount		= D3D12_BACK_BUFFERS;
		Desc.Scaling			= DXGI_SCALING_STRETCH;
		Desc.SwapEffect			= DXGI_SWAP_EFFECT_FLIP_DISCARD;
		Desc.AlphaMode			= DXGI_ALPHA_MODE_IGNORE;
		Desc.Flags				= Flags;
		IDXGISwapChain1* Swapchain1 = NULL;
		if( !Check( Factory->CreateSwapChainForHwnd(Queue, WindowHandle, &Desc, NULL, NULL, &Swapchain1), TEXT("CreateSwapChainForHwnd") ) )
			return 0;
		HRESULT Result = Swapchain1->QueryInterface( PPV(Swapchain) );
		Swapchain1->Release();
		if( !Check( Result, TEXT("IDXGISwapChain3") ) )
			return 0;
	}
	SwapchainX = Width;
	SwapchainY = Height;

	// Its buffers' render target views.
	for( INT i=0; i<D3D12_BACK_BUFFERS; i++ )
	{
		if( !Check( Swapchain->GetBuffer(i, PPV(BackBuffers[i])), TEXT("GetBuffer") ) )
		{
			DestroySwapchain();
			return 0;
		}
		Device->CreateRenderTargetView( BackBuffers[i], NULL, CpuHandle(RtvHeap, RtvSize, i) );
	}
	debugf( NAME_Init, TEXT("Direct3D 12: swapchain %ix%i, %i buffers, %s"), Width, Height, D3D12_BACK_BUFFERS,
		UseVSync ? TEXT("waiting for the display") : SupportsTearing ? TEXT("not waiting, with tearing") : TEXT("not waiting") );
	return 1;
	unguard;
}

//
// Lets go of the swapchain. (The queue must be done with it.)
//
void UD3D12RenderDevice::DestroySwapchain()
{
	for( INT i=0; i<D3D12_BACK_BUFFERS; i++ )
		SafeRelease( BackBuffers[i] );
	SafeRelease( Swapchain );
	SwapchainX = SwapchainY = 0;
}

/*-----------------------------------------------------------------------------
	The frame's images.
-----------------------------------------------------------------------------*/

//
// Makes the color and depth images at the viewport's size, and with
// multisampling, the image of the color's samples.
//
void UD3D12RenderDevice::CreateFrameImages()
{
	guard(UD3D12RenderDevice::CreateFrameImages);
	FrameX = Max( Viewport->SizeX, 1 );
	FrameY = Max( Viewport->SizeY, 1 );
	enum { IMAGE_Color, IMAGE_Depth, IMAGE_Sampled };
	for( INT Kind=IMAGE_Color; Kind<=(Samples!=1 ? IMAGE_Sampled : IMAGE_Depth); Kind++ )
	{
		D3D12_HEAP_PROPERTIES Heap = {};
		Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC Desc = {};
		Desc.Dimension			= D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		Desc.Width				= FrameX;
		Desc.Height				= FrameY;
		Desc.DepthOrArraySize	= 1;
		Desc.MipLevels			= 1;
		Desc.Format				= Kind==IMAGE_Depth ? DEPTH_FORMAT : FRAME_FORMAT;
		Desc.SampleDesc.Count	= Kind==IMAGE_Color ? 1 : Samples;
		Desc.Flags				= Kind==IMAGE_Depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		D3D12_CLEAR_VALUE Clear = {};
		Clear.Format = Desc.Format;
		Clear.DepthStencil.Depth = 1.f;
		D3D12_RESOURCE_STATES State
		=	Kind==IMAGE_Depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE
		:	Kind==IMAGE_Sampled ? D3D12_RESOURCE_STATE_RENDER_TARGET
		:	D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		ID3D12Resource*& Image = Kind==IMAGE_Depth ? DepthImage : Kind==IMAGE_Sampled ? SampledImage : ColorImage;
		if( !Check( Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, &Clear, PPV(Image)), TEXT("CreateCommittedResource") ) )
			appErrorf( TEXT("Direct3D 12: can't make a %ix%i frame"), FrameX, FrameY );
	}
	Device->CreateRenderTargetView( ColorImage, NULL, CpuHandle(RtvHeap, RtvSize, RTV_Color) );
	if( SampledImage )
		Device->CreateRenderTargetView( SampledImage, NULL, CpuHandle(RtvHeap, RtvSize, RTV_Sampled) );
	Device->CreateDepthStencilView( DepthImage, NULL, DsvHeap->GetCPUDescriptorHandleForHeapStart() );
	ColorSrv = AllocateSrv();
	Device->CreateShaderResourceView( ColorImage, NULL, CpuHandle(SrvHeap, SrvSize, ColorSrv) );
	ColorReady = 0;
	unguard;
}

//
// Lets go of the frame's images. (The queue must be done with them.)
//
void UD3D12RenderDevice::DestroyFrameImages()
{
	if( ColorSrv!=INDEX_NONE )
		FreeSrvs.AddItem( ColorSrv );
	ColorSrv = INDEX_NONE;
	SafeRelease( ColorImage );
	SafeRelease( SampledImage );
	SafeRelease( DepthImage );
	ColorReady = 0;
	FrameX = FrameY = 0;
}

/*-----------------------------------------------------------------------------
	Pipelines.
-----------------------------------------------------------------------------*/

//
// The scene's pipeline state for a key (see ApplyState): its blending,
// whether it draws lines, and its depth test, depth writes and depth bias.
//
ID3D12PipelineState* UD3D12RenderDevice::GetScenePipeline( DWORD Key )
{
	guard(UD3D12RenderDevice::GetScenePipeline);
	if( ID3D12PipelineState** Found = ScenePipelines.Find(Key) )
		return *Found;

	// Direct3D's blend factors, and for the alpha, the same factors of the
	// alpha (Direct3D 12 takes no color factors for it).
	static const D3D12_BLEND Factors[] =
	{
		D3D12_BLEND_ZERO,
		D3D12_BLEND_ONE,
		D3D12_BLEND_SRC_COLOR,
		D3D12_BLEND_INV_SRC_COLOR,
		D3D12_BLEND_SRC_ALPHA,
		D3D12_BLEND_INV_SRC_ALPHA,
		D3D12_BLEND_DEST_COLOR,
	};
	static const D3D12_BLEND AlphaFactors[] =
	{
		D3D12_BLEND_ZERO,
		D3D12_BLEND_ONE,
		D3D12_BLEND_SRC_ALPHA,
		D3D12_BLEND_INV_SRC_ALPHA,
		D3D12_BLEND_SRC_ALPHA,
		D3D12_BLEND_INV_SRC_ALPHA,
		D3D12_BLEND_DEST_ALPHA,
	};
	UBOOL Lines		= Key & 1;
	UBOOL Blend		= (Key>>1) & 1;
	INT Src			= (Key>>2) & 7;
	INT Dest		= (Key>>5) & 7;
	UBOOL ZWrite	= (Key>>16) & 1;
	INT ZFunc		= (Key>>17) & 7;
	INT ZBias		= (Key>>20) & 31;

	static const D3D12_INPUT_ELEMENT_DESC Elements[] =
	{
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, (UINT)STRUCT_OFFSET(FHardwareVertex,SX),       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, (UINT)STRUCT_OFFSET(FHardwareVertex,U0),       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,     0, (UINT)STRUCT_OFFSET(FHardwareVertex,Diffuse),  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR",    1, DXGI_FORMAT_B8G8R8A8_UNORM,     0, (UINT)STRUCT_OFFSET(FHardwareVertex,Specular), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR",    2, DXGI_FORMAT_B8G8R8A8_UNORM,     0, (UINT)STRUCT_OFFSET(FHardwareVertex,Over),     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
	Desc.pRootSignature	= SceneSignature;
	Desc.VS				= { SceneVS, sizeof(SceneVS) };
	Desc.PS				= { ScenePS, sizeof(ScenePS) };
	D3D12_RENDER_TARGET_BLEND_DESC& Target = Desc.BlendState.RenderTarget[0];
	Target.BlendEnable				= Blend;
	Target.SrcBlend					= Factors[Src];
	Target.DestBlend				= Factors[Dest];
	Target.BlendOp					= D3D12_BLEND_OP_ADD;
	Target.SrcBlendAlpha			= AlphaFactors[Src];
	Target.DestBlendAlpha			= AlphaFactors[Dest];
	Target.BlendOpAlpha				= D3D12_BLEND_OP_ADD;
	Target.LogicOp					= D3D12_LOGIC_OP_NOOP;
	Target.RenderTargetWriteMask	= D3D12_COLOR_WRITE_ENABLE_ALL;
	Desc.SampleMask					= UINT_MAX;
	Desc.BlendState.AlphaToCoverageEnable = (Key & PIPELINE_AlphaToCoverage) ? TRUE : FALSE;

	// As the reference device took Direct3D 7's ZBIAS: as both the constant
	// and the slope of a polygon offset.
	Desc.RasterizerState.FillMode				= D3D12_FILL_MODE_SOLID;
	Desc.RasterizerState.CullMode				= D3D12_CULL_MODE_NONE;
	Desc.RasterizerState.DepthBias				= -ZBias;
	Desc.RasterizerState.SlopeScaledDepthBias	= -(FLOAT)ZBias;
	Desc.RasterizerState.DepthClipEnable		= TRUE;

	Desc.DepthStencilState.DepthEnable		= TRUE;
	Desc.DepthStencilState.DepthWriteMask	= ZWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	Desc.DepthStencilState.DepthFunc		= (D3D12_COMPARISON_FUNC)(ZFunc + 1);
	Desc.InputLayout			= { Elements, ARRAY_COUNT(Elements) };
	Desc.PrimitiveTopologyType	= Lines ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	Desc.NumRenderTargets		= 1;
	Desc.RTVFormats[0]			= FRAME_FORMAT;
	Desc.DSVFormat				= DEPTH_FORMAT;
	Desc.SampleDesc.Count		= Samples;

	// From the pipeline library if it has it, for the same key and sample
	// count; otherwise made, and put in the library.
	ID3D12PipelineState* Pipeline = NULL;
	WCHAR PipelineName[32];
	swprintf( PipelineName, ARRAY_COUNT(PipelineName), L"Scene%08X.%u", Key, Samples );
	if( !PipelineLibrary || FAILED( PipelineLibrary->LoadGraphicsPipeline( PipelineName, &Desc, PPV(Pipeline) ) ) )
	{
		Pipeline = NULL;
		if( !Check( Device->CreateGraphicsPipelineState(&Desc, PPV(Pipeline)), TEXT("CreateGraphicsPipelineState") ) )
			appErrorf( TEXT("Direct3D 12: can't make a pipeline state") );
		if( PipelineLibrary )
			PipelineLibrary->StorePipeline( PipelineName, Pipeline );
	}
	ScenePipelines.Set( Key, Pipeline );
	NotePipeline( Key );
	return Pipeline;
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
BYTE* UD3D12RenderDevice::AllocateStream( DWORD Size, DWORD Alignment, ID3D12Resource*& Buffer, DWORD& Offset )
{
	guard(UD3D12RenderDevice::AllocateStream);
	for( ; StreamChunk<Stream.Num(); StreamChunk++ )
	{
		FD3D12StreamChunk& Chunk = Stream(StreamChunk);
		DWORD Start = Align( Chunk.Used, Alignment );
		if( Start+Size<=Chunk.Size )
		{
			Chunk.Used	= Start + Size;
			Buffer		= Chunk.Buffer;
			Offset		= Start;
			return Chunk.Data + Start;
		}
	}

	// Another chunk, mapped for as long as it lasts.
	FD3D12StreamChunk Chunk;
	appMemzero( &Chunk, sizeof(Chunk) );
	Chunk.Size		= Max<DWORD>( STREAM_CHUNK_SIZE, Align(Size,STREAM_CHUNK_SIZE) );
	Chunk.Buffer	= CreateBuffer( D3D12_HEAP_TYPE_UPLOAD, Chunk.Size, D3D12_RESOURCE_STATE_GENERIC_READ );
	D3D12_RANGE None = { 0, 0 };
	if( !Chunk.Buffer || !Check( Chunk.Buffer->Map(0, &None, (void**)&Chunk.Data), TEXT("Map") ) )
		appErrorf( TEXT("Direct3D 12: out of memory for a frame") );
	Chunk.Used	= Size;
	Buffer		= Chunk.Buffer;
	Offset		= 0;
	StreamChunk	= Stream.Num();
	Stream.AddItem( Chunk );
	return Chunk.Data;
	unguard;
}

//
// The frame that used the memory is done with it.
//
void UD3D12RenderDevice::FreeStream()
{
	for( INT i=0; i<Stream.Num(); i++ )
		Stream(i).Used = 0;
	StreamChunk = 0;
}

/*-----------------------------------------------------------------------------
	Textures.
-----------------------------------------------------------------------------*/

//
// Makes a texture; its contents come with an upload. Textures share heaps
// of memory, as small ones would waste most of memory of their own.
//
FHardwareTexture* UD3D12RenderDevice::CreateTexture( QWORD CacheID, UBOOL BC1, INT USize, INT VSize, INT Levels )
{
	guard(UD3D12RenderDevice::CreateTexture);
	FD3D12Texture* Tex = new FD3D12Texture;
	appMemzero( Tex, sizeof(*Tex) );
	Tex->CacheID	= CacheID;
	Tex->BC1		= BC1;
	Tex->USize		= USize;
	Tex->VSize		= VSize;
	Tex->Levels		= Levels;
	Tex->State		= D3D12_RESOURCE_STATE_COPY_DEST;

	D3D12_RESOURCE_DESC Desc = {};
	Desc.Dimension			= D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	Desc.Alignment			= D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
	Desc.Width				= USize;
	Desc.Height				= VSize;
	Desc.DepthOrArraySize	= 1;
	Desc.MipLevels			= Levels;
	Desc.Format				= BC1 ? DXGI_FORMAT_BC1_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
	Desc.SampleDesc.Count	= 1;
	D3D12_RESOURCE_ALLOCATION_INFO Info = Device->GetResourceAllocationInfo( 0, 1, &Desc );
	if( Info.Alignment!=D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT )
	{
		// Too large for the small alignment.
		Desc.Alignment = 0;
		Info = Device->GetResourceAllocationInfo( 0, 1, &Desc );
	}

	// A heap with room, or a new one.
	FD3D12TextureHeap* Heap = TextureHeaps.Num() ? TextureHeaps.Last() : NULL;
	if( !Heap || Align(Heap->Used,Info.Alignment) + Info.SizeInBytes > Heap->Size )
	{
		Heap = new FD3D12TextureHeap;
		appMemzero( Heap, sizeof(*Heap) );
		D3D12_HEAP_DESC HeapDesc = {};
		HeapDesc.SizeInBytes		= Max<UINT64>( TEXTURE_HEAP_SIZE, Info.SizeInBytes );
		HeapDesc.Properties.Type	= D3D12_HEAP_TYPE_DEFAULT;
		HeapDesc.Alignment			= D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
		HeapDesc.Flags				= D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
		if( !Check( Device->CreateHeap(&HeapDesc, PPV(Heap->Heap)), TEXT("CreateHeap") ) )
			appErrorf( TEXT("Direct3D 12: out of memory for textures") );
		Heap->Size = HeapDesc.SizeInBytes;
		TextureHeaps.AddItem( Heap );
	}
	UINT64 Offset = Align( Heap->Used, Info.Alignment );
	if( !Check( Device->CreatePlacedResource(Heap->Heap, Offset, &Desc, Tex->State, NULL, PPV(Tex->Resource)), TEXT("CreatePlacedResource") ) )
		appErrorf( TEXT("Direct3D 12: out of memory for a %ix%i texture"), USize, VSize );
	Heap->Used = Offset + Info.SizeInBytes;
	Heap->Textures++;
	Tex->Heap = Heap;

	// Its view, for the shaders.
	Tex->Srv = AllocateSrv();
	Device->CreateShaderResourceView( Tex->Resource, NULL, CpuHandle(SrvHeap, SrvSize, Tex->Srv) );
	return Tex;
	unguard;
}

//
// Starts recording the uploads that come before the next frame's drawing,
// if they haven't started.
//
void UD3D12RenderDevice::BeginUploads()
{
	if( !Uploading )
	{
		// The memory the uploads use must be free of the last frame.
		if( !InFrame )
			WaitForFrame();
		UploadCommands->Reset( UploadAllocator, NULL );
		Uploading = 1;
	}
}

//
// Gets a texture ready to have its levels written.
//
void UD3D12RenderDevice::StartUpload( FHardwareTexture* InTex )
{
	FD3D12Texture* Tex = (FD3D12Texture*)InTex;
	BeginUploads();
	if( Tex->State!=D3D12_RESOURCE_STATE_COPY_DEST )
	{
		Transition( UploadCommands, Tex->Resource, Tex->State, D3D12_RESOURCE_STATE_COPY_DEST );
		Tex->State = D3D12_RESOURCE_STATE_COPY_DEST;
	}
}

//
// Copies a level of a texture from the frame's memory. Returns where to put
// it, row after row, in rows as Direct3D 12 aligns them; it must be there
// before the frame is submitted.
//
BYTE* UD3D12RenderDevice::UploadLevel( FHardwareTexture* InTex, INT Level, INT RowSize, INT Rows, INT& Pitch )
{
	guard(UD3D12RenderDevice::UploadLevel);
	FD3D12Texture* Tex = (FD3D12Texture*)InTex;
	ID3D12Resource* Buffer;
	DWORD Offset;
	Pitch = Align( RowSize, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT );
	BYTE* Data = AllocateStream( Pitch * Rows, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, Buffer, Offset );

	// Compressed levels are copied in whole blocks.
	INT Width = Max( Tex->USize>>Level, 1 ), Height = Max( Tex->VSize>>Level, 1 );
	if( Tex->BC1 )
		Width = Align( Width, 4 ), Height = Align( Height, 4 );
	D3D12_TEXTURE_COPY_LOCATION Source = {};
	Source.pResource							= Buffer;
	Source.Type									= D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	Source.PlacedFootprint.Offset				= Offset;
	Source.PlacedFootprint.Footprint.Format		= Tex->BC1 ? DXGI_FORMAT_BC1_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
	Source.PlacedFootprint.Footprint.Width		= Width;
	Source.PlacedFootprint.Footprint.Height		= Height;
	Source.PlacedFootprint.Footprint.Depth		= 1;
	Source.PlacedFootprint.Footprint.RowPitch	= Pitch;
	D3D12_TEXTURE_COPY_LOCATION Dest = {};
	Dest.pResource			= Tex->Resource;
	Dest.Type				= D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	Dest.SubresourceIndex	= Level;
	UploadCommands->CopyTextureRegion( &Dest, 0, 0, 0, &Source, NULL );
	StatUploads++;
	return Data;
	unguard;
}

//
// A texture's levels are written: it can be sampled.
//
void UD3D12RenderDevice::FinishUpload( FHardwareTexture* InTex )
{
	FD3D12Texture* Tex = (FD3D12Texture*)InTex;
	Transition( UploadCommands, Tex->Resource, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	Tex->State = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

//
// Lets go of a texture, and of its heap if it was the last in it. (No frame
// in flight may use it.)
//
void UD3D12RenderDevice::DestroyTexture( FHardwareTexture* InTex )
{
	FD3D12Texture* Tex = (FD3D12Texture*)InTex;
	FreeSrvs.AddItem( Tex->Srv );
	SafeRelease( Tex->Resource );
	if( Tex->Heap && --Tex->Heap->Textures==0 )
	{
		Tex->Heap->Heap->Release();
		TextureHeaps.RemoveItem( Tex->Heap );
		delete Tex->Heap;
	}
	delete Tex;
}

/*-----------------------------------------------------------------------------
	A frame.
-----------------------------------------------------------------------------*/

//
// Starts drawing a frame: the depth cleared, and the color too if asked.
//
void UD3D12RenderDevice::BeginFrame( FPlane ScreenClear )
{
	guard(UD3D12RenderDevice::BeginFrame);
	WaitForFrame();
	if( !ColorImage || FrameX!=Viewport->SizeX || FrameY!=Viewport->SizeY )
	{
		WaitIdle();
		DestroyFrameImages();
		CreateFrameImages();
	}
	DrawCommands->Reset( DrawAllocator, NULL );

	// With multisampling, the samples are drawn on, kept from frame to
	// frame as the color is without it, and resolved into the color at the
	// frame's end.
	D3D12_CPU_DESCRIPTOR_HANDLE Target = CpuHandle( RtvHeap, RtvSize, SampledImage ? RTV_Sampled : RTV_Color );
	D3D12_CPU_DESCRIPTOR_HANDLE Depth = DsvHeap->GetCPUDescriptorHandleForHeapStart();
	if( !SampledImage )
		Transition( DrawCommands, ColorImage, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET );

	// The color is cleared as Direct3D cleared it, to the color's bytes.
	UBOOL Clear = (LockFlags & LOCKR_ClearScreen) || !ColorReady;
	ColorReady = 0;
	if( Clear )
	{
		FColor ClearColor( ScreenClear );
		FLOAT Color[4] = { ClearColor.R / 255.f, ClearColor.G / 255.f, ClearColor.B / 255.f, 0.f };
		DrawCommands->ClearRenderTargetView( Target, Color, 0, NULL );
	}
	DrawCommands->ClearDepthStencilView( Depth, D3D12_CLEAR_FLAG_DEPTH, 1.f, 0, 0, NULL );
	DrawCommands->OMSetRenderTargets( 1, &Target, FALSE, &Depth );

	// Direct3D 7's pixel centers are on whole coordinates, Direct3D 12's on
	// halves: the viewport is half a pixel over, as the reference device's.
	D3D12_VIEWPORT View = { 0.5f, 0.5f, (FLOAT)FrameX, (FLOAT)FrameY, 0.f, 1.f };
	D3D12_RECT Scissor = { 0, 0, FrameX, FrameY };
	DrawCommands->RSSetViewports( 1, &View );
	DrawCommands->RSSetScissorRects( 1, &Scissor );
	ID3D12DescriptorHeap* Heaps[] = { SrvHeap, SamplerHeap };
	DrawCommands->SetDescriptorHeaps( 2, Heaps );
	DrawCommands->SetGraphicsRootSignature( SceneSignature );
	BoundPipeline = NULL;
	unguard;
}

//
// Finishes the frame, and shows it on the window if Blit.
//
void UD3D12RenderDevice::EndFrame( UBOOL Blit )
{
	guard(UD3D12RenderDevice::EndFrame);

	// The frame is kept, for sampling and reading.
	if( SampledImage )
	{
		Transition( DrawCommands, SampledImage, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE );
		Transition( DrawCommands, ColorImage, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST );
		DrawCommands->ResolveSubresource( ColorImage, 0, SampledImage, 0, FRAME_FORMAT );
		Transition( DrawCommands, SampledImage, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET );
		Transition( DrawCommands, ColorImage, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	}
	else Transition( DrawCommands, ColorImage, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	ColorReady = 1;

	// A buffer of the swapchain to show it on, unless the window is
	// minimized. The last frame is done, so the swapchain can change.
	INT Buffer = INDEX_NONE;
	if( Blit && UpdateSwapchain() )
		Buffer = Swapchain->GetCurrentBackBufferIndex();

	// On the window: scaled to fit, keeping its shape, black around it,
	// with the brightness.
	if( Buffer!=INDEX_NONE )
	{
		Transition( DrawCommands, BackBuffers[Buffer], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET );
		D3D12_CPU_DESCRIPTOR_HANDLE Target = CpuHandle( RtvHeap, RtvSize, Buffer );
		FLOAT Black[4] = { 0.f, 0.f, 0.f, 1.f };
		DrawCommands->ClearRenderTargetView( Target, Black, 0, NULL );
		DrawCommands->OMSetRenderTargets( 1, &Target, FALSE, NULL );
		FLOAT Scale = Min( SwapchainX / (FLOAT)FrameX, SwapchainY / (FLOAT)FrameY );
		FLOAT W = FrameX * Scale, H = FrameY * Scale;
		D3D12_VIEWPORT View = { (FLOAT)appFloor((SwapchainX-W)/2), (FLOAT)appFloor((SwapchainY-H)/2), W, H, 0.f, 1.f };
		D3D12_RECT Scissor = { 0, 0, SwapchainX, SwapchainY };
		DrawCommands->RSSetViewports( 1, &View );
		DrawCommands->RSSetScissorRects( 1, &Scissor );
		DrawCommands->SetGraphicsRootSignature( PresentSignature );
		DrawCommands->SetPipelineState( PresentPipeline );
		FLOAT InvGamma = 1.f / Gamma;
		DrawCommands->SetGraphicsRoot32BitConstants( 0, 1, &InvGamma, 0 );
		DrawCommands->SetGraphicsRootDescriptorTable( 1, GpuHandle(SrvHeap, SrvSize, ColorSrv) );
		DrawCommands->IASetPrimitiveTopology( D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
		DrawCommands->DrawInstanced( 3, 1, 0, 0 );
		Transition( DrawCommands, BackBuffers[Buffer], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT );
	}
	DrawCommands->Close();

	// The uploads, then the drawing.
	ID3D12CommandList* Lists[2];
	UINT NumLists = 0;
	if( Uploading )
	{
		UploadCommands->Close();
		Lists[NumLists++] = UploadCommands;
		Uploading = 0;
	}
	Lists[NumLists++] = DrawCommands;
	Queue->ExecuteCommandLists( NumLists, Lists );
	Signal();
	FrameSubmitted = 1;

	// Shown, without waiting for the refresh unless VSync.
	if( Buffer!=INDEX_NONE )
	{
		HRESULT Result = Swapchain->Present( UseVSync ? 1 : 0, !UseVSync && SupportsTearing ? DXGI_PRESENT_ALLOW_TEARING : 0 );
		if( Result==DXGI_ERROR_DEVICE_REMOVED || Result==DXGI_ERROR_DEVICE_RESET )
			appErrorf( TEXT("Direct3D 12: the device was lost (0x%08x)"), (DWORD)Device->GetDeviceRemovedReason() );
		Check( Result, TEXT("Present") );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
