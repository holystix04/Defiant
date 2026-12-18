/*=============================================================================
	VulkanDrv.cpp: the Vulkan render device: its class, and how it draws a
	batch with the states the shared device asks for (see VulkanDrv.h and
	HardwareDrv.h).

	Select it with GameRenderDevice=VulkanDrv.VulkanRenderDevice.
=============================================================================*/

#include "VulkanDrv.h"

IMPLEMENT_PACKAGE(VulkanDrv);
IMPLEMENT_CLASS(UVulkanRenderDevice);

// What the options menu calls the device (UMenu's video page reads its
// ClassCaption), and the driver choice lists it as.
static FBuiltinLocalization VulkanCaption( TEXT("VulkanDrv"), TEXT("VulkanRenderDevice"), TEXT("ClassCaption"), TEXT("Vulkan") );

/*-----------------------------------------------------------------------------
	Construction.
-----------------------------------------------------------------------------*/

UVulkanRenderDevice::UVulkanRenderDevice()
{}

void UVulkanRenderDevice::StaticConstructor()
{
	guard(UVulkanRenderDevice::StaticConstructor);
	UHardwareRenderDevice::StaticConstructor();
	unguard;
}

const TCHAR* UVulkanRenderDevice::ApiName()
{
	return TEXT("Vulkan");
}

DWORD UVulkanRenderDevice::BlitFlag()
{
	return BLIT_Vulkan;
}

UBOOL UVulkanRenderDevice::DeviceStarted()
{
	return Device!=VK_NULL_HANDLE;
}

//
// Starts Vulkan on the viewport's window, which must have been made for it.
//
UBOOL UVulkanRenderDevice::StartDevice()
{
	guard(UVulkanRenderDevice::StartDevice);
	if( !(SDL_GetWindowFlags(Window) & SDL_WINDOW_VULKAN) )
	{
		debugf( NAME_Init, TEXT("Vulkan: the window wasn't made for Vulkan") );
		return 0;
	}
	return CreateDevice();
	unguard;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

//
// The frame's draws are kept as they come, and go into its commands at its
// end (IssueDraws).
//
void UVulkanRenderDevice::ClearDepth()
{
	guard(UVulkanRenderDevice::ClearDepth);
	FVulkanDraw& D = Draws( Draws.Add() );
	appMemzero( &D, sizeof(D) );
	D.ClearDepth = 1;
	unguard;
}

//
// What the draws that follow are drawn with.
//
void UVulkanRenderDevice::ApplyState( const FHardwareDrawState& S )
{
	guard(UVulkanRenderDevice::ApplyState);
	appMemzero( &DrawState, sizeof(DrawState) );
	DrawState.PipelineKey	= S.PipelineKey;
	DrawState.ZWrite		= S.ZWrite;
	DrawState.ZFunc			= S.ZFunc;
	DrawState.ZBias			= S.ZBias;
	for( INT i=0; i<2; i++ )
		DrawState.Sets[i] = GetTextureSet( (FVulkanTexture*)S.Textures[i], S.Samplers[i] );
	DrawState.Constants		= S.Constants;
	unguard;
}

//
// The batch, in the frame's memory, is one more of the frame's draws.
//
void UVulkanRenderDevice::DrawBatch( UBOOL Lines )
{
	guard(UVulkanRenderDevice::DrawBatch);
	FVulkanDraw& D = Draws( Draws.Add() );
	D = DrawState;
	BYTE* Verts = AllocateStream( NumBatchVerts * sizeof(FHardwareVertex), 16, D.VertexBuffer, D.VertexOffset );
	appMemcpy( Verts, &BatchVerts(0), NumBatchVerts * sizeof(FHardwareVertex) );
	BYTE* Indices = AllocateStream( NumBatchIndices * sizeof(DWORD), 4, D.IndexBuffer, D.IndexOffset );
	appMemcpy( Indices, &BatchIndices(0), NumBatchIndices * sizeof(DWORD) );
	D.NumIndices = NumBatchIndices;

	// A light map with shadows: which of the frame's, by its record, most
	// likely the last one asked for.
	D.Surface = INDEX_NONE;
	if( (D.PipelineKey & PIPELINE_Traced) && (D.Constants.Flags & SCENE_Shadows) )
	{
		QWORD Address = D.Constants.TraceData[0] | ((QWORD)D.Constants.TraceData[1] << 32);
		for( INT i=TraceSurfaceAddresses.Num()-1; i>=0 && D.Surface==INDEX_NONE; i-- )
			if( TraceSurfaceAddresses(i)==Address )
				D.Surface = i;
	}
	unguard;
}

//
// The frame's draws go into its commands, each binding what changed since
// the one before: the pipeline, the depth states, the textures and the
// constants, and for shadows, what they are traced against.
//
// A light map with shadows none of whose lights a ray could take light
// from this frame (PLAN.md M91), which is known only now that the frame's
// meshes are, is drawn as one without: the shader that traces gives it the
// light map as it is, and takes far longer to (M93). Not with ambient
// occlusion, which traces wherever there is light, nor under RTDEBUG's
// views.
//
void UVulkanRenderDevice::IssueDraws()
{
	guard(UVulkanRenderDevice::IssueDraws);
	UBOOL Untraced = !TraceAllTraced && !TraceDebug && !(TraceFlags & TRACEDEBUG_EveryRay);
	const FVulkanDraw* Last = NULL;
	FSceneConstants LastConstants;
	for( INT i=0; i<Draws.Num(); i++ )
	{
		FVulkanDraw& D = Draws(i);
		if( D.ClearDepth )
		{
			VkClearAttachment Clear = {};
			Clear.aspectMask					= VK_IMAGE_ASPECT_DEPTH_BIT;
			Clear.clearValue.depthStencil.depth	= 1.f;
			VkClearRect Rect = { { { 0, 0 }, { (DWORD)FrameX, (DWORD)FrameY } }, 0, 1 };
			vkCmdClearAttachments( DrawCommands, 1, &Clear, 1, &Rect );
			continue;
		}
		if
		(	Untraced
		&&	D.Surface!=INDEX_NONE
		&&	D.Surface<TraceSurfaceTraced.Num()
		&&	TraceSurfaceTraced(D.Surface)==0
		&&	!(D.Constants.Flags & SCENE_AO) )
		{
			D.PipelineKey			&= ~PIPELINE_Traced;
			D.Constants.Flags		&= ~(SCENE_Shadows|SCENE_SoftShadows);
			D.Constants.TraceData[0] = D.Constants.TraceData[1] = 0;
		}
		if( TraceEachQuery && (D.PipelineKey & PIPELINE_Traced) )
			D.PipelineKey |= PIPELINE_TracedEach;
		VkPipeline Pipeline = GetScenePipeline( D.PipelineKey );
		if( Pipeline!=BoundPipeline )
			vkCmdBindPipeline( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipeline );
		BoundPipeline = Pipeline;
		if( !Last || D.ZWrite!=Last->ZWrite )
			vkCmdSetDepthWriteEnable( DrawCommands, D.ZWrite );
		if( !Last || D.ZFunc!=Last->ZFunc )
			vkCmdSetDepthCompareOp( DrawCommands, (VkCompareOp)D.ZFunc );
		if( !Last || D.ZBias!=Last->ZBias )
		{
			// As the reference device took Direct3D 7's ZBIAS: as both the
			// constant and the slope of a polygon offset.
			vkCmdSetDepthBiasEnable( DrawCommands, D.ZBias!=0 );
			vkCmdSetDepthBias( DrawCommands, -(FLOAT)D.ZBias, 0.f, -(FLOAT)D.ZBias );
		}
		if( !Last || D.Sets[0]!=Last->Sets[0] || D.Sets[1]!=Last->Sets[1] )
			vkCmdBindDescriptorSets( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, SceneLayout, 0, 2, D.Sets, 0, NULL );
		if( (D.PipelineKey & PIPELINE_Traced) && !TraceSetBound )
		{
			// The top level the shadows are traced against, once a frame.
			vkCmdBindDescriptorSets( DrawCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, SceneLayout, 2, 1, &TraceSet, 0, NULL );
			TraceSetBound = 1;
		}
		if( !Last || appMemcmp(&D.Constants, &LastConstants, sizeof(D.Constants))!=0 )
			vkCmdPushConstants( DrawCommands, SceneLayout, VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(D.Constants), &D.Constants );
		VkDeviceSize Offset = D.VertexOffset;
		vkCmdBindVertexBuffers( DrawCommands, 0, 1, &D.VertexBuffer, &Offset );
		vkCmdBindIndexBuffer( DrawCommands, D.IndexBuffer, D.IndexOffset, VK_INDEX_TYPE_UINT32 );
		vkCmdDrawIndexed( DrawCommands, D.NumIndices, 1, 0, 0, 0 );
		Last			= &D;
		LastConstants	= D.Constants;
	}
	Draws.Empty( Draws.Num() );
	unguard;
}

//
// The last frame, copied to memory the CPU reads.
//
UBOOL UVulkanRenderDevice::ReadFrame( TArray<DWORD>& Pixels )
{
	guard(UVulkanRenderDevice::ReadFrame);
	WaitForFrame();
	VkBufferCreateInfo BufferInfo = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	BufferInfo.size		= FrameX * FrameY * 4;
	BufferInfo.usage	= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	VmaAllocationCreateInfo AllocInfo = {};
	AllocInfo.usage	= VMA_MEMORY_USAGE_AUTO;
	AllocInfo.flags	= VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT|VMA_ALLOCATION_CREATE_MAPPED_BIT;
	VkBuffer Buffer;
	VmaAllocation Allocation;
	VmaAllocationInfo Result;
	if( !Check( vmaCreateBuffer(Allocator, &BufferInfo, &AllocInfo, &Buffer, &Allocation, &Result), TEXT("vmaCreateBuffer") ) )
		return 0;
	VkCommandBufferBeginInfo Begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	Begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer( OneTimeCommands, &Begin );
	Barrier
	(
		OneTimeCommands, ColorImage, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_NONE,
		VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT
	);
	VkBufferImageCopy Copy = {};
	Copy.imageSubresource.aspectMask	= VK_IMAGE_ASPECT_COLOR_BIT;
	Copy.imageSubresource.layerCount	= 1;
	Copy.imageExtent					= { (DWORD)FrameX, (DWORD)FrameY, 1 };
	vkCmdCopyImageToBuffer( OneTimeCommands, ColorImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, Buffer, 1, &Copy );
	Barrier
	(
		OneTimeCommands, ColorImage, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_NONE,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_NONE
	);
	VkMemoryBarrier2 HostRead = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	HostRead.srcStageMask	= VK_PIPELINE_STAGE_2_COPY_BIT;
	HostRead.srcAccessMask	= VK_ACCESS_2_TRANSFER_WRITE_BIT;
	HostRead.dstStageMask	= VK_PIPELINE_STAGE_2_HOST_BIT;
	HostRead.dstAccessMask	= VK_ACCESS_2_HOST_READ_BIT;
	VkDependencyInfo Dependency = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	Dependency.memoryBarrierCount	= 1;
	Dependency.pMemoryBarriers		= &HostRead;
	vkCmdPipelineBarrier2( OneTimeCommands, &Dependency );
	vkEndCommandBuffer( OneTimeCommands );
	VkCommandBufferSubmitInfo Commands = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	Commands.commandBuffer = OneTimeCommands;
	VkSubmitInfo2 Submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	Submit.commandBufferInfoCount	= 1;
	Submit.pCommandBufferInfos		= &Commands;
	UBOOL Read = 0;
	if( Check( vkQueueSubmit2(Queue, 1, &Submit, FrameFence), TEXT("vkQueueSubmit2") ) )
	{
		vkWaitForFences( Device, 1, &FrameFence, VK_TRUE, UINT64_MAX );
		vkResetFences( Device, 1, &FrameFence );
		vkResetCommandBuffer( OneTimeCommands, 0 );
		vmaInvalidateAllocation( Allocator, Allocation, 0, VK_WHOLE_SIZE );
		Pixels.Empty( FrameX * FrameY );
		Pixels.Add( FrameX * FrameY );
		appMemcpy( &Pixels(0), Result.pMappedData, FrameX * FrameY * 4 );
		Read = 1;
	}
	vmaDestroyBuffer( Allocator, Buffer, Allocation );
	return Read;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
