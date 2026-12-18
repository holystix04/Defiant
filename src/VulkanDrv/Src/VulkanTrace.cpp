/*=============================================================================
	VulkanTrace.cpp: ray-traced shadows (PLAN.md M78): the acceleration
	structures, built from the scene HardwareDrv gathers (TraceScene.cpp),
	what the scene's shader needs to trace the shadows on the light maps and
	the meshes (SceneTrace.frag), and RTDEBUG BVH, which shows the
	structures.

	They are built once a frame's drawing is recorded, when the frame's
	meshes are all known, with commands that the queue runs before the
	frame's, as it runs the texture uploads:
	  - the level's Bsp is one bottom level, built when the level is first
	    drawn, and its masked triangles another;
	  - each mover's brush is one, in the brush's own space, built once and
	    placed by its instance each frame;
	  - each mesh drawn is one, refitted to its new pose while its actor's
	    mesh keeps the same triangles, and built again now and then, or when
	    they change;
	  - the top level, an instance of each, is built again every frame.
	One frame is in flight, and it is done by the time the next one's are
	built, so they are built in place.

	Masked triangles (grates, fences) stop light only where their textures
	are opaque. They are a geometry of their own in each bottom level, after
	the opaque one, which isn't marked opaque, so a ray's hits on them are
	the shader's to keep or pass over. The frame's memory has, for each
	instance, where its masked triangles' texture coordinates are, which the
	shader finds by the instance's place in the top level, and the masks of
	their textures are in a buffer of their own, a bit a texel.

	The light maps' draws trace the top level the frame builds, which comes
	first on the queue. They bind it before it is built, so it is made (with
	room for the instances the last frame had) before the first of them, and
	not again in that frame: a frame with more instances than room leaves
	the last meshes out, and the next one has room for them.

	Each light map drawn with shadows has a record in the frame's memory: the
	view it is drawn in, to find its pixels in the world, its plane, and its
	lights, by their index in the frame's lights, which are written once the
	frame's meshes are known (a light's own actor doesn't shadow it). So has
	each texture of a mesh drawn with shadows: the view, its own instance,
	and its lights, with what their shares in its vertices scale. Both have
	where the frame's tables of instances and masks are, which are written
	with its top level.
=============================================================================*/

#include "VulkanDrv.h"

// The shaders: RTDEBUG's pass, and the scene's with shadows
// (cmake/vulkan.cmake).
#include "SpvTraceDebugFrag.h"
#include "SpvSceneTraceFrag.h"
#include "SpvSceneTraceEachFrag.h"

// Instances' masks, by which a ray leaves out a kind: shadow rays from
// static lights to the Bsp test only movers and meshes, since the light
// maps already hold the Bsp's own shadows. The Bsp's masked triangles are
// apart from the rest, which only rays to lights that move test: the light
// maps were made as if they weren't there, and lamps that stay put stand in
// masked fittings, which would throw bars of shadow all round them.
#define TRACEMASK_World			0x01
#define TRACEMASK_Mover			0x02
#define TRACEMASK_Mesh			0x04
#define TRACEMASK_WorldMasked	0x08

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
	DWORD	Frame[2];		// The frame's tables (FVulkanTraceFrame), by their address.
};

// No instance: what a light or a surface that ignores none has.
#define NO_INSTANCE		0xffffffff

//
// A light, as SceneTrace.frag reads the frame's (std430).
//
struct FVulkanTraceLight
{
	FLOAT	Location[4];	// w: its radius.
	FLOAT	Color[4];		// What UnLight.cpp's palette scales the illumination by.
	FLOAT	Direction[4];	// Where a spotlight points; w: the sine of its cone's edge, 1 - LightCone/256.
	DWORD	Effect;			// ELightEffect.
	DWORD	Ignore;			// The custom index of its own actor's instance, which doesn't shadow it, or NO_INSTANCE.
	DWORD	Moves;			// It moves (TRACELIGHT_Moving): the Bsp's masked surfaces shadow it.
	FLOAT	Phase;			// Where its animated effect is at the moment (FTraceLight::Phase).
	FLOAT	RoomLo[4];		// With soft shadows, how far its sphere reaches towards -X, -Y and -Z (FTraceLightRoom); w: its radius.
	FLOAT	RoomHi[4];		// And towards +X, +Y and +Z.
};

//
// A light map's shadows, as SceneTrace.frag reads them (std430): the view
// it is drawn in, its plane, and its lights, which follow it.
//
struct FVulkanTraceSurface
{
	FLOAT	Origin[4];		// The eye, in world space.
	FLOAT	XAxis[4];		// The view's right; w: its centre's X on the frame.
	FLOAT	YAxis[4];		// Its down; w: the centre's Y.
	FLOAT	ZAxis[4];		// Its ahead; w: 1/Proj.Z.
	FLOAT	Normal[4];		// The surface's plane.
	FLOAT	Bounce[4];		// The most bounce light gives back where the shadows take light off (PLAN.md M80).
	DWORD	Lights[2];		// The frame's lights, by their address.
	DWORD	Ignore;			// The custom index of the mover it is part of, or NO_INSTANCE.
	DWORD	NumLights;
	DWORD	Debug;			// ETraceDebug, with RTMODE's TRACEDEBUG_ bits.
	DWORD	FrameLights;	// How many lights the frame has.
	DWORD	Frame[2];		// The frame's tables (FVulkanTraceFrame), by their address.
	DWORD	Masked;			// It is masked: its rays start towards the light.
	DWORD	Traced;			// How many of its lights a ray could take from it: with none, the shader traces nothing (PLAN.md M91).
	// Then NumLights lights, each its index in the frame's, with TRACE_BAKED
	// if its light map has the Bsp's shadows in it, and TRACE_CLEAR as well
	// if no mover or mesh can stand in its way (FTraceSurface::Clear).
};
#define TRACE_BAKED		0x80000000
#define TRACE_CLEAR		0x40000000

//
// A mesh's shadows, as SceneTrace.frag reads them (std430): the view it is
// drawn in, and its lights, each with what its share in the vertices
// (FHardwareVertex::Shares) scales.
//
struct FVulkanTraceMesh
{
	FLOAT	Origin[4];		// The eye, in world space.
	FLOAT	XAxis[4];		// The view's right; w: its centre's X on the frame.
	FLOAT	YAxis[4];		// Its down; w: the centre's Y.
	FLOAT	ZAxis[4];		// Its ahead; w: 1/Proj.Z.
	FLOAT	Colors[TRACE_ACTOR_LIGHTS][4];	// w: 1 if the original didn't light the mesh with it.
	FLOAT	Bounce[4];		// The same, in the diffuse color.
	DWORD	Lights[2];		// The frame's lights, by their address.
	DWORD	Ignore;			// The custom index of the mesh's own instance, or NO_INSTANCE.
	DWORD	NumLights;
	DWORD	Debug;			// ETraceDebug, with RTMODE's TRACEDEBUG_ bits.
	DWORD	FrameLights;	// How many lights the frame has.
	DWORD	Frame[2];		// The frame's tables (FVulkanTraceFrame), by their address.
	DWORD	Light[TRACE_ACTOR_LIGHTS];	// Each light's index in the frame's.
};

//
// What the frame's records share, as SceneTrace.frag and TraceDebug.frag
// read it (std430): its tables of instances and masks, by their addresses.
// Each has at least one entry, so that a shader's lanes that read past the
// end, clamped, read something.
//
struct FVulkanTraceFrame
{
	DWORD	Instances[2];	// FVulkanTraceInstance, one an instance of the top level, by its place there.
	DWORD	Masks[2];		// FVulkanTraceMask, one each of Trace.Masks.
	DWORD	NumInstances;
	DWORD	NumMasks;
};

//
// An instance's masked triangles: where their records (FVulkanMaskedTri)
// are, how many, and which of its bottom level's geometries they are, or
// NO_INSTANCE for none.
//
struct FVulkanTraceInstance
{
	DWORD	Tris[2];
	DWORD	NumTris;
	DWORD	Geometry;
};

//
// A masked texture's mask: its bits, by their address, a texel each, in rows
// of USize.
//
struct FVulkanTraceMask
{
	DWORD	Bits[2];
	DWORD	USize, VSize;
};

//
// A masked triangle: its texture's mask, by its index in the frame's, and
// where its corners are on it.
//
struct FVulkanMaskedTri
{
	DWORD	Mask;
	DWORD	Pad;
	FLOAT	UV[3][2];
};

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

//
// Triangles of FVector corners and 32-bit indices, at device addresses:
// opaque ones, which stop every ray that hits them, or masked ones, whose
// hits the shader looks at.
//
static VkAccelerationStructureGeometryKHR TriangleGeometry( VkDeviceAddress Verts, INT NumVerts, VkDeviceAddress Indices, UBOOL Opaque )
{
	VkAccelerationStructureGeometryKHR Geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	Geometry.geometryType	= VK_GEOMETRY_TYPE_TRIANGLES_KHR;
	Geometry.flags			= Opaque ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0;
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
// The bottom levels a frame builds, all in one call. Each has one geometry
// or two, from First; the pointers between them are set once they are all
// in.
//
struct FAccelBuilds
{
	TArray<VkAccelerationStructureGeometryKHR>			Geometries;
	TArray<VkAccelerationStructureBuildRangeInfoKHR>	Ranges;		// One a geometry.
	TArray<VkAccelerationStructureBuildGeometryInfoKHR>	Infos;
	TArray<INT>											First;		// Each build's first geometry.
	TArray<VkDeviceSize>								Scratch;	// What each needs.

	INT Num() const
	{
		return Infos.Num();
	}
};

//
// The geometries of a bottom level: its opaque triangles, if it has any,
// then its masked ones, if it has any, from the device addresses of their
// corners and indices. Returns how many, and which is the masked ones' in
// MaskedGeometry (NO_INSTANCE for none).
//
static INT BottomGeometries
(
	VkDeviceAddress Verts, INT NumVerts,
	VkDeviceAddress Indices, INT NumTris,
	VkDeviceAddress MaskedIndices, INT NumMasked,
	VkAccelerationStructureGeometryKHR* Geometries, uint32_t* Counts, DWORD& MaskedGeometry
)
{
	INT Num = 0;
	MaskedGeometry = NO_INSTANCE;
	if( NumTris>0 )
	{
		Geometries[Num]	= TriangleGeometry( Verts, NumVerts, Indices, 1 );
		Counts[Num++]	= NumTris;
	}
	if( NumMasked>0 )
	{
		MaskedGeometry	= Num;
		Geometries[Num]	= TriangleGeometry( Verts, NumVerts, MaskedIndices, 0 );
		Counts[Num++]	= NumMasked;
	}
	return Num;
}

//
// Adds the build of a bottom level of NumGeometries geometries, of Counts
// triangles each, to Builds: built in Accel, which is made (or made again,
// bigger) if it hasn't room, or refitted there if Refit.
//
static void AddBottomLevel( UVulkanRenderDevice* RenDev, FAccelBuilds& Builds, const VkAccelerationStructureGeometryKHR* Geometries, const uint32_t* Counts, INT NumGeometries, VkBuildAccelerationStructureFlagsKHR Flags, FVulkanAccel& Accel, UBOOL Refit )
{
	VkAccelerationStructureBuildGeometryInfoKHR Info = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	Info.type			= VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	Info.flags			= Flags;
	Info.mode			= Refit ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	Info.geometryCount	= NumGeometries;
	Info.pGeometries	= Geometries;
	VkAccelerationStructureBuildSizesInfoKHR Sizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	vkGetAccelerationStructureBuildSizesKHR( RenDev->Device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &Info, Counts, &Sizes );
	if( !Refit && Accel.Size<Sizes.accelerationStructureSize )
	{
		RenDev->DestroyAccel( Accel );
		RenDev->CreateAccel( VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, Sizes.accelerationStructureSize, Accel );
	}
	Info.srcAccelerationStructure	= Refit ? Accel.Handle : VK_NULL_HANDLE;
	Info.dstAccelerationStructure	= Accel.Handle;
	Info.pGeometries				= NULL;
	Builds.First.AddItem( Builds.Geometries.Num() );
	for( INT i=0; i<NumGeometries; i++ )
	{
		Builds.Geometries.AddItem( Geometries[i] );
		VkAccelerationStructureBuildRangeInfoKHR Range = {};
		Range.primitiveCount = Counts[i];
		Builds.Ranges.AddItem( Range );
	}
	Builds.Infos.AddItem( Info );
	Builds.Scratch.AddItem( Refit ? Sizes.updateScratchSize : Sizes.buildScratchSize );
}

//
// An instance of a bottom level in the top: of a kind, the Index-th of its
// kind, which rays see through Mask, placed by ToWorld (three rows of x, y,
// z and a translation) or where it was built if NULL. Rays hit both sides
// of its triangles.
//
static void SetInstance( VkAccelerationStructureInstanceKHR& Out, const FVulkanAccel& Accel, ETraceKind Kind, INT Index, DWORD Mask, const FLOAT (*ToWorld)[4] )
{
	// Put together here and copied: its bit fields would read the frame's
	// memory to change it, which is slow where that is the card's.
	VkAccelerationStructureInstanceKHR I;
	appMemzero( &I, sizeof(I) );
	if( ToWorld )
		appMemcpy( I.transform.matrix, ToWorld, sizeof(I.transform.matrix) );
	else
		I.transform.matrix[0][0] = I.transform.matrix[1][1] = I.transform.matrix[2][2] = 1.f;
	I.instanceCustomIndex				= ((DWORD)Kind << TRACEKIND_SHIFT) | ((DWORD)Index & ((1<<TRACEKIND_SHIFT)-1));
	I.mask								= Mask & 0xff;
	I.flags								= (DWORD)VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
	I.accelerationStructureReference	= Accel.Address;
	appMemcpy( &Out, &I, sizeof(I) );
}

//
// The top level's one geometry, its instances at InstanceAddress, and the
// build of it (but where it is built, and its scratch).
//
static void TopLevelGeometry( VkDeviceAddress InstanceAddress, VkAccelerationStructureGeometryKHR& Geometry, VkAccelerationStructureBuildGeometryInfoKHR& Info )
{
	Geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
	Geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	Geometry.geometry.instances.sType				= VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
	Geometry.geometry.instances.data.deviceAddress	= InstanceAddress;
	Info = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
	Info.type			= VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;

	// Built to be traced fast, though it is built far more often than a
	// bottom level: on the owner's GPU the build takes no longer for it,
	// and a frame with everything on takes the GPU 3% less (PLAN.md M93).
	Info.flags			= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	Info.mode			= VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	Info.geometryCount	= 1;
	Info.pGeometries	= &Geometry;
}

/*-----------------------------------------------------------------------------
	Starting and stopping.
-----------------------------------------------------------------------------*/

//
// Makes the layout of the set the top level is traced with, which the
// scene's pipelines have as their third: the top level, for the fragment
// shaders. Returns 0 if it can't be had.
//
UBOOL UVulkanRenderDevice::CreateTraceSetLayout()
{
	guard(UVulkanRenderDevice::CreateTraceSetLayout);
	VkDescriptorSetLayoutBinding Binding = {};
	Binding.binding			= 0;
	Binding.descriptorType	= VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
	Binding.descriptorCount	= 1;
	Binding.stageFlags		= VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo SetLayoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	SetLayoutInfo.bindingCount	= 1;
	SetLayoutInfo.pBindings		= &Binding;
	return Check( vkCreateDescriptorSetLayout(Device, &SetLayoutInfo, NULL, &TraceSetLayout), TEXT("vkCreateDescriptorSetLayout") );
	unguard;
}

//
// Makes what tracing needs, once the device has started with RayTracing and
// its set's layout (CreateTraceSetLayout): the set it traces the top level
// with, the scene's shader that traces shadows, and RTDEBUG's pipeline.
// Returns 0 if any of it can't be had.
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
	MaskSerial			= INDEX_NONE;
	TraceFrameCount		= 0;
	SceneWanted			= 0;
	SceneBuilt			= INDEX_NONE;
	SceneShortLogged	= 0;
	if( !TraceSetLayout )
		return 0;
	SceneTraceFrag		= CreateShader( SpvSceneTraceFrag, sizeof(SpvSceneTraceFrag) );
	SceneTraceEachFrag	= CreateShader( SpvSceneTraceEachFrag, sizeof(SpvSceneTraceEachFrag) );
	if( !SceneTraceFrag || !SceneTraceEachFrag )
		return 0;

	// The set.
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
// Lets go of everything tracing made, but the layout of its set, which the
// scene's pipelines have (StopDevice lets it go after them). (The device
// must be idle.)
//
void UVulkanRenderDevice::DestroyTracing()
{
	guard(UVulkanRenderDevice::DestroyTracing);
	ReleaseTraceLevel();
	DestroyAccel( SceneAccel );
	SceneCapacity = 0;
	if( ScratchBuffer )
		RetireBuffer( ScratchBuffer, ScratchAllocation );
	ReleaseRetired();
	RetiredAtSubmitAccels = 0;
	ScratchBuffer		= VK_NULL_HANDLE;
	ScratchAllocation	= NULL;
	ScratchSize			= 0;
	ScratchAddress		= 0;
	if( TraceDebugPipeline )
		vkDestroyPipeline( Device, TraceDebugPipeline, NULL );
	if( TraceDebugFrag )
		vkDestroyShaderModule( Device, TraceDebugFrag, NULL );
	if( SceneTraceFrag )
		vkDestroyShaderModule( Device, SceneTraceFrag, NULL );
	if( SceneTraceEachFrag )
		vkDestroyShaderModule( Device, SceneTraceEachFrag, NULL );
	if( TraceDebugLayout )
		vkDestroyPipelineLayout( Device, TraceDebugLayout, NULL );
	if( TracePool )
		vkDestroyDescriptorPool( Device, TracePool, NULL );
	TraceDebugPipeline	= VK_NULL_HANDLE;
	TraceDebugFrag		= VK_NULL_HANDLE;
	SceneTraceFrag		= VK_NULL_HANDLE;
	SceneTraceEachFrag	= VK_NULL_HANDLE;
	TraceDebugLayout	= VK_NULL_HANDLE;
	TracePool			= VK_NULL_HANDLE;
	TraceSet			= VK_NULL_HANDLE;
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
// Lets go of an acceleration structure, if it was made. Not yet: the frame
// in flight may trace it, and the one being recorded may have a build that
// reads it. It goes when the frame being recorded is done (ReleaseRetired).
//
void UVulkanRenderDevice::DestroyAccel( FVulkanAccel& Accel )
{
	if( Accel.Handle || Accel.Buffer )
		RetiredAccels.AddItem( Accel );
	appMemzero( &Accel, sizeof(Accel) );
}

//
// Lets go of a buffer the shaders or the builds read, the same way.
//
void UVulkanRenderDevice::RetireBuffer( VkBuffer Buffer, VmaAllocation Allocation )
{
	FVulkanAccel Retired;
	appMemzero( &Retired, sizeof(Retired) );
	Retired.Buffer		= Buffer;
	Retired.Allocation	= Allocation;
	RetiredAccels.AddItem( Retired );
}

//
// Destroys what was let go of, now that no frame uses it: all of it, or
// the Count that were let go of first.
//
void UVulkanRenderDevice::ReleaseRetired( INT Count )
{
	Count = Min( Count, RetiredAccels.Num() );
	for( INT i=0; i<Count; i++ )
	{
		if( RetiredAccels(i).Handle )
			vkDestroyAccelerationStructureKHR( Device, RetiredAccels(i).Handle, NULL );
		if( RetiredAccels(i).Buffer )
			vmaDestroyBuffer( Allocator, RetiredAccels(i).Buffer, RetiredAccels(i).Allocation );
	}
	RetiredAccels.Remove( 0, Count );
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
	DestroyAccel( WorldAccel );
	DestroyAccel( WorldMaskedAccel );
	for( INT i=0; i<MoverAccels.Num(); i++ )
		DestroyAccel( MoverAccels(i) );
	MoverAccels.Empty();
	ReleaseMeshAccels( 1 );
	ReleaseTraceMasks();
	TraceSerial = INDEX_NONE;
	unguard;
}

//
// Lets go of the masks' buffer, which the frame in flight's shaders may
// read, as DestroyAccel does.
//
void UVulkanRenderDevice::ReleaseTraceMasks()
{
	if( MaskBuffer )
		RetireBuffer( MaskBuffer, MaskAllocation );
	MaskBuffer		= VK_NULL_HANDLE;
	MaskAllocation	= NULL;
	MaskAddress		= 0;
	MaskOffsets.Empty();
	MaskSerial		= INDEX_NONE;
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
// and its triangles' indices, and its masked ones'.
//
static void UploadGeometry( UVulkanRenderDevice* RenDev, const FTraceGeometry& G, VkDeviceAddress& Verts, VkDeviceAddress& Indices, VkDeviceAddress& MaskedIndices )
{
	BYTE* Data = RenDev->AllocateTraceStream( G.Verts.Num() * sizeof(FVector), 16, Verts );
	if( G.Verts.Num() )
		appMemcpy( Data, &G.Verts(0), G.Verts.Num() * sizeof(FVector) );
	Data = RenDev->AllocateTraceStream( G.Indices.Num() * sizeof(DWORD), 16, Indices );
	if( G.Indices.Num() )
		appMemcpy( Data, &G.Indices(0), G.Indices.Num() * sizeof(DWORD) );
	Data = RenDev->AllocateTraceStream( G.MaskedIndices.Num() * sizeof(DWORD), 16, MaskedIndices );
	if( G.MaskedIndices.Num() )
		appMemcpy( Data, &G.MaskedIndices(0), G.MaskedIndices.Num() * sizeof(DWORD) );
}

//
// Copies masked triangles' records to the frame's memory, for the shaders:
// at least one, so that a lane that reads one past the end, clamped, reads
// something. Returns where they are.
//
static VkDeviceAddress UploadMaskedTris( UVulkanRenderDevice* RenDev, const FTraceMaskedTri* Tris, INT NumTris )
{
	VkDeviceAddress Address;
	FVulkanMaskedTri* Out = (FVulkanMaskedTri*)RenDev->AllocateTraceStream( Max(NumTris,1) * sizeof(FVulkanMaskedTri), 16, Address );
	appMemzero( Out, Max(NumTris,1) * sizeof(FVulkanMaskedTri) );
	for( INT i=0; i<NumTris; i++ )
	{
		Out[i].Mask = Tris[i].Mask;
		appMemcpy( Out[i].UV, Tris[i].UV, sizeof(Out[i].UV) );
	}
	return Address;
}

//
// An instance's entry in the frame's table: its masked triangles, if it has
// any, in MaskedGeometry of its bottom level.
//
static void SetInstanceTris( FVulkanTraceInstance& T, VkDeviceAddress Tris, INT NumTris, DWORD MaskedGeometry, VkDeviceAddress NoTris )
{
	if( MaskedGeometry==NO_INSTANCE || NumTris<=0 )
	{
		Tris			= NoTris;
		NumTris			= 0;
		MaskedGeometry	= NO_INSTANCE;
	}
	T.Tris[0]	= (DWORD)Tris;
	T.Tris[1]	= (DWORD)(Tris >> 32);
	T.NumTris	= NumTris;
	T.Geometry	= MaskedGeometry;
}

//
// Puts the level's masks in a buffer of their own, again if they changed:
// one after another, each a whole number of 32-bit words.
//
void UVulkanRenderDevice::UploadTraceMasks()
{
	guard(UVulkanRenderDevice::UploadTraceMasks);
	if( MaskSerial==Trace.Serial && MaskOffsets.Num()==Trace.Masks.Num() )
		return;
	ReleaseTraceMasks();
	MaskSerial = Trace.Serial;
	if( !Trace.Masks.Num() )
		return;
	DWORD Words = 0;
	for( INT i=0; i<Trace.Masks.Num(); i++ )
	{
		MaskOffsets.AddItem( Words );
		Words += Trace.Masks(i).Bits.Num();
	}
	VkBufferCreateInfo BufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	BufferInfo.size		= Max<DWORD>( Words, 1 ) * sizeof(DWORD);
	BufferInfo.usage	= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	VmaAllocationCreateInfo AllocInfo = {};
	AllocInfo.usage			= VMA_MEMORY_USAGE_AUTO;
	AllocInfo.flags			= VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT|VMA_ALLOCATION_CREATE_MAPPED_BIT;
	AllocInfo.requiredFlags	= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VmaAllocationInfo Result;
	if( !Check( vmaCreateBuffer(Allocator, &BufferInfo, &AllocInfo, &MaskBuffer, &MaskAllocation, &Result), TEXT("vmaCreateBuffer") ) )
		appErrorf( TEXT("Vulkan: out of memory for ray tracing") );
	DWORD* Data = (DWORD*)Result.pMappedData;
	for( INT i=0; i<Trace.Masks.Num(); i++ )
		if( Trace.Masks(i).Bits.Num() )
			appMemcpy( Data + MaskOffsets(i), &Trace.Masks(i).Bits(0), Trace.Masks(i).Bits.Num() * sizeof(DWORD) );
	VkBufferDeviceAddressInfo AddressInfo = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
	AddressInfo.buffer	= MaskBuffer;
	MaskAddress			= vkGetBufferDeviceAddress( Device, &AddressInfo );
	unguard;
}

//
// Makes the top level again, with room for twice Wanted instances (and at
// least SCENE_MIN_CAPACITY), if it hasn't room for Wanted; the set that
// traces it follows, once the frame in flight, which is drawn with that
// set, is done. (No draw recorded in this frame may use it.)
//
void UVulkanRenderDevice::GrowSceneAccel( INT Wanted )
{
	guard(UVulkanRenderDevice::GrowSceneAccel);
	if( SceneAccel.Handle && Wanted<=SceneCapacity )
		return;
	SceneCapacity = Max( SCENE_MIN_CAPACITY, Wanted*2 );
	VkAccelerationStructureGeometryKHR Geometry;
	VkAccelerationStructureBuildGeometryInfoKHR Info;
	TopLevelGeometry( 0, Geometry, Info );
	VkAccelerationStructureBuildSizesInfoKHR Sizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	uint32_t Capacity = SceneCapacity;
	vkGetAccelerationStructureBuildSizesKHR( Device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &Info, &Capacity, &Sizes );
	WaitForFrame();
	DestroyAccel( SceneAccel );
	CreateAccel( VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, Sizes.accelerationStructureSize, SceneAccel );
	SceneBuilt = INDEX_NONE;
	VkWriteDescriptorSetAccelerationStructureKHR AccelWrite = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
	AccelWrite.accelerationStructureCount	= 1;
	AccelWrite.pAccelerationStructures		= &SceneAccel.Handle;
	VkWriteDescriptorSet Write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	Write.pNext				= &AccelWrite;
	Write.dstSet			= TraceSet;
	Write.descriptorCount	= 1;
	Write.descriptorType	= VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
	vkUpdateDescriptorSets( Device, 1, &Write, 0, NULL );
	unguard;
}

//
// Records the frame's builds, before its drawing: the bottom levels the
// level, the movers and the meshes need, then the top level; and writes the
// frame's tables of instances and masks.
//
void UVulkanRenderDevice::BuildTraceScene()
{
	guard(UVulkanRenderDevice::BuildTraceScene);
	TraceFrameCount++;
	FAccelBuilds Builds;
	VkAccelerationStructureGeometryKHR Geometries[2];
	uint32_t Counts[2];
	DWORD MaskedGeometry;

	// The level's Bsp and movers, the first time it is drawn: the Bsp's
	// opaque triangles in one bottom level, its masked ones in another.
	if( TraceSerial!=Trace.Serial )
	{
		DestroyAccel( WorldAccel );
		DestroyAccel( WorldMaskedAccel );
		for( INT i=0; i<MoverAccels.Num(); i++ )
			DestroyAccel( MoverAccels(i) );
		MoverAccels.Empty();
		TraceSerial = Trace.Serial;
		const FTraceGeometry& G = Trace.World;
		if( G.NumTris() || G.NumMasked() )
		{
			VkDeviceAddress Verts, Indices, Masked;
			UploadGeometry( this, G, Verts, Indices, Masked );
			INT Num = BottomGeometries( Verts, G.Verts.Num(), Indices, G.NumTris(), 0, 0, Geometries, Counts, MaskedGeometry );
			if( Num )
				AddBottomLevel( this, Builds, Geometries, Counts, Num, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, WorldAccel, 0 );
			Num = BottomGeometries( Verts, G.Verts.Num(), 0, 0, Masked, G.NumMasked(), Geometries, Counts, MaskedGeometry );
			if( Num )
				AddBottomLevel( this, Builds, Geometries, Counts, Num, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, WorldMaskedAccel, 0 );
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
		if( G.NumTris() || G.NumMasked() )
		{
			VkDeviceAddress Verts, Indices, Masked;
			UploadGeometry( this, G, Verts, Indices, Masked );
			INT Num = BottomGeometries( Verts, G.Verts.Num(), Indices, G.NumTris(), Masked, G.NumMasked(), Geometries, Counts, MaskedGeometry );
			AddBottomLevel( this, Builds, Geometries, Counts, Num, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, MoverAccels(i), 0 );
		}
	}
	if( Builds.Num() && Trace.Level )
	{
		VkDeviceSize MoverBytes = 0;
		for( INT i=0; i<MoverAccels.Num(); i++ )
			MoverBytes += MoverAccels(i).Size;
		debugf( NAME_Init, TEXT("Vulkan: ray-traced shadows' acceleration structures for %s: Bsp %i KB and %i KB masked, %i new movers, %i KB for all %i"),
			Trace.Level->GetPathName(), (INT)(WorldAccel.Size/1024), (INT)(WorldMaskedAccel.Size/1024), NewMovers, (INT)(MoverBytes/1024), MoverAccels.Num() );
	}

	// The meshes, all in the frame's memory: each refitted in the bottom
	// level its actor's mesh had last frame, if it has the same triangles,
	// or built; or left as it is, if its corners are where they were when
	// that was built (PLAN.md M93): most meshes of a frame are furniture,
	// or stand still. One left as it is after refits is built once more
	// first, since a refitted one is slower to trace. Those of meshes not
	// drawn for a while go first.
	ReleaseMeshAccels( 0 );
	VkDeviceAddress MeshVerts = 0, MeshIndices = 0, MeshMasked = 0;
	if( Trace.Meshes.Num() )
		UploadGeometry( this, Trace.MeshGeometry, MeshVerts, MeshIndices, MeshMasked );
	TArray<INT> MeshSlots( Trace.Meshes.Num() );
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
	{
		const FTraceMesh& M = Trace.Meshes(i);
		DWORD Crc = 0;
		if( M.NumTris )
			Crc = appMemCrc( &Trace.MeshGeometry.Indices(M.FirstTri*3), M.NumTris * 3 * sizeof(DWORD), Crc );
		if( M.NumMasked )
			Crc = appMemCrc( &Trace.MeshGeometry.MaskedIndices(M.FirstMasked*3), M.NumMasked * 3 * sizeof(DWORD), Crc );
		DWORD VertCrc = M.NumVerts ? appMemCrc( &Trace.MeshGeometry.Verts(M.FirstVert), M.NumVerts * sizeof(FVector), 0 ) : 0;
		INT Slot = INDEX_NONE;
		for( INT j=0; j<MeshAccels.Num() && Slot==INDEX_NONE; j++ )
		{
			const FVulkanMeshAccel& A = MeshAccels(j);
			if
			(	A.Actor==M.Actor
			&&	A.NumVerts==M.NumVerts
			&&	A.NumTris==M.NumTris
			&&	A.NumMasked==M.NumMasked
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
			A.NumMasked	= M.NumMasked;
			A.IndexCrc	= Crc;
		}
		FVulkanMeshAccel& A = MeshAccels(Slot);
		UBOOL Same	= A.Accel.Handle && A.VertCrc==VertCrc && !TraceRebuild;
		A.LastFrame	= TraceFrameCount;
		MeshSlots(i) = Slot;
		if( Same && A.Refits==0 )
			continue;
		UBOOL Refit = A.Accel.Handle && A.Refits<MESH_REFITS && !Same;
		A.Refits	= Refit ? A.Refits+1 : 0;
		A.VertCrc	= VertCrc;
		INT Num = BottomGeometries
		(
			MeshVerts + M.FirstVert*sizeof(FVector), M.NumVerts,
			MeshIndices + M.FirstTri*3*sizeof(DWORD), M.NumTris,
			MeshMasked + M.FirstMasked*3*sizeof(DWORD), M.NumMasked,
			Geometries, Counts, MaskedGeometry
		);
		AddBottomLevel
		(
			this, Builds, Geometries, Counts, Num,
			VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR|VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR, A.Accel, Refit
		);
	}

	// The lights the frame's shadows were traced from, now that its meshes
	// are known, and which of each light map's nothing stands in the way of.
	WriteTraceLights();
	WriteClearLights();

	// The instances: the Bsp, its masked triangles, the movers that are
	// shown, and the meshes; and with each, in the frame's table, its masked
	// triangles.
	INT MaxInstances = 2 + Trace.Movers.Num() + Trace.Meshes.Num();
	VkDeviceAddress InstanceAddress, TableAddress;
	TArray<VkAccelerationStructureInstanceKHR> Instances( MaxInstances );
	FVulkanTraceInstance* Table = (FVulkanTraceInstance*)AllocateTraceStream( MaxInstances * sizeof(FVulkanTraceInstance), 16, TableAddress );
	VkDeviceAddress NoTris = UploadMaskedTris( this, NULL, 0 );
	INT NumInstances = 0;
	if( WorldAccel.Handle )
	{
		SetInstanceTris( Table[NumInstances], 0, 0, NO_INSTANCE, NoTris );
		SetInstance( Instances(NumInstances++), WorldAccel, TRACEKIND_World, 0, TRACEMASK_World, NULL );
	}
	if( WorldMaskedAccel.Handle )
	{
		const FTraceGeometry& G = Trace.World;
		SetInstanceTris( Table[NumInstances], UploadMaskedTris(this, &G.Masked(0), G.NumMasked()), G.NumMasked(), 0, NoTris );
		SetInstance( Instances(NumInstances++), WorldMaskedAccel, TRACEKIND_World, 1, TRACEMASK_WorldMasked, NULL );
	}
	for( INT i=0; i<Trace.Movers.Num(); i++ )
	{
		const FTraceMover& T = Trace.Movers(i);
		if( !T.Visible || !MoverAccels(i).Handle )
			continue;
		const FTraceGeometry& G = T.Geometry;
		VkDeviceAddress Tris = G.NumMasked() ? UploadMaskedTris( this, &G.Masked(0), G.NumMasked() ) : NoTris;
		SetInstanceTris( Table[NumInstances], Tris, G.NumMasked(), G.NumTris() ? 1 : 0, NoTris );
		SetInstance( Instances(NumInstances++), MoverAccels(i), TRACEKIND_Mover, i, TRACEMASK_Mover, T.ToWorld );
	}
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
	{
		const FTraceMesh& M = Trace.Meshes(i);
		VkDeviceAddress Tris = M.NumMasked ? UploadMaskedTris( this, &Trace.MeshGeometry.Masked(M.FirstMasked), M.NumMasked ) : NoTris;
		SetInstanceTris( Table[NumInstances], Tris, M.NumMasked, M.NumTris ? 1 : 0, NoTris );
		SetInstance( Instances(NumInstances++), MeshAccels(MeshSlots(i)).Accel, TRACEKIND_Mesh, M.Instance, TRACEMASK_Mesh, NULL );
	}
	if( NumInstances==0 )
		SetInstanceTris( Table[0], 0, 0, NO_INSTANCE, NoTris );

	// The top level, made again with more room if it needs it, unless the
	// frame's draws have bound it already: then the meshes it has no room
	// for are left out, this frame only.
	SceneWanted = NumInstances;
	if( !TraceDrawsStarted )
		GrowSceneAccel( NumInstances );
	if( NumInstances>SceneCapacity )
	{
		if( !SceneShortLogged )
			debugf( NAME_Init, TEXT("Vulkan: a frame's acceleration structure had room for %i instances of %i; it has more from the next"), SceneCapacity, NumInstances );
		SceneShortLogged	= 1;
		NumInstances		= SceneCapacity;
	}

	// The top level is as it should be already if it was last built from
	// these very instances, and none of their bottom levels is built or
	// refitted this frame (PLAN.md M93): a frame in which nothing that
	// throws a shadow moved builds nothing.
	DWORD SceneCrc = NumInstances ? appMemCrc( &Instances(0), NumInstances * sizeof(VkAccelerationStructureInstanceKHR), 0 ) : 0;
	UBOOL SceneSame = !TraceRebuild && !Builds.Num() && SceneBuilt==NumInstances && SceneBuiltCrc==SceneCrc;
	InstanceAddress = 0;
	if( !SceneSame )
	{
		BYTE* Out = AllocateTraceStream( Max(NumInstances,1) * sizeof(VkAccelerationStructureInstanceKHR), 16, InstanceAddress );
		if( NumInstances )
			appMemcpy( Out, &Instances(0), NumInstances * sizeof(VkAccelerationStructureInstanceKHR) );
	}

	// The masks, and the frame's tables: the instances', and the masks',
	// with one that is opaque all over if there are none.
	UploadTraceMasks();
	VkDeviceAddress MasksAddress;
	INT NumMasks = Max( MaskOffsets.Num(), 1 );
	FVulkanTraceMask* Masks = (FVulkanTraceMask*)AllocateTraceStream( NumMasks * sizeof(FVulkanTraceMask) + sizeof(DWORD), 16, MasksAddress );
	DWORD* AllOpaque = (DWORD*)(Masks + NumMasks);
	*AllOpaque = 0xffffffff;
	for( INT i=0; i<NumMasks; i++ )
	{
		UBOOL Real = i<MaskOffsets.Num();
		VkDeviceAddress Bits = Real ? MaskAddress + MaskOffsets(i)*sizeof(DWORD) : MasksAddress + NumMasks*sizeof(FVulkanTraceMask);
		Masks[i].Bits[0]	= (DWORD)Bits;
		Masks[i].Bits[1]	= (DWORD)(Bits >> 32);
		Masks[i].USize		= Real ? Trace.Masks(i).USize : 1;
		Masks[i].VSize		= Real ? Trace.Masks(i).VSize : 1;
	}
	if( !TraceFrameRecord )
		TraceFrameRecord = (FVulkanTraceFrame*)AllocateTraceStream( sizeof(FVulkanTraceFrame), 16, TraceFrameAddress );
	TraceFrameRecord->Instances[0]	= (DWORD)TableAddress;
	TraceFrameRecord->Instances[1]	= (DWORD)(TableAddress >> 32);
	TraceFrameRecord->Masks[0]		= (DWORD)MasksAddress;
	TraceFrameRecord->Masks[1]		= (DWORD)(MasksAddress >> 32);
	TraceFrameRecord->NumInstances	= Max( NumInstances, 1 );
	TraceFrameRecord->NumMasks		= NumMasks;

	VkAccelerationStructureGeometryKHR SceneGeometry;
	VkAccelerationStructureBuildGeometryInfoKHR SceneInfo;
	TopLevelGeometry( InstanceAddress, SceneGeometry, SceneInfo );
	SceneInfo.dstAccelerationStructure = SceneAccel.Handle;
	VkAccelerationStructureBuildSizesInfoKHR SceneSizes = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
	uint32_t Capacity = SceneCapacity;
	vkGetAccelerationStructureBuildSizesKHR( Device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &SceneInfo, &Capacity, &SceneSizes );

	// Scratch for every build at once: the bottom levels', then the top's.
	VkDeviceSize ScratchNeeded = 0;
	for( INT i=0; i<Builds.Num(); i++ )
		ScratchNeeded += AlignSize( Builds.Scratch(i), ScratchAlignment );
	ScratchNeeded += AlignSize( SceneSizes.buildScratchSize, ScratchAlignment );
	if( ScratchNeeded>ScratchSize )
	{
		// (The frame in flight's builds may still be using the old one.)
		if( ScratchBuffer )
			RetireBuffer( ScratchBuffer, ScratchAllocation );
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
	if( SceneSame )
		return;
	SceneBuilt		= NumInstances;
	SceneBuiltCrc	= SceneCrc;
	BeginUploads();
	VkDeviceAddress Scratch = ScratchAddress;
	if( Builds.Num() )
	{
		TArray<const VkAccelerationStructureBuildRangeInfoKHR*> Ranges( Builds.Num() );
		for( INT i=0; i<Builds.Num(); i++ )
		{
			Builds.Infos(i).pGeometries					= &Builds.Geometries(Builds.First(i));
			Builds.Infos(i).scratchData.deviceAddress	= Scratch;
			Ranges(i)									= &Builds.Ranges(Builds.First(i));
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
	The light maps' shadows.
-----------------------------------------------------------------------------*/

//
// The frame's first draw with shadows is coming: the top level it traces is
// made now if it must be, with room for the instances the last frame had,
// and the frame's lights and tables are given their place in its memory.
//
void UVulkanRenderDevice::StartTraceDraws()
{
	guard(UVulkanRenderDevice::StartTraceDraws);
	GrowSceneAccel( SceneWanted );
	TraceLights = (FVulkanTraceLight*)AllocateTraceStream( Max(Trace.Lights.Num(),1) * sizeof(FVulkanTraceLight), 16, TraceLightsAddress );
	TraceFrameRecord = (FVulkanTraceFrame*)AllocateTraceStream( sizeof(FVulkanTraceFrame), 16, TraceFrameAddress );
	appMemzero( TraceFrameRecord, sizeof(FVulkanTraceFrame) );
	TraceDrawsStarted = 1;
	unguard;
}

//
// A light map is about to be drawn with shadows: its record, in the frame's
// memory, whose address the draws' constants take.
//
QWORD UVulkanRenderDevice::TraceSurfaceData( const FTraceSurface& S )
{
	guard(UVulkanRenderDevice::TraceSurfaceData);
	if( !TraceSet || !InFrame )
		return 0;
	if( !TraceDrawsStarted )
		StartTraceDraws();

	VkDeviceAddress Address;
	DWORD Size = sizeof(FVulkanTraceSurface) + S.NumLights * sizeof(DWORD);
	FVulkanTraceSurface* R = (FVulkanTraceSurface*)AllocateTraceStream( Size, 16, Address );
	const FTraceView& V = S.View;
	const FVector* Vectors[5] = { &V.Origin, &V.XAxis, &V.YAxis, &V.ZAxis, &S.Normal };
	FLOAT* Out[5] = { R->Origin, R->XAxis, R->YAxis, R->ZAxis, R->Normal };
	for( INT i=0; i<5; i++ )
	{
		Out[i][0] = Vectors[i]->X;
		Out[i][1] = Vectors[i]->Y;
		Out[i][2] = Vectors[i]->Z;
		Out[i][3] = 0.f;
	}
	R->XAxis[3]		= V.CenterX;
	R->YAxis[3]		= V.CenterY;
	R->ZAxis[3]		= V.ProjZ!=0.f ? 1.f/V.ProjZ : 0.f;
	R->Lights[0]	= (DWORD)TraceLightsAddress;
	R->Lights[1]	= (DWORD)(TraceLightsAddress >> 32);
	R->Ignore		= S.Mover!=INDEX_NONE ? ((DWORD)TRACEKIND_Mover << TRACEKIND_SHIFT) | (DWORD)S.Mover : NO_INSTANCE;
	R->NumLights	= S.NumLights;
	R->Debug		= TraceDebug | TraceFlags;
	R->FrameLights	= Trace.Lights.Num();
	R->Frame[0]		= (DWORD)TraceFrameAddress;
	R->Frame[1]		= (DWORD)(TraceFrameAddress >> 32);
	R->Masked		= S.Masked!=0;
	R->Bounce[0]	= S.Bounce.X;
	R->Bounce[1]	= S.Bounce.Y;
	R->Bounce[2]	= S.Bounce.Z;
	R->Bounce[3]	= 0.f;

	// Its lights: all traced, until the frame's meshes are known
	// (WriteClearLights).
	R->Traced		= S.NumLights;
	DWORD* Lights = (DWORD*)(R+1);
	for( INT i=0; i<S.NumLights; i++ )
		Lights[i] = (DWORD)S.Lights[i] | (S.Baked[i] ? TRACE_BAKED : 0);
	TraceSurfaceRecords.AddItem( R );
	TraceSurfaceAddresses.AddItem( Address );
	TraceSurfaceTraced.AddItem( S.NumLights );
	return Address;
	unguard;
}

//
// The frame's meshes are known, and with them which lights of each light
// map drawn in it nothing can stand in the way of (FTraceSurface::Clear):
// its record's lights are written again with that, and how many are left
// that a ray could take light from. The records are in the frame's memory,
// which is only ever written, so nothing is read back from them.
//
void UVulkanRenderDevice::WriteClearLights()
{
	guard(UVulkanRenderDevice::WriteClearLights);
	if( TraceSurfaceRecords.Num()!=Trace.Surfaces.Num() )
		return;
	for( INT s=0; s<TraceSurfaceRecords.Num(); s++ )
	{
		const FTraceSurface& S = Trace.Surfaces(s);
		if( !S.Clear )
			continue;
		FVulkanTraceSurface* R = (FVulkanTraceSurface*)TraceSurfaceRecords(s);
		DWORD* Lights = (DWORD*)(R+1);
		DWORD Traced = 0;
		for( INT i=0; i<S.NumLights; i++ )
		{
			UBOOL Clear = S.Baked[i] && (S.Clear & (1u<<i));
			Lights[i] = (DWORD)S.Lights[i] | (S.Baked[i] ? TRACE_BAKED : 0) | (Clear ? TRACE_CLEAR : 0);
			Traced += !Clear;
		}
		R->Traced = Traced;
		TraceSurfaceTraced(s) = Traced;
	}
	unguard;
}

//
// A mesh's texture is about to be drawn with shadows: its record, in the
// frame's memory, whose address the draws' constants take.
//
QWORD UVulkanRenderDevice::TraceActorData( const FTraceActorShadows& A )
{
	guard(UVulkanRenderDevice::TraceActorData);
	if( !TraceSet || !InFrame )
		return 0;
	if( !TraceDrawsStarted )
		StartTraceDraws();

	VkDeviceAddress Address;
	FVulkanTraceMesh* R = (FVulkanTraceMesh*)AllocateTraceStream( sizeof(FVulkanTraceMesh), 16, Address );
	appMemzero( R, sizeof(*R) );
	const FTraceView& V = A.View;
	const FVector* Vectors[4] = { &V.Origin, &V.XAxis, &V.YAxis, &V.ZAxis };
	FLOAT* Out[4] = { R->Origin, R->XAxis, R->YAxis, R->ZAxis };
	for( INT i=0; i<4; i++ )
	{
		Out[i][0] = Vectors[i]->X;
		Out[i][1] = Vectors[i]->Y;
		Out[i][2] = Vectors[i]->Z;
	}
	R->XAxis[3]		= V.CenterX;
	R->YAxis[3]		= V.CenterY;
	R->ZAxis[3]		= V.ProjZ!=0.f ? 1.f/V.ProjZ : 0.f;
	R->Lights[0]	= (DWORD)TraceLightsAddress;
	R->Lights[1]	= (DWORD)(TraceLightsAddress >> 32);
	R->Ignore		= A.Mesh!=INDEX_NONE ? ((DWORD)TRACEKIND_Mesh << TRACEKIND_SHIFT) | (DWORD)A.Mesh : NO_INSTANCE;
	DWORD NumLights	= Min( A.NumLights, TRACE_ACTOR_LIGHTS );
	R->NumLights	= NumLights;
	R->Bounce[0]	= A.Bounce.X;
	R->Bounce[1]	= A.Bounce.Y;
	R->Bounce[2]	= A.Bounce.Z;
	R->Debug		= TraceDebug | TraceFlags;
	R->FrameLights	= Trace.Lights.Num();
	R->Frame[0]		= (DWORD)TraceFrameAddress;
	R->Frame[1]		= (DWORD)(TraceFrameAddress >> 32);
	for( DWORD k=0; k<NumLights; k++ )
	{
		R->Light[k]		= A.Lights[k];
		R->Colors[k][0]	= A.Colors[k].X;
		R->Colors[k][1]	= A.Colors[k].Y;
		R->Colors[k][2]	= A.Colors[k].Z;
		R->Colors[k][3]	= A.Colors[k].W;
	}
	return Address;
	unguard;
}

//
// The frame's lights, for the light maps' and the meshes' shadows, once its
// meshes are known: each with what its own actor is in the top level, if it is there,
// since a light doesn't shadow itself (a lamp in its fitting, a glowing
// projectile).
//
void UVulkanRenderDevice::WriteTraceLights()
{
	guard(UVulkanRenderDevice::WriteTraceLights);
	if( !TraceLights )
		return;
	TMap<AActor*,DWORD> Instances;
	for( INT i=0; i<Trace.Movers.Num(); i++ )
		if( Trace.Movers(i).Visible )
			Instances.Set( Trace.Movers(i).Actor, ((DWORD)TRACEKIND_Mover << TRACEKIND_SHIFT) | (DWORD)i );
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
		Instances.Set( Trace.Meshes(i).Actor, ((DWORD)TRACEKIND_Mesh << TRACEKIND_SHIFT) | (DWORD)Trace.Meshes(i).Instance );
	for( INT i=0; i<Trace.Lights.Num(); i++ )
	{
		const FTraceLight& L = Trace.Lights(i);
		FVulkanTraceLight& Out = TraceLights[i];
		appMemzero( &Out, sizeof(Out) );

		// Those that flicker do it around this much of their light
		// (UnLight.cpp's Merge, with random numbers from 0 to 1): a ray a
		// pixel can't follow the flicker texel by texel.
		FLOAT Scale
		=	L.Effect==LE_TorchWaver		? 0.975f
		:	L.Effect==LE_FireWaver		? 0.9f
		:	L.Effect==LE_WateryShimmer	? 0.8f
		:	1.f;
		Out.Location[0]		= L.Location.X;
		Out.Location[1]		= L.Location.Y;
		Out.Location[2]		= L.Location.Z;
		Out.Location[3]		= L.Radius;
		Out.Color[0]		= L.Color.X * Scale;
		Out.Color[1]		= L.Color.Y * Scale;
		Out.Color[2]		= L.Color.Z * Scale;
		Out.Direction[0]	= L.Direction.X;
		Out.Direction[1]	= L.Direction.Y;
		Out.Direction[2]	= L.Direction.Z;
		Out.Direction[3]	= 1.f - L.Cone/256.f;
		Out.Effect			= L.Effect;
		Out.Phase			= L.Phase;
		DWORD* Own			= Instances.Find( L.Actor );
		Out.Ignore			= Own ? *Own : NO_INSTANCE;
		Out.Moves			= L.Kind==TRACELIGHT_Moving;
		if( i<Trace.LightRooms.Num() )
		{
			const FTraceLightRoom& Room = Trace.LightRooms(i);
			Out.RoomLo[0] = Room.Lo.X; Out.RoomLo[1] = Room.Lo.Y; Out.RoomLo[2] = Room.Lo.Z; Out.RoomLo[3] = TRACE_LIGHT_SIZE;
			Out.RoomHi[0] = Room.Hi.X; Out.RoomHi[1] = Room.Hi.Y; Out.RoomHi[2] = Room.Hi.Z;
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The frame.
-----------------------------------------------------------------------------*/

//
// The frame's scene is complete: its acceleration structures are built,
// its draws issued, now that which of them trace is known, and RTDEBUG
// drawn over them.
//
void UVulkanRenderDevice::TraceFrame()
{
	guard(UVulkanRenderDevice::TraceFrame);
	if( Trace.FrameTaken && TraceSet )
	{
		BuildTraceScene();
		IssueDraws();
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
	C.Frame[0]	= (DWORD)TraceFrameAddress;
	C.Frame[1]	= (DWORD)(TraceFrameAddress >> 32);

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
	TraceSetBound	= 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
