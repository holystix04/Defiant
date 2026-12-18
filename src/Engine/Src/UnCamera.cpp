/*=============================================================================
	UnCamera.cpp: Viewports, scene frames and the generic render device.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"
#include "UnNet.h"

// PNG screenshots (DumpScreen), written through the file manager.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

/*-----------------------------------------------------------------------------
	URenderDevice.
-----------------------------------------------------------------------------*/

#define LINE_NEAR_CLIP_Z 1.0

//
// Register the configurable properties.
//
void URenderDevice::StaticConstructor()
{
	guard(URenderDevice::StaticConstructor);

	new(GetClass(),TEXT("VolumetricLighting"),RF_Public)UBoolProperty(CPP_PROPERTY(VolumetricLighting), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("ShinySurfaces"),     RF_Public)UBoolProperty(CPP_PROPERTY(ShinySurfaces     ), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("Coronas"),           RF_Public)UBoolProperty(CPP_PROPERTY(Coronas           ), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("HighDetailActors"),  RF_Public)UBoolProperty(CPP_PROPERTY(HighDetailActors  ), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("Description"),       RF_Public)UStrProperty(CPP_PROPERTY(Description        ), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("DescFlags"),         RF_Public)UIntProperty(CPP_PROPERTY(DescFlags          ), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("DetailTextures"),    RF_Public)UBoolProperty(CPP_PROPERTY(DetailTextures    ), TEXT("Client"), CPF_Config );

	DecompFormat = TEXF_P8;

	unguard;
}

//
// Clip a line to the frame and draw it.
//
void URenderDevice::Draw2DClippedLine
(
	FSceneNode*		Frame,
	FPlane			Color,
	DWORD			LineFlags,
	FVector			P1,
	FVector			P2
)
{
	guard(URenderDevice::Draw2DClippedLine);

	// Left and right.
	if( P1.X > P2.X )
		Exchange( P1, P2 );
	if( P2.X<0 || P1.X>Frame->FX )
		return;
	if( P1.X<0 )
	{
		if( Abs(P2.X-P1.X)<0.001 )
			return;
		P1.Y += (0-P1.X)*(P2.Y-P1.Y)/(P2.X-P1.X);
		P1.X  = 0;
	}
	if( P2.X>=Frame->FX )
	{
		if( Abs(P2.X-P1.X)<0.001 )
			return;
		P2.Y += ((Frame->FX-1.0)-P2.X)*(P2.Y-P1.Y)/(P2.X-P1.X);
		P2.X  = Frame->FX-1.0;
	}

	// Top and bottom.
	if( P1.Y > P2.Y )
		Exchange( P1, P2 );
	if( P2.Y < 0 || P1.Y > Frame->FY )
		return;
	if( P1.Y < 0 )
	{
		if( Abs(P2.Y-P1.Y)<0.001 )
			return;
		P1.X += (0-P1.Y)*(P2.X-P1.X)/(P2.Y-P1.Y);
		P1.Y  = 0;
	}
	if( P2.Y >= Frame->FY )
	{
		if( Abs(P2.Y-P1.Y)<0.001 )
			return;
		P2.X += ((Frame->FY-1.0)-P2.Y)*(P2.X-P1.X)/(P2.Y-P1.Y);
		P2.Y  = Frame->FY-1.0;
	}

	// Rounding may have left a point just outside.
	ClipFloatFromZero(P1.X,Frame->FX);
	ClipFloatFromZero(P2.X,Frame->FX);
	ClipFloatFromZero(P1.Y,Frame->FY);
	ClipFloatFromZero(P2.Y,Frame->FY);

	Draw2DLine( Frame, Color, LineFlags, P1, P2 );

	unguard;
}

UBOOL URenderDevice::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UVRenderDevice::Exec);

	if( ParseCommand(&Cmd,TEXT("GetDetailTextures")) )
	{
		Ar.Logf( TEXT("%i"), DetailTextures );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("ToggleDetailTextures")) )
	{
		DetailTextures ^= 1;
		SaveConfig();
		return 1;
	}
	else
		return 0;

	unguard;
}

//
// Transform a line to the screen, clip it and draw it.
//
void URenderDevice::Draw3DLine
(
	FSceneNode*		Frame,
	FPlane			Color,
	DWORD			LineFlags,
	FVector			P1,
	FVector			P2
)
{
	guard(URenderDevice::Draw3DLine);
	FLOAT SX2 = Frame->FX2;
	FLOAT SY2 = Frame->FY2;

	// Transform.
	P1 = P1.TransformPointBy( Frame->Coords );
	P2 = P2.TransformPointBy( Frame->Coords );
	if( Frame->Viewport->IsOrtho() )
	{
		// Zoom.
		P1 = P1 / Frame->Zoom + FVector( SX2, SY2, 0 );
		P2 = P2 / Frame->Zoom + FVector( SX2, SY2, 0 );

		// A line seen end on is a point.
		if( Abs(P2.X-P1.X)+Abs(P1.Y-P2.Y)<0.2 )
		{
			if( Frame->Viewport->Actor->OrthoZoom < ORTHO_LOW_DETAIL )
				Draw2DPoint( Frame, Color, LINE_None, P1.X-1, P1.Y-1, P1.X+1, P1.Y+1, 1.f );
			return;
		}
	}
	else
	{
		// Nothing to draw if the ends meet.
		FVector D = P2-P1;
		if( D.SizeSquared() < Square(0.01) )
			return;

		// Clip to the near plane.
		if( P1.Z <= LINE_NEAR_CLIP_Z )
		{
			if( P2.Z<(LINE_NEAR_CLIP_Z-0.01) )
				return;
			P1.X +=  (LINE_NEAR_CLIP_Z-P1.Z) * D.X/D.Z;
			P1.Y +=  (LINE_NEAR_CLIP_Z-P1.Z) * D.Y/D.Z;
			P1.Z  =  (LINE_NEAR_CLIP_Z);
		}
		else if( P2.Z<(LINE_NEAR_CLIP_Z-0.01) )
		{
			P2.X += (LINE_NEAR_CLIP_Z-P2.Z) * D.X/D.Z;
			P2.Y += (LINE_NEAR_CLIP_Z-P2.Z) * D.Y/D.Z;
			P2.Z =  (LINE_NEAR_CLIP_Z);
		}

		// Perspective.
		P1.Z = 1.0/P1.Z; P1.X = P1.X * Frame->Proj.Z * P1.Z + SX2; P1.Y = P1.Y * Frame->Proj.Z * P1.Z + SY2;
		P2.Z = 1.0/P2.Z; P2.X = P2.X * Frame->Proj.Z * P2.Z + SX2; P2.Y = P2.Y * Frame->Proj.Z * P2.Z + SY2;
	}

	Draw2DClippedLine( Frame, Color, LineFlags, P1, P2 );

	unguard;
}

/*-----------------------------------------------------------------------------
	UViewport.
-----------------------------------------------------------------------------*/

void UViewport::Serialize( FArchive& Ar )
{
	guard(UViewport::Serialize);
	Super::Serialize( Ar );
	Ar << Console << MiscRes << Canvas << RenDev << Input;
	unguard;
}
void* UViewport::GetServer()
{
	guard(UViewport::GetServer);
	return NULL;
	unguard;
}
IMPLEMENT_CLASS(UViewport);

/*-----------------------------------------------------------------------------
	Dragging.
-----------------------------------------------------------------------------*/

//
// Start or stop dragging the mouse. Returns whether it was dragged before.
//
UBOOL UViewport::SetDrag( UBOOL NewDrag )
{
	guard(UViewport::SetDrag);
	UBOOL Result = Dragging;
	Dragging = NewDrag;
	if( GIsRunning )
	{
		if( Dragging && !Result )
		{
			// The first button went down.
			GetOuterUClient()->Engine->MouseDelta( this, MOUSE_FirstHit, 0, 0 );
		}
		else if( Result && !Dragging )
		{
			// The last button went up.
			GetOuterUClient()->Engine->MouseDelta( this, MOUSE_LastRelease, 0, 0 );
		}
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Scene frames.
-----------------------------------------------------------------------------*/

//
// Set up the frame's coordinates for a view.
//
void FSceneNode::ComputeRenderCoords( FVector& Location, FRotator& Rotation )
{
	guard(UViewport::ComputeRenderCoords);
	check(Viewport->Actor);
	Coords =
	(	Viewport->Actor->RendMap==REN_OrthXY ? FCoords(FVector(0,0,0),FVector(+1,0,0),FVector(0,+1,0),FVector(0,0,+1))
	:	Viewport->Actor->RendMap==REN_OrthXZ ? FCoords(FVector(0,0,0),FVector(+1,0,0),FVector(0,0,-1),FVector(0,+1,0))
	:	Viewport->Actor->RendMap==REN_OrthYZ ? FCoords(FVector(0,0,0),FVector(0,+1,0),FVector(0,0,-1),FVector(+1,0,0))
	:								           GMath.ViewCoords / Rotation) / Location;
	Uncoords = Coords.Transpose();
	ComputeRenderSize();
	unguard;
}

//
// The tangent of half the horizontal field of view. The player's FovAngle
// is horizontal, so a frame wider than 4:3 would show less above and below
// than the game was made for. With HorPlusFOV it shows what a 4:3 frame of
// its height shows, and more at the sides. That goes for the views of the
// world, and whatever has the viewport's shape: the mirrors and warp
// zones in them, the console's smaller view. A view the script draws in a
// box of another shape (an item, a portrait) keeps the angle the script
// gave it.
//
DOUBLE FSceneNode::ProjectionTan()
{
	DOUBLE Tan = appTan( Viewport->Actor->FovAngle * PI/360.0 );
	UClient* Client = Viewport->GetOuterUClient();
	if
	(	Client
	&&	Client->HorPlusFOV
	&&	FX*3.f > FY*4.f
	&&	Viewport->SizeX>0 && Viewport->SizeY>0
	&&	Abs( FX*Viewport->SizeY - FY*Viewport->SizeX ) <= 0.01f * FY*Viewport->SizeX )
	{
		Tan *= (FX*3.0) / (FY*4.0);
	}
	return Tan;
}

//
// Precompute what depends on the frame's size and field of view.
//
void FSceneNode::ComputeRenderSize()
{
	guard(FSceneNode::ComputeRenderSize);

	FX 			= (FLOAT)X;
	FY 			= (FLOAT)Y;
	FX2			= FX * 0.5;
	FY2			= FY * 0.5;
	FX15		= (FX+1.0001) * 0.5;
	FY15		= (FY+1.0001) * 0.5;
	Proj		= FVector( 0.5-0.5*FX, 0.5-0.5*FY, 0.5*FX / ProjectionTan() );
	RProj		= FVector( 1/Proj.X, 1/Proj.Y, 1/Proj.Z );
	Zoom 		= Viewport->Actor->OrthoZoom / (FX * 15.0);
	PrjXM		= (0  - FX2)*(-RProj.Z);
	PrjXP		= (FX - FX2)*(+RProj.Z);
	PrjYM		= (0  - FY2)*(-RProj.Z);
	PrjYP		= (FY - FY2)*(+RProj.Z);

	// The view's edges and sides, and its corners on the far plane.
	FLOAT TempSigns[2]={-1.f,+1.f};
	for( INT i=0; i<2; i++ )
	{
		for( INT j=0; j<2; j++ )
		{
			FVector& Side   = ViewSides[i*2+j];
			FVector& Corner = FarCorners[i*2+j];
			Side    = Corner = FVector(TempSigns[i] * FX2, TempSigns[j] * FY2, Proj.Z).UnsafeNormal();
			Side    = Side.TransformVectorBy(Uncoords);
			Corner *= -FarPlane.W / Max(Corner.Z,0.75f);
			Corner  = Corner.TransformPointBy(Uncoords);
		}
		ViewPlanes[i] = FPlane
		(
			Coords.Origin,
			FVector(0,TempSigns[i] / FY2,1.0/Proj.Z).UnsafeNormal().TransformVectorBy(Uncoords)
		);
		ViewPlanes[i+2] = FPlane
		(
			Coords.Origin,
			FVector(TempSigns[i] / FX2,0,1.0/Proj.Z).UnsafeNormal().TransformVectorBy(Uncoords)
		);
	}

	// Tell the render device.
	Viewport->RenDev->SetSceneNode( this );

	unguard;
}

/*-----------------------------------------------------------------------------
	Creating and destroying viewports.
-----------------------------------------------------------------------------*/

//
// Create a viewport without a window.
//
UViewport::UViewport()
{
	guard(UViewport::UViewport);

	// Add it to the client.
	GetOuterUClient()->Viewports.AddItem( this );

	// Create the canvas.
	UClass* CanvasClass = StaticLoadClass( UCanvas::StaticClass(), NULL, TEXT("ini:Engine.Engine.Canvas"), NULL, LOAD_NoFail, NULL );
	Canvas = CastChecked<UCanvas>(StaticConstructObject( CanvasClass ));
	Canvas->Init( this );

	// Create the input system.
	UClass* InputClass = StaticLoadClass( UInput::StaticClass(), NULL, TEXT("ini:Engine.Engine.Input"), NULL, LOAD_NoFail, NULL );
	Input = (UInput*)StaticConstructObject( InputClass );

	LastUpdateTime = appSeconds();

	unguard;
}

//
// Close the window and delete what the viewport owns.
//
void UViewport::Destroy()
{
	guard(UViewport::Destroy);

	// Let go of the audio.
	if( GetOuterUClient()->Engine->Audio && GetOuterUClient()->Engine->Audio->GetViewport()==this )
		GetOuterUClient()->Engine->Audio->SetViewport( NULL );

	guard(CloseWindow);
	CloseWindow();
	unguard;

	guard(ExitInput);
	delete Input;
	unguard;

	guard(DeleteConsole);
	if( Console )
		delete Console;
	unguard;

	guard(DeleteCanvas);
	delete Canvas;
	unguard;

	guard(DeleteRenDev);
	if( RenDev )
	{
		RenDev->Exit();
		delete RenDev;
	}
	unguard;

	// Remove it from the client.
	GetOuterUClient()->Viewports.RemoveItem( this );

	Super::Destroy();
	unguardobj;
}

/*---------------------------------------------------------------------------------------
	Viewport information.
---------------------------------------------------------------------------------------*/

//
// Is this a wireframe view?
//
UBOOL UViewport::IsWire()
{
	guard(UViewport::IsWire);
	return
	Actor &&
	(	Actor->GetLevel()->Model->Nodes.Num()==0
	||	Actor->RendMap==REN_OrthXY
	||	Actor->RendMap==REN_OrthXZ
	||	Actor->RendMap==REN_OrthYZ
	||	Actor->RendMap==REN_Wire );
	unguard;
}

/*-----------------------------------------------------------------------------
	Locking and unlocking.
-----------------------------------------------------------------------------*/

//
// Get ready to render.
//
UBOOL UViewport::Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
{
	guard(UViewport::Lock);
	check(RenDev);

	// The benchmark's pictures are of one moment (PLAN.md M93).
	if( !GBenchmark.HoldsClock )
		CurrentTime = appSeconds();
	HitTesting = HitData!=NULL;
	RenderFlags = RenderLockFlags;
	ExtraPolyFlags = ((Actor->RendMap==REN_PolyCuts) || (Actor->RendMap==REN_Zones)) ? PF_NoMerge : 0;
	FrameCount++;

	RenDev->Lock( FlashScale, FlashFog, ScreenClear, RenderLockFlags, HitData, HitSize );
	return 1;
	unguard;
}

//
// Done rendering.
//
void UViewport::Unlock( UBOOL Blit )
{
	guard(UViewport::Unlock);
	check(Actor);
	check(RenDev);
	check(HitSizes.Num()==0);

	RenDev->Unlock( Blit );
	if( Blit )
		LastUpdateTime = CurrentTime;

	unguard;
}

//
// stb_image_write's output, to a file the file manager opened.
//
static void WritePngData( void* Context, void* Data, int Size )
{
	((FArchive*)Context)->Serialize( Data, Size );
}

//
// Save the screen to a file: a PNG if the name ends in .png, otherwise a
// bitmap of 16 or 24 bits per pixel.
//
void UViewport::DumpScreen( TCHAR* Filename, INT BitCount )
{
	INT NameLen = appStrlen(Filename);
	if( NameLen>=4 && appStricmp(Filename+NameLen-4,TEXT(".png"))==0 )
	{
		DumpScreenPng( Filename );
		return;
	}
	FMemMark Mark(GMem);
	FColor* Buf;
	// Read through a reference (no code of its own): the original's operands of
	// the SizeX*SizeY products load in this order with it.
	const INT& Bits = BitCount;
	if( Bits==16 )
		Buf = (FColor*)appMalloc( SizeY*SizeX*2, TEXT("ScreenShot") );
	else
		Buf = new(GMem,SizeY*SizeX)FColor;
	RenDev->ReadPixels( Buf, BitCount );
	if( BitCount==32 )
		BitCount = 24;
	FArchive* Ar = GFileManager->CreateFileWriter( Filename );
	if( Ar )
	{
		#pragma pack (push,1)
		struct BITMAPFILEHEADER
		{
			_WORD   bfType;
			DWORD   bfSize;
			_WORD   bfReserved1;
			_WORD   bfReserved2;
			DWORD   bfOffBits;
		} FH;
		struct BITMAPINFOHEADER
		{
			DWORD  biSize;
			INT    biWidth;
			INT    biHeight;
			_WORD  biPlanes;
			_WORD  biBitCount;
			DWORD  biCompression;
			DWORD  biSizeImage;
			INT    biXPelsPerMeter;
			INT    biYPelsPerMeter;
			DWORD  biClrUsed;
			DWORD  biClrImportant;
		} IH;
		#pragma pack (pop)

		// File header.
		FH.bfType		= 'B' + 256*'M';
		FH.bfSize		= sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + BitCount/8 * SizeY * SizeX;
		FH.bfReserved1	= 0;
		FH.bfReserved2	= 0;
		FH.bfOffBits	= sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
		Ar->Serialize( &FH, sizeof(FH) );

		// Info header.
		IH.biSize			= sizeof(BITMAPINFOHEADER);
		IH.biWidth			= SizeX;
		IH.biHeight			= SizeY;
		IH.biPlanes			= 1;
		IH.biBitCount		= BitCount;
		IH.biCompression	= 0;
		IH.biSizeImage		= 0;
		IH.biXPelsPerMeter	= 0;
		IH.biYPelsPerMeter	= 0;
		IH.biClrUsed		= 0;
		IH.biClrImportant	= 0;
		Ar->Serialize( &IH, sizeof(IH) );

		// Pixels, from the bottom up.
		if( BitCount==16 )
		{
			for( INT i=SizeY-1; i>=0; i-- )
				Ar->Serialize( &((_WORD*)Buf)[i*SizeX], SizeX*2 );
		}
		else
		{
			for( INT i=SizeY-1; i>=0; i-- )
				for( INT j=0; j<SizeX; j++ )
					Ar->Serialize( &Buf[i*SizeX+j], 3 );
		}

		delete Ar;
	}
	Mark.Pop();
}

//
// Save the screen as a PNG file, 24 bits per pixel. ReadPixels gives each
// pixel's bytes in a bitmap's order, blue first, and PNG wants red first.
//
UBOOL UViewport::DumpScreenPng( const TCHAR* Filename )
{
	FMemMark Mark(GMem);
	FColor* Buf = new(GMem,SizeY*SizeX)FColor;
	RenDev->ReadPixels( Buf, 32 );
	UBOOL Result = WritePng( Filename, Buf, SizeX, SizeY );
	Mark.Pop();
	return Result;
}

//
// Writes pixels as ReadPixels gives them to a PNG file.
//
UBOOL UViewport::WritePng( const TCHAR* Filename, const FColor* Pixels, INT USize, INT VSize )
{
	FMemMark Mark(GMem);
	BYTE* Rgb = new(GMem,VSize*USize*3)BYTE;
	for( INT i=0; i<VSize*USize; i++ )
	{
		const BYTE* Src = (const BYTE*)&Pixels[i];
		Rgb[i*3+0] = Src[2];
		Rgb[i*3+1] = Src[1];
		Rgb[i*3+2] = Src[0];
	}
	UBOOL Result = 0;
	FArchive* Ar = GFileManager->CreateFileWriter( Filename );
	if( Ar )
	{
		Result = stbi_write_png_to_func( WritePngData, Ar, USize, VSize, 3, Rgb, USize*3 )!=0 && !Ar->IsError();
		delete Ar;
	}
	Mark.Pop();
	return Result;
}

//
// SHOT: draw the frame again without our overlays and save it as the next
// PNG in Screenshots/, beside System/, numbered on from the highest there.
// The original wrote System/Shot0000.bmp to Shot0255.bmp and then stopped.
//
void UViewport::TakeScreenshot()
{
	guard(UViewport::TakeScreenshot);
	static const TCHAR* Folder = TEXT("..") PATH_SEPARATOR TEXT("Screenshots");
	GFileManager->MakeDirectory( Folder );
	INT Next = 0;
	TArray<FString> Shots = GFileManager->FindFiles( *(FString(Folder) * TEXT("Shot*.png")), 1, 0 );
	for( INT i=0; i<Shots.Num(); i++ )
	{
		const TCHAR* Digits = *Shots(i) + 4;
		if( appIsDigit(*Digits) )
			Next = Max( Next, appAtoi(Digits)+1 );
	}
	FString ShotName = FString::Printf( TEXT("Shot%04i.png"), Next );
	FString File = FString(Folder) * ShotName;

	GDrawOverlays = 0;
	GetOuterUClient()->Engine->Draw( this );
	GDrawOverlays = 1;
	if( DumpScreenPng( *File ) )
	{
		FString Shown = FString(TEXT("Screenshots/")) + ShotName;
		debugf( TEXT("Screenshot: %s"), *File );
		if( Actor )
			Actor->eventClientMessage( *FString::Printf(TEXT("Screenshot: %s"), *Shown), NAME_None, 0 );
	}
	else debugf( NAME_Warning, TEXT("Couldn't write the screenshot %s"), *File );
	unguard;
}

/*-----------------------------------------------------------------------------
	Command line.
-----------------------------------------------------------------------------*/

UBOOL UViewport::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UViewport::Exec);
	check(Actor);
	if( Input && Input->Exec(Cmd,Ar) )
	{
		return 1;
	}
	else if( RenDev && RenDev->Exec(Cmd,Ar) )
	{
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GETPING")) )
	{
		Ar.Logf( TEXT("0") );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("INJECT")) )
	{
		UNetDriver* Driver = Actor->GetLevel()->NetDriver;
		if( Driver && Driver->ServerConnection )
		{
			Ar.Logf(TEXT("Injecting: %s"),Cmd);
			Driver->ServerConnection->Logf( Cmd );
		}
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("NETSPEED")) )
	{
		INT Rate = appAtoi(Cmd);
		UNetDriver* Driver = Actor->GetLevel()->NetDriver;
		GetDefault<UPlayer>()->ConfiguredInternetSpeed = Rate;
		GetDefault<UPlayer>()->SaveConfig();
		if( Rate>=500 && Driver && Driver->ServerConnection )
		{
			if( !Driver->ServerConnection->URL.HasOption(TEXT("LAN")) )
			{
				CurrentNetSpeed = Driver->ServerConnection->CurrentNetSpeed = Clamp( Rate, 500, Driver->MaxClientRate );
				Driver->ServerConnection->Logf( TEXT("NETSPEED %i"), Rate );
			}
		}
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("LANSPEED")) )
	{
		INT Rate = appAtoi(Cmd);
		UNetDriver* Driver = Actor->GetLevel()->NetDriver;
		GetDefault<UPlayer>()->ConfiguredInternetSpeed = Rate;
		GetDefault<UPlayer>()->SaveConfig();
		if( Rate>=500 && Driver && Driver->ServerConnection )
		{
			if( Driver->ServerConnection->URL.HasOption(TEXT("LAN")) )
			{
				CurrentNetSpeed = Driver->ServerConnection->CurrentNetSpeed = Clamp( Rate, 500, Driver->MaxClientRate );
				Driver->ServerConnection->Logf( TEXT("NETSPEED %i"), Rate );
			}
		}
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SHOWALL")) )
	{
		for( INT i=0; i<Actor->GetLevel()->Actors.Num(); i++ )
			if( Actor->GetLevel()->Actors(i) )
				Actor->GetLevel()->Actors(i)->bHidden = 0;
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("REPORT")) )
	{
		FStringOutputDevice Str;
		Str.Log ( TEXT("Report:\r\n") );
		// __DATE__ and __TIME__ of the original build.
		Str.Logf( TEXT("   Version: %s %s\r\n"), appFromAnsi("Nov  6 2000"), appFromAnsi("12:45:06") );
		Str.Logf( TEXT("   Player class: %s\r\n"), Actor->GetClass()->GetName() );
		Str.Logf( TEXT("   URL: %s\r\n"), *Actor->GetLevel()->URL.String() );
		Str.Logf( TEXT("   Location: %i %i %i\r\n"), (INT)Actor->Location.X, (INT)Actor->Location.Y, (INT)Actor->Location.Z );
		if( Actor->Level->Game==NULL )
		{
			Str.Logf( TEXT("   Network client\r\n") );
		}
		else
		{
			Str.Logf( TEXT("   Game class: %s\r\n"), Actor->Level->Game->GetClass()->GetName() );
			Str.Logf( TEXT("   Difficulty: %i\r\n"), Actor->Level->Game->Difficulty );
		}
		appClipboardCopy( *Str );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SHOT")) )
	{
		TakeScreenshot();
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SHOWWORLD")) )
	{
		Actor->ShowFlags |= SHOW_World;
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("HIDEWORLD")) )
	{
		Actor->ShowFlags &= ~SHOW_World;
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SHOWACTORS")) )
	{
		Actor->ShowFlags |= SHOW_Actors;
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("HIDEACTORS")) )
	{
		Actor->ShowFlags &= ~SHOW_Actors;
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("RMODE")) )
	{
		INT Mode = appAtoi(Cmd);
		if( Mode>REN_None && Mode<REN_MAX )
			Actor->RendMap = Mode;
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("EXEC")) )
	{
		TCHAR Filename[64];
		if( ParseToken( Cmd, Filename, ARRAY_COUNT(Filename), 0 ) )
			ExecMacro( Filename, Ar );
		return 1;
	}
	else if( Console && Console->ScriptConsoleExec(Cmd,Ar,Actor) )
	{
		return 1;
	}
	else if( UPlayer::Exec(Cmd,Ar) )
	{
		return 1;
	}
	else return 0;
	unguard;
}

//
// Run the commands in a text file.
//
void UViewport::ExecMacro( const TCHAR* Filename, FOutputDevice& Ar )
{
	guard(UViewport::ExecMacro);

	UTextBuffer* Text = ImportObject<UTextBuffer>( GetTransientPackage(), NAME_None, 0, Filename );
	if( Text )
	{
		Text->AddToRoot();
		debugf( TEXT("Execing %s"), Filename );
		TCHAR Temp[256];
		const TCHAR* Data = *Text->Text;
		while( ParseLine( &Data, Temp, ARRAY_COUNT(Temp) ) )
			Exec( Temp, Ar );
		Text->RemoveFromRoot();
		delete Text;
	}
	else Ar.Logf( NAME_ExecWarning, LocalizeError("FileNotFound",TEXT("Core")), Filename );

	unguard;
}

/*-----------------------------------------------------------------------------
	FOutputDevice interface.
-----------------------------------------------------------------------------*/

//
// Print a message on the viewport's console.
//
void UViewport::Serialize( const TCHAR* Data, EName MsgType )
{
	guard(UViewport::Serialize);
	if( Console )
		Console->Serialize( Data, MsgType );
	unguard;
}

/*-----------------------------------------------------------------------------
	Input.
-----------------------------------------------------------------------------*/

void UViewport::ReadInput( FLOAT DeltaSeconds )
{
	guard(UViewport::ReadInput);
	check(Input);

	// Update the devices, unless the test harness does.
	if( DeltaSeconds!=-1.0 && !GHarness.TickInput(this) )
		UpdateInput( 0 );

	// Read what they sent.
	Input->ReadInput( DeltaSeconds, *GLog );

	unguard;
}

/*-----------------------------------------------------------------------------
	Hit testing.
-----------------------------------------------------------------------------*/

void UViewport::PushHit( const HHitProxy& Hit, INT Size )
{
	guard(UViewport::PushHit);

	Hit.Size = Size;
	HitSizes.AddItem(Size);
	RenDev->PushHit( (BYTE*)&Hit, Size );

	unguard;
}

void UViewport::PopHit( UBOOL bForce )
{
	guard(UViewport::PopHit);
	checkSlow(RenDev);
	checkSlow(HitTesting);
	check(HitSizes.Num());

	RenDev->PopHit( HitSizes.Pop(), bForce );

	unguard;
}

//
// Link the hits in a buffer together and click on the innermost one.
//
void UViewport::ExecuteHits( const FHitCause& Cause, BYTE* HitData, INT HitSize )
{
	guard(UViewport::ExecuteHits);

	HHitProxy* TopHit=NULL;
	while( HitSize>0 )
	{
		HHitProxy* ThisHit = (HHitProxy*)HitData;
		HitData           += ThisHit->Size;
		HitSize           -= ThisHit->Size;
		ThisHit->Parent    = TopHit;
		TopHit             = ThisHit;
	}
	check(HitSize==0);

	if( TopHit )
		TopHit->Click( Cause );

	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
