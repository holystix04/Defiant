/*=============================================================================
	D3D12Drv.cpp: the Direct3D 12 render device: its class, and how it draws
	a batch with the states the shared device asks for (see D3D12Drv.h and
	HardwareDrv.h).

	Select it with GameRenderDevice=D3D12Drv.D3D12RenderDevice, or in the
	options menu: Video, Change.
=============================================================================*/

#include "D3D12Drv.h"

IMPLEMENT_PACKAGE(D3D12Drv);
IMPLEMENT_CLASS(UD3D12RenderDevice);

// What the options menu calls the device (UMenu's video page reads its
// ClassCaption), and the driver choice lists it as.
static FBuiltinLocalization D3D12Caption( TEXT("D3D12Drv"), TEXT("D3D12RenderDevice"), TEXT("ClassCaption"), TEXT("Direct3D 12") );

/*-----------------------------------------------------------------------------
	Construction.
-----------------------------------------------------------------------------*/

UD3D12RenderDevice::UD3D12RenderDevice()
{}

void UD3D12RenderDevice::StaticConstructor()
{
	guard(UD3D12RenderDevice::StaticConstructor);
	UHardwareRenderDevice::StaticConstructor();
	unguard;
}

const TCHAR* UD3D12RenderDevice::ApiName()
{
	return TEXT("Direct3D 12");
}

DWORD UD3D12RenderDevice::BlitFlag()
{
	return BLIT_D3D12;
}

UBOOL UD3D12RenderDevice::DeviceStarted()
{
	return Device!=NULL;
}

UBOOL UD3D12RenderDevice::StartDevice()
{
	guard(UD3D12RenderDevice::StartDevice);
	return CreateDevice();
	unguard;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

void UD3D12RenderDevice::ClearDepth()
{
	guard(UD3D12RenderDevice::ClearDepth);
	DrawCommands->ClearDepthStencilView( DsvHeap->GetCPUDescriptorHandleForHeapStart(), D3D12_CLEAR_FLAG_DEPTH, 1.f, 0, 0, NULL );
	unguard;
}

//
// Sets what changed: the pipeline state (the blending and the depth
// states, which Direct3D 12 keeps there), the topology, the textures and
// their samplers, and the constants.
//
void UD3D12RenderDevice::ApplyState( const FHardwareDrawState& S )
{
	guard(UD3D12RenderDevice::ApplyState);
	DWORD Key
	=	S.PipelineKey
	|	(S.ZWrite ? 1<<16 : 0)
	|	((S.ZFunc & 7) << 17)
	|	(Clamp(S.ZBias,0,31) << 20);
	ID3D12PipelineState* Pipeline = GetScenePipeline( Key );
	if( Pipeline!=BoundPipeline )
		DrawCommands->SetPipelineState( Pipeline );
	BoundPipeline = Pipeline;
	if( !BatchStateValid || (S.PipelineKey & 1)!=(BatchState.PipelineKey & 1) )
		DrawCommands->IASetPrimitiveTopology( (S.PipelineKey & 1) ? D3D_PRIMITIVE_TOPOLOGY_LINELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	for( INT i=0; i<2; i++ )
	{
		if( !BatchStateValid || S.Textures[i]!=BatchState.Textures[i] )
			DrawCommands->SetGraphicsRootDescriptorTable( 1+2*i, GpuHandle(SrvHeap, SrvSize, ((FD3D12Texture*)S.Textures[i])->Srv) );
		if( !BatchStateValid || S.Samplers[i]!=BatchState.Samplers[i] )
			DrawCommands->SetGraphicsRootDescriptorTable( 2+2*i, GpuHandle(SamplerHeap, SamplerSize, S.Samplers[i]) );
	}
	if( !BatchStateValid || appMemcmp(&S.Constants, &BatchState.Constants, sizeof(S.Constants))!=0 )
		DrawCommands->SetGraphicsRoot32BitConstants( 0, sizeof(S.Constants)/4, &S.Constants, 0 );
	unguard;
}

//
// Draws the batch, from the frame's memory.
//
void UD3D12RenderDevice::DrawBatch( UBOOL Lines )
{
	guard(UD3D12RenderDevice::DrawBatch);
	ID3D12Resource *VertexBuffer, *IndexBuffer;
	DWORD VertexOffset, IndexOffset;
	DWORD VertexSize = NumBatchVerts * sizeof(FHardwareVertex), IndexSize = NumBatchIndices * sizeof(DWORD);
	appMemcpy( AllocateStream( VertexSize, 16, VertexBuffer, VertexOffset ), &BatchVerts(0), VertexSize );
	appMemcpy( AllocateStream( IndexSize, 4, IndexBuffer, IndexOffset ), &BatchIndices(0), IndexSize );
	D3D12_VERTEX_BUFFER_VIEW Vertices = { VertexBuffer->GetGPUVirtualAddress() + VertexOffset, VertexSize, sizeof(FHardwareVertex) };
	D3D12_INDEX_BUFFER_VIEW Indices = { IndexBuffer->GetGPUVirtualAddress() + IndexOffset, IndexSize, DXGI_FORMAT_R32_UINT };
	DrawCommands->IASetVertexBuffers( 0, 1, &Vertices );
	DrawCommands->IASetIndexBuffer( &Indices );
	DrawCommands->DrawIndexedInstanced( NumBatchIndices, 1, 0, 0, 0 );
	unguard;
}

//
// The last frame, copied to memory the CPU reads.
//
UBOOL UD3D12RenderDevice::ReadFrame( TArray<DWORD>& Pixels )
{
	guard(UD3D12RenderDevice::ReadFrame);
	WaitForFrame();
	UINT Pitch = Align( FrameX*4, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT );
	ID3D12Resource* Buffer = CreateBuffer( D3D12_HEAP_TYPE_READBACK, (UINT64)Pitch * FrameY, D3D12_RESOURCE_STATE_COPY_DEST );
	if( !Buffer )
		return 0;
	OneTimeAllocator->Reset();
	OneTimeCommands->Reset( OneTimeAllocator, NULL );
	Transition( OneTimeCommands, ColorImage, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE );
	D3D12_TEXTURE_COPY_LOCATION Dest = {};
	Dest.pResource							= Buffer;
	Dest.Type								= D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	Dest.PlacedFootprint.Footprint.Format	= DXGI_FORMAT_B8G8R8A8_UNORM;
	Dest.PlacedFootprint.Footprint.Width	= FrameX;
	Dest.PlacedFootprint.Footprint.Height	= FrameY;
	Dest.PlacedFootprint.Footprint.Depth	= 1;
	Dest.PlacedFootprint.Footprint.RowPitch	= Pitch;
	D3D12_TEXTURE_COPY_LOCATION Source = {};
	Source.pResource		= ColorImage;
	Source.Type				= D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	Source.SubresourceIndex	= 0;
	OneTimeCommands->CopyTextureRegion( &Dest, 0, 0, 0, &Source, NULL );
	Transition( OneTimeCommands, ColorImage, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
	OneTimeCommands->Close();
	ID3D12CommandList* Lists[] = { OneTimeCommands };
	Queue->ExecuteCommandLists( 1, Lists );
	WaitIdle();

	UBOOL Read = 0;
	BYTE* Data = NULL;
	D3D12_RANGE Range = { 0, (SIZE_T)Pitch * FrameY };
	if( Check( Buffer->Map(0, &Range, (void**)&Data), TEXT("Map") ) )
	{
		Pixels.Empty( FrameX * FrameY );
		Pixels.Add( FrameX * FrameY );
		for( INT Y=0; Y<FrameY; Y++ )
			appMemcpy( &Pixels(Y*FrameX), Data + (SIZE_T)Y*Pitch, FrameX*4 );
		D3D12_RANGE Written = { 0, 0 };
		Buffer->Unmap( 0, &Written );
		Read = 1;
	}
	Buffer->Release();
	return Read;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
