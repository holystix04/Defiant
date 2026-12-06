/*=============================================================================
	VulkanTrace.cpp: ray-traced shadows' acceleration structures (PLAN.md
	M78), built from the scene HardwareDrv gathers (TraceScene.cpp), and
	RTDEBUG BVH, which shows them.

	They are built once a frame's drawing is recorded, when the frame's
	meshes are all known, with commands that the queue runs before the
	frame's, as it runs the texture uploads:
	  - the level's Bsp is one bottom level, built when the level is first
	    drawn;
	  - each mover's brush is one, in the brush's own space, built once and
	    placed by its instance each frame;
	  - each mesh drawn is one, refitted to its new pose while its actor's
	    mesh keeps the same triangles, and built again now and then, or when
	    they change;
	  - the top level, an instance of each, is built again every frame.
	One frame is in flight, and it is done by the time the next one's are
	built, so they are built in place.
=============================================================================*/

#include "VulkanDrv.h"

// The shader of RTDEBUG's pass (cmake/vulkan.cmake).
#include "SpvTraceDebugFrag.h"

// Instances' masks, by which a ray leaves out a kind: shadow rays from
// static lights to the Bsp test only movers and meshes, since the light
// maps already hold the Bsp's own shadows.
#define TRACEMASK_World		0x01
#define TRACEMASK_Mover		0x02
#define TRACEMASK_Mesh		0x04

// The kind of thing an instance is, in the top bits of its custom index;
// the bits below are its index among those of its kind. TraceDebug.frag
// reads them.
enum ETraceKind
{
	TRACEKIND_World	= 0,
	TRACEKIND_Mover	= 1,
	TRACEKIND_Mesh	= 2,
};
#define TRACEKIND_SHIFT		20

// A mesh's bottom level is built again after this many refits, since its
// pose strays from the one it was built for and the refitted boxes grow.
#define MESH_REFITS			30

// It is let go once its actor hasn't been drawn for this many frames.
#define MESH_IDLE_FRAMES	60

// The top level has room for at least this many instances.
#define SCENE_MIN_CAPACITY	256

//
// RTDEBUG's constants (TraceDebug.frag).
//
struct FTraceDebugConstants
{
	FLOAT	Origin[4];
	FLOAT	XAxis[4];
	FLOAT	YAxis[4];
	FLOAT	ZAxis[4];
	FLOAT	Center[2];
	FLOAT	InvProjZ;
	FLOAT	Pad;
};

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

//
// Triangles of FVector corners and 32-bit indices, at device addresses,
// which stop every ray that hits them.
//
static VkAccelerationStructureGeometryKHR TriangleGeometry( VkDeviceAddress Verts, INT NumVerts, VkDeviceAddress Indices )
{
	VkAccelerationStructureGeometryKHR Geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	Geometry.geometryType	= VK_GEOMETRY_TYPE_TRIANGLES_KHR;
	Geometry.flags			= VK_GEOMETRY_OPAQUE_BIT_KHR;
	VkAccelerationStructureGeometryTrianglesDataKHR& T = Geometry.geometry.triangles;
	T.sType						= VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
	T.vertexFormat				= VK_FORMAT_R32G32B32_SFLOAT;
	T.vertexData.deviceAddress	= Verts;
	T.vertexStride				= sizeof(FVector);
	T.maxVertex					= NumVerts - 1;
	T.indexType					= VK_INDEX_TYPE_UINT32;
	T.indexData.deviceAddress	= Indices;
	return Geometry;
}

//
// Size, rounded up to a multiple of Alignment.
//
static VkDeviceSize AlignSize( VkDeviceSize Size, VkDeviceSize Alignment )
{
	return (Size + Alignment - 1) / Alignment * Alignment;
}

//
// Orders what the builds before it wrote before what reads it after.
//
static void AccelBarrier( VkCommandBuffer Commands, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess )
{
	VkMemoryBarrier2 B = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	B.srcStageMask	= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
	B.srcAccessMask	= VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
	B.dstStageMask	= DstStage;
	B.dstAccessMask	= DstAccess;
	VkDependencyInfo D = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	D.memoryBarrierCount	= 1;
	D.pMemoryBarriers		= &B;
	vkCmdPipelineBarrier2( Commands, &D );
}

//
// The bottom levels a frame builds, all in one call. Each has one geometry;
// the pointers between them are set once they are all in.
//
struct FAccelBuilds
{
	TArray<VkAccelerationStructureGeometryKHR>			Geometries;
	TArray<VkAccelerationStructureBuildGeometryInfoKHR>	Infos;
	TArray<VkAccelerationStructureBuildRangeInfoKHR>	Ranges;
	TArray<VkDeviceSize>								Scratch;	// What each needs.

	INT Num() const
	{
		return Infos.Num();
	}
};

//
// Adds the build of a bottom level of NumTris triangles to Builds: built in
// Accel, which is made (or made again, bigger) if it hasn't room, or
// refitted there if Refit.
//
static void AddBottomLevel( UVulkanRenderDevice* RenDev, FAccelBuilds& Builds, const VkAccelerationStructureGeometryKHR& Geometry, INT NumTris, VkBuildAccelerationStructureFlagsKHR Flags, FVulkanAccel& Accel, UBOOL Refit )
{
	VkAccelerationStructureBuildGeometryInfoKHR Info = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	Info.type			= VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	Info.flags			= Flags;
	Info.mode			= Refit ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	Info.geometryCount	= 1;
	Info.pGeometries	= &Geometry;
	VkAccelerationStructureBuildSizesInfoKHR Sizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	uint32_t Count = NumTris;
	vkGetAccelerationStructureBuildSizesKHR( RenDev->Device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &Info, &Count, &Sizes );
	if( !Refit && Accel.Size<Sizes.accelerationStructureSize )
	{
		RenDev->DestroyAccel( Accel );
		RenDev->CreateAccel( VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, Sizes.accelerationStructureSize, Accel );
	}
	Info.srcAccelerationStructure	= Refit ? Accel.Handle : VK_NULL_HANDLE;
	Info.dstAccelerationStructure	= Accel.Handle;
	Info.pGeometries				= NULL;
	Builds.Geometries.AddItem( Geometry );
	Builds.Infos.AddItem( Info );
	VkAccelerationStructureBuildRangeInfoKHR Range = {};
	Range.primitiveCount = Count;
	Builds.Ranges.AddItem( Range );
	Builds.Scratch.AddItem( Refit ? Sizes.updateScratchSize : Sizes.buildScratchSize );
}

//
// An instance of a bottom level in the top: of a kind, the Index-th of its
// kind, which rays see through Mask, placed by ToWorld (three rows of x, y,
// z and a translation) or where it was built if NULL. Rays hit both sides
// of its triangles.
//
static void SetInstance( VkAccelerationStructureInstanceKHR& I, const FVulkanAccel& Accel, ETraceKind Kind, INT Index, DWORD Mask, const FLOAT (*ToWorld)[4] )
{
	appMemzero( &I, sizeof(I) );
	if( ToWorld )
		appMemcpy( I.transform.matrix, ToWorld, sizeof(I.transform.matrix) );
	else
		I.transform.matrix[0][0] = I.transform.matrix[1][1] = I.transform.matrix[2][2] = 1.f;
	I.instanceCustomIndex				= ((DWORD)Kind << TRACEKIND_SHIFT) | ((DWORD)Index & ((1<<TRACEKIND_SHIFT)-1));
	I.mask								= Mask & 0xff;
	I.flags								= (DWORD)VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
	I.accelerationStructureReference	= Accel.Address;
}

/*-----------------------------------------------------------------------------
	Starting and stopping.
-----------------------------------------------------------------------------*/

//
// Makes what tracing needs, once the device has started with RayTracing:
// RTDEBUG's pipeline, and the set it traces the top level with. Returns 0
// if any of it can't be had.
//
UBOOL UVulkanRenderDevice::CreateTracing()
{
	guard(UVulkanRenderDevice::CreateTracing);
	VkPhysicalDeviceAccelerationStructurePropertiesKHR AccelProps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
	VkPhysicalDeviceProperties2 Props = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
	Props.pNext = &AccelProps;
	vkGetPhysicalDeviceProperties2( PhysicalDevice, &Props );
	ScratchAlignment	= Max<VkDeviceSize>( AccelProps.minAccelerationStructureScratchOffsetAlignment, 1 );
	TraceSerial			= INDEX_NONE;
	TraceFrameCount		= 0;

	// The set: the top level, for the fragment shader.
	VkDescriptorSetLayoutBinding Binding = {};
	Binding.binding			= 0;
	Binding.descriptorType	= VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
	Binding.descriptorCount	= 1;
	Binding.stageFlags		= VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo SetLayoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	SetLayoutInfo.bindingCount	= 1;
	SetLayoutInfo.pBindings		= &Binding;
	if( !Check( vkCreateDescriptorSetLayout(Device, &SetLayoutInfo, NULL, &TraceSetLayout), TEXT("vkCreateDescriptorSetLayout") ) )
		return 0;
	VkDescriptorPoolSize PoolSize = { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1 };
	VkDescriptorPoolCreateInfo PoolInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	PoolInfo.maxSets		= 1;
	PoolInfo.poolSizeCount	= 1;
	PoolInfo.pPoolSizes		= &PoolSize;
	if( !Check( vkCreateDescriptorPool(Device, &PoolInfo, NULL, &TracePool), TEXT("vkCreateDescriptorPool") ) )
		return 0;
	VkDescriptorSetAllocateInfo SetInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	SetInfo.descriptorPool		= TracePool;
	SetInfo.descriptorSetCount	= 1;
	SetInfo.pSetLayouts			= &TraceSetLayout;
	if( !Check( vkAllocateDescriptorSets(Device, &SetInfo, &TraceSet), TEXT("vkAllocateDescriptorSets") ) )
		return 0;

	// RTDEBUG's pipeline: a triangle over the frame, as Present.vert makes
	// it, blended over what is drawn, in the frame's samples and with its
	// depth buffer, which it leaves alone.
	VkPushConstantRange Range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(FTraceDebugConstants) };
	VkPipelineLayoutCreateInfo LayoutInfo = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	LayoutInfo.setLayoutCount			= 1;
	LayoutInfo.pSetLayouts				= &TraceSetLayout;
	LayoutInfo.pushConstantRangeCount	= 1;
	LayoutInfo.pPushConstantRanges		= &Range;
	if( !Check( vkCreatePipelineLayout(Device, &LayoutInfo, NULL, &TraceDebugLayout), TEXT("vkCreatePipelineLayout") ) )
		return 0;
	TraceDebugFrag = CreateShader( SpvTraceDebugFrag, sizeof(SpvTraceDebugFrag) );

	VkPipelineShaderStageCreateInfo ShaderStages[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
	ShaderStages[0].stage	= VK_SHADER_STAGE_VERTEX_BIT;
	ShaderStages[0].module	= PresentVert;
	ShaderStages[0].pName	= "main";
	ShaderStages[1].stage	= VK_SHADER_STAGE_FRAGMENT_BIT;
	ShaderStages[1].module	= TraceDebugFrag;
	ShaderStages[1].pName	= "main";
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
	Multisample.rasterizationSamples = Samples;
	VkPipelineDepthStencilStateCreateInfo DepthStencil = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
	VkPipelineColorBlendAttachmentState BlendAttachment = {};
	BlendAttachment.blendEnable			= VK_TRUE;
	BlendAttachment.srcColorBlendFactor	= VK_BLEND_FACTOR_SRC_ALPHA;
	BlendAttachment.dstColorBlendFactor	= VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	BlendAttachment.colorBlendOp		= VK_BLEND_OP_ADD;
	BlendAttachment.colorWriteMask		= VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT;
	VkPipelineColorBlendStateCreateInfo BlendState = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	BlendState.attachmentCount	= 1;
	BlendState.pAttachments		= &BlendAttachment;
	VkDynamicState DynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo Dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	Dynamic.dynamicStateCount	= ARRAY_COUNT(DynamicStates);
	Dynamic.pDynamicStates		= DynamicStates;
	VkFormat ColorFormat = VK_FORMAT_B8G8R8A8_UNORM;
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
	Info.layout					= TraceDebugLayout;
	if( !Check( vkCreateGraphicsPipelines(Device, VK_NULL_HANDLE, 1, &Info, NULL, &TraceDebugPipeline), TEXT("vkCreateGraphicsPipelines") ) )
		return 0;
	return 1;
	unguard;
}

//
// Lets go of everything tracing made. (The device must be idle.)
//
void UVulkanRenderDevice::DestroyTracing()
{
	guard(UVulkanRenderDevice::DestroyTracing);
	ReleaseTraceLevel();
	DestroyAccel( SceneAccel );
	SceneCapacity = 0;
	if( ScratchBuffer )
		vmaDestroyBuffer( Allocator, ScratchBuffer, ScratchAllocation );
	ScratchBuffer		= VK_NULL_HANDLE;
	ScratchAllocation	= NULL;
	ScratchSize			= 0;
	ScratchAddress		= 0;
	if( TraceDebugPipeline )
		vkDestroyPipeline( Device, TraceDebugPipeline, NULL );
	if( TraceDebugFrag )
		vkDestroyShaderModule( Device, TraceDebugFrag, NULL );
	if( TraceDebugLayout )
		vkDestroyPipelineLayout( Device, TraceDebugLayout, NULL );
	if( TracePool )
		vkDestroyDescriptorPool( Device, TracePool, NULL );
	if( TraceSetLayout )
		vkDestroyDescriptorSetLayout( Device, TraceSetLayout, NULL );
	TraceDebugPipeline	= VK_NULL_HANDLE;
	TraceDebugFrag		= VK_NULL_HANDLE;
	TraceDebugLayout	= VK_NULL_HANDLE;
	TracePool			= VK_NULL_HANDLE;
	TraceSet			= VK_NULL_HANDLE;
	TraceSetLayout		= VK_NULL_HANDLE;
	unguard;
}

//
// Makes an acceleration structure of Size bytes, in a buffer of its own.
//
void UVulkanRenderDevice::CreateAccel( VkAccelerationStructureTypeKHR Type, VkDeviceSize Size, FVulkanAccel& Accel )
{
	guard(UVulkanRenderDevice::CreateAccel);
	appMemzero( &Accel, sizeof(Accel) );
	VkBufferCreateInfo BufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	BufferInfo.size		= Size;
	BufferInfo.usage	= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	VmaAllocationCreateInfo AllocInfo = {};
	AllocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
	if( !Check( vmaCreateBuffer(Allocator, &BufferInfo, &AllocInfo, &Accel.Buffer, &Accel.Allocation, NULL), TEXT("vmaCreateBuffer") ) )
		appErrorf( TEXT("Vulkan: out of memory for ray tracing") );
	VkAccelerationStructureCreateInfoKHR Info = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
	Info.buffer	= Accel.Buffer;
	Info.size	= Size;
	Info.type	= Type;
	if( !Check( vkCreateAccelerationStructureKHR(Device, &Info, NULL, &Accel.Handle), TEXT("vkCreateAccelerationStructureKHR") ) )
		appErrorf( TEXT("Vulkan: can't make an acceleration structure") );
	VkAccelerationStructureDeviceAddressInfoKHR AddressInfo = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
	AddressInfo.accelerationStructure = Accel.Handle;
	Accel.Address	= vkGetAccelerationStructureDeviceAddressKHR( Device, &AddressInfo );
	Accel.Size		= Size;
	unguard;
}

//
// Lets go of an acceleration structure, if it was made. (No frame in flight
// may use it.)
//
void UVulkanRenderDevice::DestroyAccel( FVulkanAccel& Accel )
{
	if( Accel.Handle )
		vkDestroyAccelerationStructureKHR( Device, Accel.Handle, NULL );
	if( Accel.Buffer )
		vmaDestroyBuffer( Allocator, Accel.Buffer, Accel.Allocation );
	appMemzero( &Accel, sizeof(Accel) );
}

//
// Lets go of the meshes' bottom levels: all of them, or those whose actors
// haven't been drawn for a while.
//
void UVulkanRenderDevice::ReleaseMeshAccels( UBOOL All )
{
	for( INT i=MeshAccels.Num()-1; i>=0; i-- )
		if( All || TraceFrameCount-MeshAccels(i).LastFrame > MESH_IDLE_FRAMES )
		{
			DestroyAccel( MeshAccels(i).Accel );
			MeshAccels.Remove( i );
		}
}

//
// The level is gone: what was built from it goes, the meshes' too, since
// their actors went with it.
//
void UVulkanRenderDevice::ReleaseTraceLevel()
{
	guard(UVulkanRenderDevice::ReleaseTraceLevel);
	if( !Device )
		return;

	// What was last built may be in the frame in flight. (Uploads being
	// recorded outside a frame have waited for it already, and their memory
	// must stay.)
	if( !Uploading )
		WaitForFrame();
	DestroyAccel( WorldAccel );
	for( INT i=0; i<MoverAccels.Num(); i++ )
		DestroyAccel( MoverAccels(i) );
	MoverAccels.Empty();
	ReleaseMeshAccels( 1 );
	TraceSerial = INDEX_NONE;
	unguard;
}

/*-----------------------------------------------------------------------------
	Building.
-----------------------------------------------------------------------------*/

//
// Room for Size bytes of the frame's memory that a build reads, as
// AllocateStream gives it; Address is where the device finds it.
//
BYTE* UVulkanRenderDevice::AllocateTraceStream( DWORD Size, DWORD Alignment, VkDeviceAddress& Address )
{
	VkBuffer Buffer;
	DWORD Offset;
	BYTE* Data = AllocateStream( Max<DWORD>(Size,1), Alignment, Buffer, Offset );
	Address = Stream(StreamChunk).Address + Offset;
	return Data;
}

//
// Copies geometry to the frame's memory, for a build to read: its corners,
// and its triangles' indices.
//
static void UploadGeometry( UVulkanRenderDevice* RenDev, const FTraceGeometry& G, VkDeviceAddress& Verts, VkDeviceAddress& Indices )
{
	BYTE* Data = RenDev->AllocateTraceStream( G.Verts.Num() * sizeof(FVector), 16, Verts );
	if( G.Verts.Num() )
		appMemcpy( Data, &G.Verts(0), G.Verts.Num() * sizeof(FVector) );
	Data = RenDev->AllocateTraceStream( G.Indices.Num() * sizeof(DWORD), 16, Indices );
	if( G.Indices.Num() )
		appMemcpy( Data, &G.Indices(0), G.Indices.Num() * sizeof(DWORD) );
}

//
// Records the frame's builds, before its drawing: the bottom levels the
// level, the movers and the meshes need, then the top level.
//
void UVulkanRenderDevice::BuildTraceScene()
{
	guard(UVulkanRenderDevice::BuildTraceScene);
	TraceFrameCount++;
	FAccelBuilds Builds;

	// The level's Bsp and movers, the first time it is drawn.
	if( TraceSerial!=Trace.Serial )
	{
		DestroyAccel( WorldAccel );
		for( INT i=0; i<MoverAccels.Num(); i++ )
			DestroyAccel( MoverAccels(i) );
		MoverAccels.Empty();
		TraceSerial = Trace.Serial;
		if( Trace.World.NumTris() )
		{
			VkDeviceAddress Verts, Indices;
			UploadGeometry( this, Trace.World, Verts, Indices );
			AddBottomLevel
			(
				this, Builds,
				TriangleGeometry( Verts, Trace.World.Verts.Num(), Indices ), Trace.World.NumTris(),
				VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, WorldAccel, 0
			);
		}
	}

	// The movers not yet built: those of a new level, and any that came
	// since.
	INT NewMovers = Trace.Movers.Num() - MoverAccels.Num();
	for( INT i=MoverAccels.Num(); i<Trace.Movers.Num(); i++ )
	{
		FVulkanAccel* Accel = new(MoverAccels)FVulkanAccel;
		appMemzero( Accel, sizeof(*Accel) );
		const FTraceGeometry& G = Trace.Movers(i).Geometry;
		if( G.NumTris() )
		{
			VkDeviceAddress Verts, Indices;
			UploadGeometry( this, G, Verts, Indices );
			AddBottomLevel
			(
				this, Builds,
				TriangleGeometry( Verts, G.Verts.Num(), Indices ), G.NumTris(),
				VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, MoverAccels(i), 0
			);
		}
	}
	if( Builds.Num() && Trace.Level )
	{
		VkDeviceSize MoverBytes = 0;
		for( INT i=0; i<MoverAccels.Num(); i++ )
			MoverBytes += MoverAccels(i).Size;
		debugf( NAME_Init, TEXT("Vulkan: ray-traced shadows' acceleration structures for %s: Bsp %i KB, %i new movers, %i KB for all %i"),
			Trace.Level->GetPathName(), (INT)(WorldAccel.Size/1024), NewMovers, (INT)(MoverBytes/1024), MoverAccels.Num() );
	}

	// The meshes, all in the frame's memory: each refitted in the bottom
	// level its actor's mesh had last frame, if it has the same triangles,
	// or built. Those of meshes not drawn for a while go first.
	ReleaseMeshAccels( 0 );
	VkDeviceAddress MeshVerts = 0, MeshIndices = 0;
	if( Trace.Meshes.Num() )
		UploadGeometry( this, Trace.MeshGeometry, MeshVerts, MeshIndices );
	TArray<INT> MeshSlots( Trace.Meshes.Num() );
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
	{
		const FTraceMesh& M = Trace.Meshes(i);
		DWORD Crc = appMemCrc( &Trace.MeshGeometry.Indices(M.FirstTri*3), M.NumTris * 3 * sizeof(DWORD) );
		INT Slot = INDEX_NONE;
		for( INT j=0; j<MeshAccels.Num() && Slot==INDEX_NONE; j++ )
		{
			const FVulkanMeshAccel& A = MeshAccels(j);
			if
			(	A.Actor==M.Actor
			&&	A.NumVerts==M.NumVerts
			&&	A.NumTris==M.NumTris
			&&	A.IndexCrc==Crc
			&&	A.LastFrame!=TraceFrameCount )
				Slot = j;
		}
		if( Slot==INDEX_NONE )
		{
			Slot = MeshAccels.Add();
			FVulkanMeshAccel& A = MeshAccels(Slot);
			appMemzero( &A, sizeof(A) );
			A.Actor		= M.Actor;
			A.NumVerts	= M.NumVerts;
			A.NumTris	= M.NumTris;
			A.IndexCrc	= Crc;
		}
		FVulkanMeshAccel& A = MeshAccels(Slot);
		UBOOL Refit = A.Accel.Handle && A.Refits<MESH_REFITS;
		A.Refits	= Refit ? A.Refits+1 : 0;
		A.LastFrame	= TraceFrameCount;
		MeshSlots(i) = Slot;
		AddBottomLevel
		(
			this, Builds,
			TriangleGeometry( MeshVerts + M.FirstVert*sizeof(FVector), M.NumVerts, MeshIndices + M.FirstTri*3*sizeof(DWORD) ), M.NumTris,
			VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR|VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR, A.Accel, Refit
		);
	}

	// The instances: the Bsp, the movers that are shown, and the meshes.
	INT MaxInstances = 1 + Trace.Movers.Num() + Trace.Meshes.Num();
	VkDeviceAddress InstanceAddress;
	VkAccelerationStructureInstanceKHR* Instances = (VkAccelerationStructureInstanceKHR*)AllocateTraceStream( MaxInstances * sizeof(VkAccelerationStructureInstanceKHR), 16, InstanceAddress );
	INT NumInstances = 0;
	if( WorldAccel.Handle )
		SetInstance( Instances[NumInstances++], WorldAccel, TRACEKIND_World, 0, TRACEMASK_World, NULL );
	for( INT i=0; i<Trace.Movers.Num(); i++ )
		if( Trace.Movers(i).Visible && MoverAccels(i).Handle )
			SetInstance( Instances[NumInstances++], MoverAccels(i), TRACEKIND_Mover, i, TRACEMASK_Mover, Trace.Movers(i).ToWorld );
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
		SetInstance( Instances[NumInstances++], MeshAccels(MeshSlots(i)).Accel, TRACEKIND_Mesh, i, TRACEMASK_Mesh, NULL );

	// The top level, made again with more room if it needs it; the set
	// that traces it follows.
	VkAccelerationStructureGeometryKHR SceneGeometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	SceneGeometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	SceneGeometry.geometry.instances.sType				= VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
	SceneGeometry.geometry.instances.data.deviceAddress	= InstanceAddress;
	VkAccelerationStructureBuildGeometryInfoKHR SceneInfo = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	SceneInfo.type			= VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
	SceneInfo.flags			= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
	SceneInfo.mode			= VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	SceneInfo.geometryCount	= 1;
	SceneInfo.pGeometries	= &SceneGeometry;
	if( NumInstances>SceneCapacity || !SceneAccel.Handle )
		SceneCapacity = Max( SCENE_MIN_CAPACITY, NumInstances*2 );
	VkAccelerationStructureBuildSizesInfoKHR SceneSizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	uint32_t Capacity = SceneCapacity;
	vkGetAccelerationStructureBuildSizesKHR( Device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &SceneInfo, &Capacity, &SceneSizes );
	if( SceneAccel.Size<SceneSizes.accelerationStructureSize )
	{
		DestroyAccel( SceneAccel );
		CreateAccel( VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, SceneSizes.accelerationStructureSize, SceneAccel );
		VkWriteDescriptorSetAccelerationStructureKHR AccelWrite = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
		AccelWrite.accelerationStructureCount	= 1;
		AccelWrite.pAccelerationStructures		= &SceneAccel.Handle;
		VkWriteDescriptorSet Write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
		Write.pNext				= &AccelWrite;
		Write.dstSet			= TraceSet;
		Write.descriptorCount	= 1;
		Write.descriptorType	= VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
		vkUpdateDescriptorSets( Device, 1, &Write, 0, NULL );
	}
	SceneInfo.dstAccelerationStructure = SceneAccel.Handle;

	// Scratch for every build at once: the bottom levels', then the top's.
	VkDeviceSize ScratchNeeded = 0;
	for( INT i=0; i<Builds.Num(); i++ )
		ScratchNeeded += AlignSize( Builds.Scratch(i), ScratchAlignment );
	ScratchNeeded += AlignSize( SceneSizes.buildScratchSize, ScratchAlignment );
	if( ScratchNeeded>ScratchSize )
	{
		if( ScratchBuffer )
			vmaDestroyBuffer( Allocator, ScratchBuffer, ScratchAllocation );
		ScratchSize = Max<VkDeviceSize>( ScratchNeeded, ScratchSize*2 );
		VkBufferCreateInfo BufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
		BufferInfo.size		= ScratchSize;
		BufferInfo.usage	= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		VmaAllocationCreateInfo AllocInfo = {};
		AllocInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
		if( !Check( vmaCreateBufferWithAlignment(Allocator, &BufferInfo, &AllocInfo, ScratchAlignment, &ScratchBuffer, &ScratchAllocation, NULL), TEXT("vmaCreateBufferWithAlignment") ) )
			appErrorf( TEXT("Vulkan: out of memory for ray tracing") );
		VkBufferDeviceAddressInfo AddressInfo = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
		AddressInfo.buffer = ScratchBuffer;
		ScratchAddress = vkGetBufferDeviceAddress( Device, &AddressInfo );
	}

	// The builds, with the uploads: the bottom levels together, then the
	// top, then the frame's drawing may trace it.
	BeginUploads();
	VkDeviceAddress Scratch = ScratchAddress;
	if( Builds.Num() )
	{
		TArray<const VkAccelerationStructureBuildRangeInfoKHR*> Ranges( Builds.Num() );
		for( INT i=0; i<Builds.Num(); i++ )
		{
			Builds.Infos(i).pGeometries					= &Builds.Geometries(i);
			Builds.Infos(i).scratchData.deviceAddress	= Scratch;
			Ranges(i)									= &Builds.Ranges(i);
			Scratch += AlignSize( Builds.Scratch(i), ScratchAlignment );
		}
		vkCmdBuildAccelerationStructuresKHR( UploadCommands, Builds.Num(), &Builds.Infos(0), &Ranges(0) );
		AccelBarrier( UploadCommands, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR );
	}
	SceneInfo.scratchData.deviceAddress = Scratch;
	VkAccelerationStructureBuildRangeInfoKHR SceneRange = {};
	SceneRange.primitiveCount = NumInstances;
	const VkAccelerationStructureBuildRangeInfoKHR* SceneRanges = &SceneRange;
	vkCmdBuildAccelerationStructuresKHR( UploadCommands, 1, &SceneInfo, &SceneRanges );
	AccelBarrier( UploadCommands, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR );
	unguard;
}

/*-----------------------------------------------------------------------------
	The frame.
-----------------------------------------------------------------------------*/

//
// The frame's scene is complete: its acceleration structures are built,
// and RTDEBUG drawn over it.
//
void UVulkanRenderDevice::TraceFrame()
{
	guard(UVulkanRenderDevice::TraceFrame);
	if( Trace.FrameTaken && TraceSet )
	{
		BuildTraceScene();
		if( TraceDebug==TRACEDEBUG_BVH )
			DrawTraceDebug();
	}
	unguard;
}

//
// RTDEBUG BVH: what the eye's rays hit, over the frame (TraceDebug.frag).
//
void UVulkanRenderDevice::DrawTraceDebug()
{
	guard(UVulkanRenderDevice::DrawTraceDebug);
	const FTraceView& V = Trace.View;
	FTraceDebugConstants C;
	appMemzero( &C, sizeof(C) );
	const FVector* Vectors[4] = { &V.Origin, &V.XAxis, &V.YAxis, &V.ZAxis };
	FLOAT* Out[4] = { C.Origin, C.XAxis, C.YAxis, C.ZAxis };
	for( INT i=0; i<4; i++ )
	{
		Out[i][0] = Vectors[i]->X;
		Out[i][1] = Vectors[i]->Y;
		Out[i][2] = Vectors[i]->Z;
	}
	C.Center[0]	= V.CenterX;
	C.Center[1]	= V.CenterY;
	C.InvProjZ	= V.ProjZ!=0.f ? 1.f/V.ProjZ : 0.f;

	// Over the view's part of the frame, whole pixels (the scene's viewport
	// is half a pixel over). What is drawn after sets the scene's pipeline
	// and state again.
	VkViewport View = { 0.f, 0.f, (FLOAT)FrameX, (FLOAT)FrameY, 0.f, 1.f };
	VkRect2D Scissor;
	Scissor.offset.x		= Clamp( V.X, 0, FrameX );
	Scissor.offset.y		= Clamp( V.Y, 0, FrameY );
	Scissor.extent.width	= Clamp( V.XL, 0, FrameX-Scissor.offset.x );
	Scissor.extent.height	= Clamp( V.YL, 0, FrameY-Scissor.offset.y );
	vkCmdSetViewport( DrawCommands, 0, 1, &View );
	vkCmdSetScissor( DrawCommands, 0, 1, &Scissor );
	vkCmdBindPipeline( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, TraceDebugPipeline );
	vkCmdBindDescriptorSets( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, TraceDebugLayout, 0, 1, &TraceSet, 0, NULL );
	vkCmdPushConstants( DrawCommands, TraceDebugLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(C), &C );
	vkCmdDraw( DrawCommands, 3, 1, 0, 0 );
	View.x = View.y = 0.5f;
	Scissor.offset.x = Scissor.offset.y = 0;
	Scissor.extent.width	= FrameX;
	Scissor.extent.height	= FrameY;
	vkCmdSetViewport( DrawCommands, 0, 1, &View );
	vkCmdSetScissor( DrawCommands, 0, 1, &Scissor );
	BoundPipeline	= TraceDebugPipeline;
	BatchStateValid	= 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
