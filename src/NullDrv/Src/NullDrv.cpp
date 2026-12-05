/*=============================================================================
	NullDrv.cpp: the null render device (PLAN.md M13).

	It accepts every call and draws nothing, for runs without a screen: a
	dedicated server, or a test that only needs the game's state. Select it
	with GameRenderDevice=NullDrv.NullRenderDevice. The viewport keeps its
	window; ReadPixels gives black.
=============================================================================*/

#include "Engine.h"
#include "UnRender.h"

IMPLEMENT_PACKAGE(NullDrv);

class UNullRenderDevice : public URenderDevice
{
	DECLARE_CLASS(UNullRenderDevice,URenderDevice,CLASS_Config,NullDrv)

	void StaticConstructor()
	{
		guard(UNullRenderDevice::StaticConstructor);
		SpanBased			= 0;
		FullscreenOnly		= 0;
		SupportsFogMaps		= 1;
		SupportsDistanceFog	= 0;
		unguard;
	}

	// URenderDevice interface.
	UBOOL Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
	{
		guard(UNullRenderDevice::Init);
		Viewport = InViewport;
		debugf( NAME_Init, TEXT("Null render device: nothing is drawn") );
		return SetRes( NewX, NewY, NewColorBytes, Fullscreen );
		unguard;
	}
	UBOOL SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
	{
		guard(UNullRenderDevice::SetRes);
		// The window, at the size asked for; nothing draws into it.
		return Viewport->ResizeViewport( Fullscreen ? BLIT_Fullscreen : 0, NewX, NewY, NewColorBytes );
		unguard;
	}
	void Exit() {}
	void Flush() {}
	void Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
	{
		if( HitSize )
			*HitSize = 0;
	}
	void Unlock( UBOOL Blit ) {}
	void DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet ) {}
	void DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span ) {}
	void DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, class FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags ) {}
	void Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 ) {}
	void Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z ) {}
	void ClearZ( FSceneNode* Frame ) {}
	void PushHit( const BYTE* Data, INT Count ) {}
	void PopHit( INT Count, UBOOL bForce ) {}
	void GetStats( TCHAR* Result )
	{
		*Result = 0;
	}
	void ReadPixels( FColor* Pixels, INT BitCount )
	{
		appMemzero( Pixels, Viewport->SizeX * Viewport->SizeY * sizeof(FColor) );
	}
	void SetFogActive( UBOOL bActive, UBOOL bBlack ) {}
	UBOOL SetFogDistance( FLOAT Distance, FColor Color )
	{
		return 0;
	}
	UBOOL SetBlendRatio( FLOAT Ratio )
	{
		return 1;
	}
	UBOOL SetDepthBias( FLOAT Bias )
	{
		return 0;
	}
	UBOOL SetZBufferTest( EZBufferTest Test )
	{
		return 1;
	}
};

IMPLEMENT_CLASS(UNullRenderDevice);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
