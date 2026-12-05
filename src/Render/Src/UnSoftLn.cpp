/*=============================================================================
	UnSoftLn.cpp: projection, and the line drawings made of lines.
=============================================================================*/

#include "Render.h"

/*-----------------------------------------------------------------------------
	Projection.
-----------------------------------------------------------------------------*/

// Where a point of the world is on the screen. Scale gets the size of one
// world unit there in pixels. Returns whether the point is in view: always
// in an orthogonal one, in front of the viewer in perspective.
UBOOL URender::Project( FSceneNode* Frame, const FVector& V, FLOAT& ScreenX, FLOAT& ScreenY, FLOAT* Scale )
{
	guard(URender::Project);
	FVector Temp = V - Frame->Coords.Origin;
	if( Frame->Viewport->Actor->RendMap==REN_OrthXY )
	{
		ScreenX = +Temp.X / Frame->Zoom + Frame->FX2;
		ScreenY = +Temp.Y / Frame->Zoom + Frame->FY2;
	}
	else if( Frame->Viewport->Actor->RendMap==REN_OrthXZ )
	{
		ScreenX = +Temp.X / Frame->Zoom + Frame->FX2;
		ScreenY = -Temp.Z / Frame->Zoom + Frame->FY2;
	}
	else if( Frame->Viewport->Actor->RendMap==REN_OrthYZ )
	{
		ScreenX = +Temp.Y / Frame->Zoom + Frame->FX2;
		ScreenY = -Temp.Z / Frame->Zoom + Frame->FY2;
	}
	else
	{
		Temp     = Temp.TransformVectorBy( Frame->Coords );
		FLOAT Z  = Temp.Z;
		if( Abs(Z)<0.01 )
			Z += 0.02;
		FLOAT RZ = Frame->Proj.Z / Z;
		ScreenX  = Temp.X * RZ + Frame->FX2;
		ScreenY  = Temp.Y * RZ + Frame->FY2;
		if( Scale )
			*Scale = RZ;
		return Z > 1.0;
	}
	if( Scale )
		*Scale = 1.0/Frame->Zoom;
	return 1;
	unguard;
}

// The world location behind a place on the screen. An orthogonal view knows
// two of its coordinates (the third is 0); a perspective one gives the
// viewer's location and returns 0.
UBOOL URender::Deproject( FSceneNode* Frame, INT ScreenX, INT ScreenY, FVector& V )
{
	guard(URender::Deproject);
	FVector Origin = Frame->Coords.Origin;
	FLOAT   SX     = (FLOAT)ScreenX - Frame->FX2;
	FLOAT   SY     = (FLOAT)ScreenY - Frame->FY2;

	switch( Frame->Viewport->Actor->RendMap )
	{
		case REN_OrthXY:
			V.X = +SX * Frame->Zoom + Origin.X;
			V.Y = +SY * Frame->Zoom + Origin.Y;
			V.Z = 0;
			return 1;
		case REN_OrthXZ:
			V.X = +SX * Frame->Zoom + Origin.X;
			V.Y = 0;
			V.Z = -SY * Frame->Zoom + Origin.Z;
			return 1;
		case REN_OrthYZ:
			V.X = 0;
			V.Y = +SX * Frame->Zoom + Origin.Y;
			V.Z = -SY * Frame->Zoom + Origin.Z;
			return 1;
		default:
			V = Origin;
			return 0;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Circle.
-----------------------------------------------------------------------------*/

// Draws a circle that faces the viewer, with more lines the larger it is.
void URender::DrawCircle( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector& Location, FLOAT Radius )
{
	guard(URender::DrawCircle);
	FVector A = Frame->Coords.XAxis;
	FVector B = Frame->Coords.YAxis;

	INT Subdivide = 8;
	for( FLOAT Thresh = Frame->Viewport->Actor->OrthoZoom/Radius; Thresh<2048.f && Subdivide<256; Thresh*=2, Subdivide*=2 );

	FLOAT   F          = 0.0;
	FLOAT   AngleDelta = 2.0 * PI / Subdivide;
	FVector P1         = Location + Radius * (A * appCos(F) + B * appSin(F));
	for( INT i=0; i<Subdivide; i++ )
	{
		F         += AngleDelta;
		FVector P2 = Location + Radius * (A * appCos(F) + B * appSin(F));
		Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LineFlags, P1, P2 );
		P1         = P2;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Box.
-----------------------------------------------------------------------------*/

// Draws a box's outline as an orthogonal view sees it.
void URender::DrawBox( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector Min, FVector Max )
{
	guard(URender::DrawBox);
	FVector A,B;
	FVector C = Min + Max;
	if( Frame->Viewport->Actor->RendMap==REN_OrthXY )
	{
		A = FVector( Max.X-Min.X, 0, 0 );
		B = FVector( 0, Max.Y-Min.Y, 0 );
	}
	else if( Frame->Viewport->Actor->RendMap==REN_OrthXZ )
	{
		A = FVector( Max.X-Min.X, 0, 0 );
		B = FVector( 0, 0, Max.Z-Min.Z );
	}
	else
	{
		A = FVector( 0, Max.Y-Min.Y, 0 );
		B = FVector( 0, 0, Max.Z-Min.Z );
	}
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LineFlags, (C+A+B)/2.f, (C+A-B)/2.f );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LineFlags, (C-A+B)/2.f, (C-A-B)/2.f );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LineFlags, (C+A+B)/2.f, (C-A+B)/2.f );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LineFlags, (C+A-B)/2.f, (C-A-B)/2.f );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
