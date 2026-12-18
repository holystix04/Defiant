/*=============================================================================
	HardwareDrv.cpp: what the hardware render devices draw, which is what
	the Direct3D 7 device drew (see HardwareDrv.h).
=============================================================================*/

#include "HardwareDrv.h"

// Textures larger than this go down to a smaller mipmap, as Direct3D's did.
#define MAX_TEX_SIZE		256

// The most vertices a batch takes before it is drawn.
#define MAX_BATCH_VERTS		16384

// A Direct3D color: 0xAARRGGBB.
inline DWORD D3DColor( DWORD R, DWORD G, DWORD B, DWORD A )
{
	return (A<<24) | (R<<16) | (G<<8) | B;
}

// A surface's vertex, kept for its passes after the first: where it is on
// the screen, and its texture coordinates before panning and scaling.
struct FSurfaceVertex
{
	FLOAT	SX, SY, SZ, RHW;
	FLOAT	U, V;
};
static TArray<FSurfaceVertex> SurfaceVerts;

//
// The color of a surface's pass: white, but for the last pass, which
// scales by every pass's maximum color.
//
static DWORD UpdateModulation( INT& ModulateThings, FPlane& FinalColor, const FPlane& MaxColor )
{
	FinalColor *= MaxColor;
	return --ModulateThings ? 0xffffffff : (FColor(FinalColor).TrueColor() | 0xff000000);
}

/*-----------------------------------------------------------------------------
	Construction.
-----------------------------------------------------------------------------*/

//
// The settings the devices share, on the device's class, and their
// defaults.
//
void UHardwareRenderDevice::StaticConstructor()
{
	guard(UHardwareRenderDevice::StaticConstructor);
	new(GetClass(),TEXT("UseMipmapping"),	RF_Public)UBoolProperty( CPP_PROPERTY(UseMipmapping   ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UseTrilinear"),	RF_Public)UBoolProperty( CPP_PROPERTY(UseTrilinear    ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UseMultitexture"),	RF_Public)UBoolProperty( CPP_PROPERTY(UseMultitexture ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UseVertexFog"),	RF_Public)UBoolProperty( CPP_PROPERTY(UseVertexFog    ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UseDistanceFog"),	RF_Public)UBoolProperty( CPP_PROPERTY(UseDistanceFog  ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UsePrecache"),		RF_Public)UBoolProperty( CPP_PROPERTY(UsePrecache     ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UseVSync"),		RF_Public)UBoolProperty( CPP_PROPERTY(UseVSync        ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("MultiSamples"),	RF_Public)UIntProperty ( CPP_PROPERTY(MultiSamples    ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("Anisotropy"),		RF_Public)UIntProperty ( CPP_PROPERTY(Anisotropy      ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("RayTracedShadows"),RF_Public)UBoolProperty( CPP_PROPERTY(RayTracedShadows), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("RayTracedAO"),		RF_Public)UBoolProperty( CPP_PROPERTY(RayTracedAO     ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("RayTracedSoftShadows"),RF_Public)UBoolProperty( CPP_PROPERTY(RayTracedSoftShadows), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("RayTracedBounce"),	RF_Public)UFloatProperty( CPP_PROPERTY(RayTracedBounce), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("UnclampedLightMaps"),RF_Public)UBoolProperty( CPP_PROPERTY(UnclampedLightMaps), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("SmoothMaskedEdges"),RF_Public)UBoolProperty( CPP_PROPERTY(SmoothMaskedEdges), TEXT("Options"), CPF_Config );

	// Until the ini says otherwise, the Direct3D device's settings in the
	// retail DS9.ini. Its flips waited for the display's refresh; VSync is
	// off all the same, as the launcher writes it into the ini (Launch.cpp).
	UseMipmapping		= 1;
	UseTrilinear		= 0;
	UseMultitexture		= 1;
	UseVertexFog		= 0;
	UseDistanceFog		= 1;
	UsePrecache			= 1;
	UseVSync			= 0;

	// Neither multisampling nor anisotropic filtering, as the original.
	MultiSamples		= 1;
	Anisotropy			= 1;

	// The original's lighting alone, unless asked for more (PLAN.md M78).
	RayTracedShadows	= 0;
	RayTracedAO			= 0;
	RayTracedSoftShadows = 0;

	// Bounce light comes with the ray-traced shadows unless set to 0, so
	// that their shadows aren't black (PLAN.md M80).
	RayTracedBounce		= 2.f;

	// Light stops where the original's did (PLAN.md M82).
	UnclampedLightMaps	= 0;

	// Masked textures' edges are smoothed when there is multisampling to
	// smooth them with; without it, they are cut as the original cut them
	// (PLAN.md M87).
	SmoothMaskedEdges	= 1;

	VolumetricLighting	= 1;
	ShinySurfaces		= 1;
	Coronas				= 1;
	HighDetailActors	= 1;
	DetailTextures		= 0;

	SpanBased			= 0;
	FullscreenOnly		= 0;
	SupportsFogMaps		= 1;
	SupportsDistanceFog	= 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Starting and stopping.
-----------------------------------------------------------------------------*/

UBOOL UHardwareRenderDevice::Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UHardwareRenderDevice::Init);
	Viewport				= InViewport;
	BlendRatio				= 0.f;
	SupportsLazyTextures	= 0;
	PrefersDeferredLoad		= 0;
	SupportsTC				= 0;

	// The viewport's window.
	if( !Viewport->IsA(UWindowsViewport::StaticClass()) || !((UWindowsViewport*)Viewport)->Window )
	{
		debugf( NAME_Init, TEXT("%s: the viewport has no window"), ApiName() );
		return 0;
	}
	Window = ((UWindowsViewport*)Viewport)->Window;
	RayTracing = 0;
	AlphaToCoverage = 0;
	TraceMuted = 0;
	TraceFlags = 0;
	TraceRebuild = TraceAllTraced = TraceOneFrame = TraceEachQuery = 0;
	FrameGpuMs = -1.f;
	FrameBuildMs = FrameWaitMs = 0.f;

	// The benchmark (PLAN.md M92) measures ray tracing whatever the
	// settings say, and frames that don't wait for the display. Neither
	// is saved.
	if( GHarness.Benchmark )
	{
		RayTracedShadows = 1;
		UseVSync		 = 0;
	}
	TraceBounce = RayTracedBounce;
	appStrcpy( NoRayTracing, TEXT("The graphics card can't trace rays.") );
	if( !StartDevice() )
	{
		StopDevice();
		return 0;
	}

	if( UnclampedLightMaps )
		debugf( NAME_Init, TEXT("%s: light past the original's ceiling on"), ApiName() );

	// A white texel, for a stage without a texture.
	INT Pitch;
	WhiteTexture = CreateTexture( 0, 0, 1, 1, 1 );
	StartUpload( WhiteTexture );
	*(DWORD*)UploadLevel( WhiteTexture, 0, 4, 1, Pitch ) = 0xffffffff;
	FinishUpload( WhiteTexture );

	// Direct3D's projection, which gave the depth from 1/W.
	FLOAT wNear=1.f, wFar=32767.f;
	ProjectionZ33 = wFar / (wFar - wNear);
	ProjectionZ43 = -ProjectionZ33 * wNear;

	if( !SetRes( NewX, NewY, NewColorBytes, Fullscreen ) )
	{
		StopDevice();
		return 0;
	}
	return 1;
	unguard;
}

UBOOL UHardwareRenderDevice::SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UHardwareRenderDevice::SetRes);

	// The window at the new size. Full screen is the desktop's: the frame
	// is scaled to it.
	if( !Viewport->ResizeViewport( (Fullscreen ? BLIT_Fullscreen : 0) | BlitFlag(), NewX, NewY, NewColorBytes ) )
		return 0;
	SwapchainStale = 1;

	// Direct3D's render states as it started them.
	appMemzero( &States, sizeof(States) );
	States.ZWriteEnable	= 1;
	States.ZFunc		= HCMP_LessEqual;
	States.FogStart		= 0.f;
	States.FogEnd		= 65535.f;
	States.ColorOp0		= HCOLOROP_Modulate;
	CurrentPolyFlags	= 0;
	for( INT i=0; i<ARRAY_COUNT(Stages); i++ )
		Stages[i].UseMips = 1;

	// No fog yet.
	FogDistance		= 0.f;
	FogColor		= FColor(0,0,0,0);
	FogIsBlack		= 0;

	Flush();
	return 1;
	unguard;
}

void UHardwareRenderDevice::Exit()
{
	guard(UHardwareRenderDevice::Exit);
	StopDevice();
	unguard;
}

void UHardwareRenderDevice::ShutdownAfterError()
{
	guard(UHardwareRenderDevice::ShutdownAfterError);
	debugf( NAME_Exit, TEXT("%s::ShutdownAfterError"), GetClass()->GetName() );
	StopDevice();
	URenderDevice::ShutdownAfterError();
	unguard;
}

//
// Empties the texture cache, and takes the brightness again.
//
void UHardwareRenderDevice::Flush()
{
	guard(UHardwareRenderDevice::Flush);
	if( DeviceStarted() )
	{
		for( TMap<QWORD,FHardwareTexture*>::TIterator It(Textures); It; ++It )
			RetiredTextures.AddItem( It.Value() );
		Textures.Empty();
		if( !InFrame && !Uploading )
			WaitIdle(), RetireTextures();
	}
	for( INT i=0; i<ARRAY_COUNT(Stages); i++ )
		Stages[i].Flush();
	Gamma = 2.5f * Viewport->GetOuterUClient()->Brightness;
	PrecacheOnFlip = UsePrecache;
	unguard;
}

//
// Lets go of the textures taken out of the cache, now that no frame uses
// them: all of them, or the Count that were taken out first.
//
void UHardwareRenderDevice::RetireTextures( INT Count )
{
	Count = Min( Count, RetiredTextures.Num() );
	for( INT i=0; i<Count; i++ )
		DestroyTexture( RetiredTextures(i) );
	RetiredTextures.Remove( 0, Count );
}

//
// Lets go of every texture, the white one too, as the device stops. (No
// frame may be in flight.)
//
void UHardwareRenderDevice::ReleaseTextures()
{
	for( TMap<QWORD,FHardwareTexture*>::TIterator It(Textures); It; ++It )
		RetiredTextures.AddItem( It.Value() );
	Textures.Empty();
	if( WhiteTexture )
		RetiredTextures.AddItem( WhiteTexture );
	WhiteTexture = NULL;
	RetireTextures();
	for( INT i=0; i<ARRAY_COUNT(Stages); i++ )
		Stages[i].Flush();
}

/*-----------------------------------------------------------------------------
	Pipelines made ahead (PLAN.md M88).
-----------------------------------------------------------------------------*/

// The file's header, before the identity, the keys and the blob.
struct FPipelineFileHeader
{
	DWORD	Magic;
	DWORD	FileVersion;	// Of this layout.
	DWORD	KeyVersion;
	DWORD	IdentitySize;
	DWORD	NumKeys;
	DWORD	BlobSize;
	DWORD	Crc;			// Of what follows the header.
};
#define PIPELINE_FILE_MAGIC		0x43504644	// "DFPC"
#define PIPELINE_FILE_VERSION	1

UBOOL FPipelineFile::Load( const TCHAR* Filename, const TCHAR* ApiName )
{
	guard(FPipelineFile::Load);
	Keys.Empty();
	Blob.Empty();
	TArray<BYTE> Data;
	if( GFileManager->FileSize(Filename)<0 || !appLoadFileToArray( Data, Filename ) )
		return 0;

	// Whether it's ours, for these keys and this driver, and whole.
	const TCHAR* Why = NULL;
	FPipelineFileHeader H;
	appMemzero( &H, sizeof(H) );
	if( Data.Num()>=(INT)sizeof(H) )
		appMemcpy( &H, &Data(0), sizeof(H) );
	QWORD Size = sizeof(H) + (QWORD)H.IdentitySize + (QWORD)H.NumKeys*sizeof(DWORD) + H.BlobSize;
	if( Data.Num()<(INT)sizeof(H) || H.Magic!=PIPELINE_FILE_MAGIC || H.FileVersion!=PIPELINE_FILE_VERSION )
		Why = TEXT("not a pipeline file of this version");
	else if( Size!=(QWORD)Data.Num() || appMemCrc(&Data(sizeof(H)), Data.Num()-sizeof(H))!=H.Crc )
		Why = TEXT("damaged");
	else if( H.KeyVersion!=KeyVersion )
		Why = TEXT("made for other pipeline keys");
	else if( H.IdentitySize!=(DWORD)Identity.Num() || (Identity.Num() && appMemcmp(&Data(sizeof(H)), &Identity(0), Identity.Num())!=0) )
		Why = TEXT("made for another driver");
	if( Why )
	{
		FString Old = FString(Filename) + TEXT(".old");
		GFileManager->Move( *Old, Filename, 1 );
		debugf( NAME_Init, TEXT("%s: %s is %s; set aside as %s"), ApiName, Filename, Why, *Old );
		return 0;
	}

	const BYTE* At = &Data(sizeof(H)) + H.IdentitySize;
	Keys.Add( H.NumKeys );
	if( H.NumKeys )
		appMemcpy( &Keys(0), At, H.NumKeys*sizeof(DWORD) );
	At += H.NumKeys*sizeof(DWORD);
	Blob.Add( H.BlobSize );
	if( H.BlobSize )
		appMemcpy( &Blob(0), At, H.BlobSize );
	return 1;
	unguard;
}

UBOOL FPipelineFile::Save( const TCHAR* Filename, const TCHAR* ApiName )
{
	guard(FPipelineFile::Save);
	FPipelineFileHeader H;
	H.Magic			= PIPELINE_FILE_MAGIC;
	H.FileVersion	= PIPELINE_FILE_VERSION;
	H.KeyVersion	= KeyVersion;
	H.IdentitySize	= Identity.Num();
	H.NumKeys		= Keys.Num();
	H.BlobSize		= Blob.Num();
	TArray<BYTE> Data( sizeof(H) + Identity.Num() + Keys.Num()*sizeof(DWORD) + Blob.Num() );
	BYTE* At = &Data(sizeof(H));
	if( Identity.Num() )
		appMemcpy( At, &Identity(0), Identity.Num() );
	At += Identity.Num();
	if( Keys.Num() )
		appMemcpy( At, &Keys(0), Keys.Num()*sizeof(DWORD) );
	At += Keys.Num()*sizeof(DWORD);
	if( Blob.Num() )
		appMemcpy( At, &Blob(0), Blob.Num() );
	H.Crc = appMemCrc( &Data(sizeof(H)), Data.Num()-sizeof(H) );
	appMemcpy( &Data(0), &H, sizeof(H) );

	FString Temp = FString(Filename) + TEXT(".tmp");
	if( !appSaveArrayToFile( Data, *Temp ) || !GFileManager->Move( Filename, *Temp, 1 ) )
	{
		GFileManager->Delete( *Temp );
		debugf( NAME_Warning, TEXT("%s: couldn't write %s"), ApiName, Filename );
		return 0;
	}
	debugf( NAME_Log, TEXT("%s: wrote %i pipelines to %s (%i KB)"), ApiName, Keys.Num(), Filename, Data.Num()/1024 );
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Commands.
-----------------------------------------------------------------------------*/

UBOOL UHardwareRenderDevice::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UHardwareRenderDevice::Exec);
	if( URenderDevice::Exec( Cmd, Ar ) )
	{
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetRayTracing")) )
	{
		// For the settings overlay: why the device can't trace rays, or
		// nothing if it can.
		Ar.Log( NoRayTracing );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetRes")) )
	{
		// The sizes the menus offer, smallest first; they take sixteen at
		// the most. Full screen is the desktop's, with the frame scaled to
		// it, so any size will do: the common ones that fit the desktop,
		// 4:3 and wide, and the desktop's own.
		static const INT Common[][2] =
		{
			{  640, 480 }, {  800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1280, 960 },
			{ 1280,1024 }, { 1366, 768 }, { 1600, 900 }, { 1600,1200 }, { 1920,1080 },
			{ 1920,1200 }, { 2560,1080 }, { 2560,1440 }, { 3440,1440 }, { 3840,2160 },
		};
		INT DesktopX=640, DesktopY=480;
		((UWindowsViewport*)Viewport)->DesktopSize( DesktopX, DesktopY );
		TArray<INT> Res;
		for( INT i=0; i<ARRAY_COUNT(Common); i++ )
			if( Common[i][0]<=DesktopX && Common[i][1]<=DesktopY && (Common[i][0]!=DesktopX || Common[i][1]!=DesktopY) )
				Res.AddItem( Common[i][0] ), Res.AddItem( Common[i][1] );
		while( Res.Num()>30 )
			Res.Remove( 0, 2 );
		Res.AddItem( DesktopX );
		Res.AddItem( DesktopY );
		for( INT i=0; i<Res.Num(); i+=2 )
			Ar.Logf( i ? TEXT(" %ix%i") : TEXT("%ix%i"), Res(i), Res(i+1) );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetGpuTime")) )
	{
		// For the benchmark: the last finished frame's time on the GPU, in
		// milliseconds, how much of it went before the drawing, and how long
		// the CPU waited for it; or nothing if the device can't say.
		if( FrameGpuMs>=0.f )
			Ar.Logf( TEXT("%.4f %.4f %.4f"), FrameGpuMs, FrameBuildMs, FrameWaitMs );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("RTMODE")) )
	{
		// What is ray traced from now on, whatever the settings say, for
		// comparing and for the benchmark (PLAN.md M92). Nothing is saved.
		static const TCHAR* Modes[] = { TEXT("OFF"), TEXT("SHADOWS"), TEXT("SOFT"), TEXT("AO"), TEXT("FULL") };
		if( !RayTracing )
		{
			Ar.Log( TEXT("RTMODE: ray-traced shadows are off") );
			return 1;
		}
		if( *Cmd )
		{
			INT Mode = INDEX_NONE;
			for( INT i=0; i<ARRAY_COUNT(Modes); i++ )
				if( ParseCommand(&Cmd,Modes[i]) )
					Mode = i;
			if( Mode==INDEX_NONE )
			{
				Ar.Log( TEXT("RTMODE: OFF for no ray tracing; SHADOWS for hard shadows alone; SOFT for soft shadows; AO for hard shadows and ambient occlusion; FULL for soft shadows, ambient occlusion and bounce light; then, for measuring, EVERYRAY to trace the rays that can't change a pixel as well, NORAYS for none at all, or NOLIGHTS to look at no light either") );
				return 1;
			}
			TraceMuted			 = Mode==0;
			RayTracedSoftShadows = Mode==2 || Mode==4;
			RayTracedAO			 = Mode==3 || Mode==4;
			RayTracedBounce		 = Mode==4 ? (TraceBounce>0.f ? TraceBounce : 2.f) : 0.f;
			TraceFlags = 0;
			for( UBOOL More=1; More; )
			{
				More = 0;
				if( ParseCommand(&Cmd,TEXT("EVERYRAY")) )
					TraceFlags |= TRACEDEBUG_EveryRay, More = 1;
				if( ParseCommand(&Cmd,TEXT("NORAYS")) )
					TraceFlags |= TRACEDEBUG_NoRays, More = 1;
				if( ParseCommand(&Cmd,TEXT("NOLIGHTS")) )
					TraceFlags |= TRACEDEBUG_NoLights, More = 1;
			}
		}
		Ar.Logf( TEXT("RTMODE %s%s%s"),
			TraceMuted ? Modes[0] : RayTracedSoftShadows ? (RayTracedAO ? Modes[4] : Modes[2]) : RayTracedAO ? Modes[3] : Modes[1],
			(TraceFlags & TRACEDEBUG_EveryRay) ? TEXT(" EVERYRAY") : TEXT(""),
			(TraceFlags & TRACEDEBUG_NoRays) ? TEXT(" NORAYS") : TEXT(""),
			(TraceFlags & TRACEDEBUG_NoLights) ? TEXT(" NOLIGHTS") : TEXT("") );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("RTOPT")) )
	{
		// How the device goes about ray tracing, for measuring one way
		// against another on the same frames (PLAN.md M93). None of them
		// changes what is drawn, and nothing is saved.
		if( ParseCommand(&Cmd,TEXT("REBUILD")) )
			TraceRebuild = appAtoi(Cmd)!=0;
		else if( ParseCommand(&Cmd,TEXT("ALLTRACED")) )
			TraceAllTraced = appAtoi(Cmd)!=0;
		else if( ParseCommand(&Cmd,TEXT("ONEFRAME")) )
			TraceOneFrame = appAtoi(Cmd)!=0;
		else if( ParseCommand(&Cmd,TEXT("EACHQUERY")) )
			TraceEachQuery = appAtoi(Cmd)!=0;
		else if( *Cmd )
		{
			Ar.Log( TEXT("RTOPT: REBUILD 1 builds every acceleration structure each frame, 0 only those that changed; ALLTRACED 1 draws every light map with the shader that traces, 0 those with nothing to trace with the one that doesn't; ONEFRAME 1 waits for the card to draw a frame before the next is recorded, 0 records it meanwhile; EACHQUERY 1 traces with the shader that has a ray query for every place that traces, 0 with the one that has one") );
			return 1;
		}
		Ar.Logf( TEXT("RTOPT REBUILD %i ALLTRACED %i ONEFRAME %i EACHQUERY %i"), TraceRebuild, TraceAllTraced, TraceOneFrame, TraceEachQuery );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("RTDEBUG")) )
	{
		// What ray-traced shadows (PLAN.md M78) see, over the frame.
		static const TCHAR* Modes[] = { TEXT("OFF"), TEXT("SHADOW"), TEXT("LIGHTS"), TEXT("BVH"), TEXT("AO"), TEXT("RAYS") };
		if( !RayTracing )
		{
			Ar.Log( TEXT("RTDEBUG: ray-traced shadows are off") );
			return 1;
		}
		if( *Cmd )
		{
			INT Mode = INDEX_NONE;
			for( INT i=0; i<ARRAY_COUNT(Modes); i++ )
				if( ParseCommand(&Cmd,Modes[i]) )
					Mode = i;
			if( Mode==INDEX_NONE )
			{
				Ar.Log( TEXT("RTDEBUG: OFF; SHADOW for what the shadows take off the light maps; LIGHTS for how many lights a pixel traces; BVH for what the eye's rays hit; AO for the ambient occlusion alone; RAYS for how many rays a pixel traces") );
				return 1;
			}
			TraceDebug = Mode;
		}
		Ar.Logf( TEXT("RTDEBUG %s"), Modes[TraceDebug] );
		return 1;
	}
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Frames.
-----------------------------------------------------------------------------*/

void UHardwareRenderDevice::Lock( FPlane InFlashScale, FPlane InFlashFog, FPlane ScreenClear, DWORD InLockFlags, BYTE* InHitData, INT* InHitSize )
{
	guard(UHardwareRenderDevice::Lock);
	LockFlags	= InLockFlags;
	FlashScale	= InFlashScale;
	FlashFog	= InFlashFog;
	HitData		= InHitData;
	HitSize		= InHitSize;
	StatSurfs = StatPolys = StatTiles = StatBatches = StatUploads = 0;
	ShadowData = 0;
	if( Tracing() )
		StartTraceFrame();
	BeginFrame( ScreenClear );
	BatchStateValid	= 0;
	InFrame			= 1;
	unguard;
}

void UHardwareRenderDevice::Unlock( UBOOL Blit )
{
	guard(UHardwareRenderDevice::Unlock);
	FlushBatch();
	if( Tracing() )
	{
		EndTraceFrame();
		TraceFrame();
	}
	InFrame = 0;
	EndFrame( Blit );
	if( HitSize )
		*HitSize = 0;
	unguard;
}

void UHardwareRenderDevice::PrecacheTexture( FTextureInfo& Info, DWORD PolyFlags )
{
	guard(UHardwareRenderDevice::PrecacheTexture);
	SetTexture( 0, Info, PolyFlags, 1 );
	unguard;
}

void UHardwareRenderDevice::ClearZ( FSceneNode* Frame )
{
	guard(UHardwareRenderDevice::ClearZ);
	FlushBatch();
	ClearDepth();
	unguard;
}

void UHardwareRenderDevice::PushHit( const BYTE* Data, INT Count )
{}

void UHardwareRenderDevice::PopHit( INT Count, UBOOL bForce )
{}

void UHardwareRenderDevice::GetStats( TCHAR* Result )
{
	guard(UHardwareRenderDevice::GetStats);
	appSprintf( Result, TEXT("surf=%03i poly=%03i tile=%03i batches=%03i uploads=%03i textures=%i"),
		StatSurfs, StatPolys, StatTiles, StatBatches, StatUploads, Textures.Num() );
	if( Tracing() )
		appSprintf( Result + appStrlen(Result), TEXT(" traced: lights=%i meshes=%i meshtris=%i lightmaps=%i clear=%i"),
			Trace.Lights.Num(), Trace.Meshes.Num(), Trace.MeshGeometry.NumTris(), Trace.Surfaces.Num(), Trace.ClearSurfaces );
	unguard;
}

//
// The last frame as it was drawn: as rendered in a test run, otherwise with
// the gamma Direct3D's screenshots had.
//
void UHardwareRenderDevice::ReadPixels( FColor* Pixels, INT BitCount )
{
	guard(UHardwareRenderDevice::ReadPixels);
	INT SizeX = Viewport->SizeX, SizeY = Viewport->SizeY;
	appMemzero( Pixels, SizeX * SizeY * sizeof(FColor) );
	if( !DeviceStarted() || InFrame || !ColorReady )
		return;
	SizeX = Min( SizeX, FrameX );
	SizeY = Min( SizeY, FrameY );
	TArray<DWORD> Frame;
	if( !ReadFrame( Frame ) )
		return;

	// Direct3D's screenshots had their own gamma; a test run reads the
	// frame as rendered.
	BYTE GammaTable[256];
	UBOOL ApplyGamma = !GHarness.Active;
	if( ApplyGamma )
	{
		FLOAT ShotGamma = 1.5f * Viewport->GetOuterUClient()->Brightness;
		for( INT i=0; i<256; i++ )
			GammaTable[i] = (BYTE)Clamp( appFloor(appPow(i/255.f,1.f/ShotGamma)*255.f+.5f), 0, 255 );
	}
	for( INT Y=0; Y<SizeY; Y++ )
	{
		for( INT X=0; X<SizeX; X++ )
		{
			FColor& Dest = Pixels[Y*Viewport->SizeX + X];
			GET_COLOR_DWORD(Dest) = Frame(Y*FrameX + X) & 0x00ffffff;
			if( ApplyGamma )
			{
				Dest.R = GammaTable[Dest.R];
				Dest.G = GammaTable[Dest.G];
				Dest.B = GammaTable[Dest.B];
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Batches.
-----------------------------------------------------------------------------*/

//
// The pipeline for the blending, and for lines or triangles.
//
DWORD UHardwareRenderDevice::PipelineKey( const FHardwareStates& S, UBOOL Lines )
{
	DWORD Key = Lines ? 1 : 0;
	if( S.AlphaBlendEnable )
		Key |= 2 | (S.SrcBlend<<2) | (S.DestBlend<<5);
	return Key;
}

//
// A pipeline was made for a key: it goes on the list the device makes
// ahead next time, if it isn't there.
//
void UHardwareRenderDevice::NotePipeline( DWORD Key )
{
	if( PipelineKeys.FindItemIndex(Key)==INDEX_NONE )
	{
		PipelineKeys.AddItem( Key );
		NewPipelines = 1;
	}
}

//
// Brings the device up to the render states for what is drawn next,
// ending the batch if they changed.
//
void UHardwareRenderDevice::CommitState( UBOOL Lines )
{
	guard(UHardwareRenderDevice::CommitState);
	FHardwareDrawState S;
	appMemzero( &S, sizeof(S) );
	S.PipelineKey	= PipelineKey( States, Lines );
	S.ZWrite		= States.ZWriteEnable;
	S.ZFunc			= States.ZFunc;
	S.ZBias			= States.ZBias;

	// The texture stages.
	DWORD Flags = 0;
	S.Textures[0] = S.Textures[1] = WhiteTexture;
	if( States.ColorOp0!=HCOLOROP_Disable )
	{
		Flags |= SCENE_Texture0;
		if( States.ColorOp0==HCOLOROP_BlendDiffuseAlpha )
			Flags |= SCENE_BlendDiffuseAlpha;
		if( Stages[0].Texture )
		{
			S.Textures[0] = Stages[0].Texture;
			S.Samplers[0] = (States.PointFilter0 ? SAMPLER_Point : 0) | (Stages[0].UseMips ? SAMPLER_Mips : 0);
		}
		if( States.ColorOp1 )
		{
			Flags |= SCENE_Texture1;
			if( Stages[1].Texture )
			{
				S.Textures[1] = Stages[1].Texture;
				S.Samplers[1] = Stages[1].UseMips ? SAMPLER_Mips : 0;
			}
		}
	}

	// The rest of the pixel's states.
	if( States.SpecularEnable )
		Flags |= SCENE_Specular;
	if( States.AlphaTestEnable )
		Flags |= SCENE_AlphaTest;

	// Smooth masked edges (PLAN.md M87): an alpha-tested draw that doesn't
	// blend turns its alpha into coverage, with multisampling.
	if( States.AlphaTestEnable && !States.AlphaBlendEnable && AlphaToCoverage && !Lines )
	{
		S.PipelineKey |= PIPELINE_AlphaToCoverage;
		Flags |= SCENE_AlphaToCoverage;
	}
	if( States.FogEnable )
	{
		Flags |= SCENE_Fog;
		S.Constants.FogColor[0]	= States.FogColor.R / 255.f;
		S.Constants.FogColor[1]	= States.FogColor.G / 255.f;
		S.Constants.FogColor[2]	= States.FogColor.B / 255.f;
		S.Constants.FogColor[3]	= States.FogColor.A / 255.f;
		S.Constants.FogEnd		= States.FogEnd;
		S.Constants.FogScale	= States.FogEnd!=States.FogStart ? 1.f / (States.FogEnd - States.FogStart) : 0.f;
	}
	S.Constants.ScreenScale[0]	= 2.f / FrameX;
	S.Constants.ScreenScale[1]	= 2.f / FrameY;

	// Light past full (PLAN.md M82): light and fog maps with half their
	// light, and meshes' colors with what is past full in Over.
	if( (Flags & SCENE_Texture0) && S.Textures[0]->HalfLight )
		Flags |= SCENE_HalfLight0;
	if( (Flags & SCENE_Texture1) && S.Textures[1]->HalfLight )
		Flags |= SCENE_HalfLight1;
	if( OverbrightDraw && !Lines )
		Flags |= SCENE_Overbright;

	// A light map's or a mesh's traced shadows (PLAN.md M78), with a shader
	// that traces.
	if( ShadowData && !Lines )
	{
		Flags |= ShadowKind;
		if( RayTracedAO )
			Flags |= SCENE_AO;
		if( RayTracedSoftShadows )
			Flags |= SCENE_SoftShadows;
		S.PipelineKey				|= PIPELINE_Traced;
		S.Constants.TraceData[0]	= (DWORD)ShadowData;
		S.Constants.TraceData[1]	= (DWORD)(ShadowData >> 32);
	}
	S.Constants.Flags			= Flags;

	// What changed.
	if( BatchStateValid && appMemcmp(&S, &BatchState, sizeof(S))==0 )
		return;
	FlushBatch();
	ApplyState( S );
	BatchState		= S;
	BatchStateValid	= 1;
	unguard;
}

//
// Draws the batch.
//
void UHardwareRenderDevice::FlushBatch()
{
	guard(UHardwareRenderDevice::FlushBatch);
	if( NumBatchIndices )
	{
		DrawBatch( BatchState.PipelineKey & 1 );
		StatBatches++;
	}
	NumBatchVerts = NumBatchIndices = 0;
	unguard;
}

//
// Room in the batch for NumVerts vertices and NumIndices indices, ending
// the batch first if it is full.
//
static FHardwareVertex* AddToBatch( UHardwareRenderDevice* D, INT NumVerts, INT NumIndices, DWORD*& Indices, DWORD& Base )
{
	if( D->NumBatchVerts + NumVerts > MAX_BATCH_VERTS )
		D->FlushBatch();
	if( D->NumBatchVerts + NumVerts > D->BatchVerts.Num() )
		D->BatchVerts.Add( D->NumBatchVerts + NumVerts - D->BatchVerts.Num() );
	if( D->NumBatchIndices + NumIndices > D->BatchIndices.Num() )
		D->BatchIndices.Add( D->NumBatchIndices + NumIndices - D->BatchIndices.Num() );
	FHardwareVertex* Verts = &D->BatchVerts(D->NumBatchVerts);
	appMemzero( Verts, NumVerts * sizeof(FHardwareVertex) );
	Indices = &D->BatchIndices(D->NumBatchIndices);
	Base = D->NumBatchVerts;
	D->NumBatchVerts += NumVerts;
	D->NumBatchIndices += NumIndices;
	return Verts;
}

//
// A triangle fan of NumPts vertices, with the render states as they are
// now. Returns its vertices, to be filled in.
//
FHardwareVertex* UHardwareRenderDevice::AddFan( INT NumPts )
{
	CommitState( 0 );
	DWORD* Indices;
	DWORD Base;
	INT NumTris = Max( NumPts-2, 0 );
	FHardwareVertex* Verts = AddToBatch( this, NumPts, NumTris*3, Indices, Base );
	for( INT i=0; i<NumTris; i++ )
	{
		*Indices++ = Base;
		*Indices++ = Base + i + 1;
		*Indices++ = Base + i + 2;
	}
	return Verts;
}

//
// A strip of NumPts-1 lines, with the render states as they are now.
//
FHardwareVertex* UHardwareRenderDevice::AddLineStrip( INT NumPts )
{
	CommitState( 1 );
	DWORD* Indices;
	DWORD Base;
	INT NumLines = Max( NumPts-1, 0 );
	FHardwareVertex* Verts = AddToBatch( this, NumPts, NumLines*2, Indices, Base );
	for( INT i=0; i<NumLines; i++ )
	{
		*Indices++ = Base + i;
		*Indices++ = Base + i + 1;
	}
	return Verts;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

void UHardwareRenderDevice::DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet )
{
	guard(UHardwareRenderDevice::DrawComplexSurface);
	StatSurfs++;

	// Mutually exclusive effects.
	if( (Surface.DetailTexture && Surface.FogMap) || !DetailTextures )
		Surface.DetailTexture = NULL;

	INT VertexCount=0;
	for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
		VertexCount += Poly->NumPts;
	UBOOL IsSelected = GIsEditor && (Surface.PolyFlags & PF_Selected)!=0;
	if( SurfaceVerts.Num()<VertexCount )
		SurfaceVerts.Add( VertexCount - SurfaceVerts.Num() );

	// The shadows traced on its light map (PLAN.md M78), if Render gave its
	// lights.
	QWORD Shadows = Tracing() ? TraceSurfaceShadows( Frame, Surface, Facet ) : 0;
	ShadowKind = SCENE_Shadows;

	if( UseMultitexture && Surface.LightMap!=NULL && Surface.MacroTexture==NULL )
	{
		// The texture and its light map in one pass. PF_Memorized stands
		// for multitexturing.
		SetTexture( 0, *Surface.Texture, Surface.PolyFlags, 0 );
		SetTexture( 1, *Surface.LightMap, 0, 0 );
		SetBlending( Surface.PolyFlags|PF_Memorized );
		DWORD Clr = FColor(Stages[0].MaxColor * Stages[1].MaxColor).TrueColor() | 0xff000000;
		ShadowData = Shadows;
		INT n=0;
		for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
		{
			FHardwareVertex* V = AddFan( Poly->NumPts );
			for( INT i=0; i<Poly->NumPts; i++, n++, V++ )
			{
				V->Diffuse	= Clr;
				V->SX		= Poly->Pts[i]->ScreenX + Frame->XB - 0.5f;
				V->SY		= Poly->Pts[i]->ScreenY + Frame->YB - 0.5f;
				V->RHW		= Poly->Pts[i]->RZ * Frame->RProj.Z;
				V->SZ		= ProjectionZ33 + ProjectionZ43 * V->RHW;
				FVector TexPlane = *(FVector*)Poly->Pts[i] - Facet.MapCoords.Origin;
				FLOAT u = Facet.MapCoords.XAxis | TexPlane;
				FLOAT v = Facet.MapCoords.YAxis | TexPlane;
				V->U0 = (u - Surface.Texture->Pan.X) * Stages[0].UScale;
				V->V0 = (v - Surface.Texture->Pan.Y) * Stages[0].VScale;
				V->U1 = (u - Surface.LightMap->Pan.X + 0.5f * Surface.LightMap->UScale) * Stages[1].UScale;
				V->V1 = (v - Surface.LightMap->Pan.Y + 0.5f * Surface.LightMap->VScale) * Stages[1].VScale;
				FSurfaceVertex& S = SurfaceVerts(n);
				S.SX = V->SX; S.SY = V->SY; S.SZ = V->SZ; S.RHW = V->RHW; S.U = u; S.V = v;
			}
			StatPolys++;
		}
		ShadowData = 0;

		// Masked textures: the later passes only where the first drew.
		if( Surface.PolyFlags & PF_Masked )
			States.ZFunc = HCMP_Equal;
	}
	else
	{
		// The texture.
		SetTexture( 0, *Surface.Texture, Surface.PolyFlags, 0 );
		SetBlending( Surface.PolyFlags & ~PF_Memorized );

		// The passes, counted to know which is last: that one scales.
		INT ModulateThings = (Surface.Texture!=NULL) + (Surface.LightMap!=NULL) + (Surface.MacroTexture!=NULL);
		FPlane FinalColor(1,1,1,1);
		DWORD Clr = UpdateModulation( ModulateThings, FinalColor, Stages[0].MaxColor );
		INT n=0;
		for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
		{
			FHardwareVertex* V = AddFan( Poly->NumPts );
			for( INT i=0; i<Poly->NumPts; i++, n++, V++ )
			{
				V->Diffuse	= Clr;
				V->SX		= Poly->Pts[i]->ScreenX + Frame->XB - 0.5f;
				V->SY		= Poly->Pts[i]->ScreenY + Frame->YB - 0.5f;
				V->RHW		= Poly->Pts[i]->RZ * Frame->RProj.Z;
				V->SZ		= ProjectionZ33 + ProjectionZ43 * V->RHW;
				FVector TexPlane = *(FVector*)Poly->Pts[i] - Facet.MapCoords.Origin;
				FLOAT u = Facet.MapCoords.XAxis | TexPlane;
				FLOAT v = Facet.MapCoords.YAxis | TexPlane;
				V->U0 = (u - Surface.Texture->Pan.X) * Stages[0].UScale;
				V->V0 = (v - Surface.Texture->Pan.Y) * Stages[0].VScale;
				FSurfaceVertex& S = SurfaceVerts(n);
				S.SX = V->SX; S.SY = V->SY; S.SZ = V->SZ; S.RHW = V->RHW; S.U = u; S.V = v;
			}
			StatPolys++;
		}

		// Masked textures: the later passes only where the first drew.
		if( Surface.PolyFlags & PF_Masked )
			States.ZFunc = HCMP_Equal;

		// The macrotexture, and then the light map, each a pass of its own.
		for( INT Pass=0; Pass<2; Pass++ )
		{
			FTextureInfo* Info = Pass==0 ? Surface.MacroTexture : Surface.LightMap;
			if( !Info )
				continue;
			FLOAT Half = Pass==0 ? 0.f : 0.5f;
			SetBlending( PF_Modulated );
			SetTexture( 0, *Info, 0, 0 );
			DWORD PassClr = UpdateModulation( ModulateThings, FinalColor, Stages[0].MaxColor );
			ShadowData = Pass==1 ? Shadows : 0;
			n = 0;
			for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
			{
				FHardwareVertex* V = AddFan( Poly->NumPts );
				for( INT i=0; i<Poly->NumPts; i++, n++, V++ )
				{
					const FSurfaceVertex& S = SurfaceVerts(n);
					V->Diffuse	= PassClr;
					V->SX		= S.SX;
					V->SY		= S.SY;
					V->RHW		= S.RHW;
					V->SZ		= S.SZ;
					V->U0		= (S.U - Info->Pan.X + Half * Info->UScale) * Stages[0].UScale;
					V->V0		= (S.V - Info->Pan.Y + Half * Info->VScale) * Stages[0].VScale;
				}
				StatPolys++;
			}
			ShadowData = 0;
		}
	}

	if( Surface.DetailTexture )
	{
		// The detail texture, up to three times finer the closer.
		INT DetailMax = 3;
		FLOAT DetailScale = 1.f;
		FLOAT NearZ = 380.f;
		if( !GIsEditor )
			*Surface.DetailTexture->MaxColor = FColor(255,255,255,255);
		UBOOL AreDetailing = 0;
		while( DetailMax-- > 0 )
		{
			FLOAT InvZ = 1.f / NearZ;
			FLOAT SZ = ProjectionZ33 + ProjectionZ43 * InvZ;
			INT n=0;
			for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
			{
				UBOOL IsNear[32], CountNear=0;
				for( INT i=0; i<Poly->NumPts; i++ )
				{
					IsNear[i] = Poly->Pts[i]->Point.Z < NearZ;
					CountNear += IsNear[i];
				}
				if( CountNear )
				{
					if( !AreDetailing )
					{
						SetBlending( PF_Modulated );
						States.ColorOp0	= HCOLOROP_BlendDiffuseAlpha;
						States.ZBias	= 15;
						SetTexture( 0, *Surface.DetailTexture, 0, 0 );
						AreDetailing = 1;
					}

					// The near part of the polygon, with a vertex where each
					// edge crosses into it.
					FHardwareVertex Near[64];
					appMemzero( Near, sizeof(Near) );
					FHardwareVertex* V = Near;
					for( INT i=0, j=Poly->NumPts-1, m=n+Poly->NumPts-1; i<Poly->NumPts; j=i++, m=n++ )
					{
						const FSurfaceVertex& Sn = SurfaceVerts(n);
						if( IsNear[i] ^ IsNear[j] )
						{
							const FSurfaceVertex& Sm = SurfaceVerts(m);
							FLOAT G = (Poly->Pts[i]->Point.Z - NearZ) / (Poly->Pts[i]->Point.Z - Poly->Pts[j]->Point.Z);
							FLOAT F = 1.f - G;
							V->RHW		= InvZ;
							V->SZ		= SZ;
							V->SX		= (F * Poly->Pts[i]->ScreenX * Poly->Pts[i]->Point.Z + G * Poly->Pts[j]->ScreenX * Poly->Pts[j]->Point.Z) * InvZ + Frame->XB - 0.5f;
							V->SY		= (F * Poly->Pts[i]->ScreenY * Poly->Pts[i]->Point.Z + G * Poly->Pts[j]->ScreenY * Poly->Pts[j]->Point.Z) * InvZ + Frame->YB - 0.5f;
							V->U0		= (F * Sn.U + G * Sm.U - Surface.DetailTexture->Pan.X) * Stages[0].UScale * DetailScale;
							V->V0		= (F * Sn.V + G * Sm.V - Surface.DetailTexture->Pan.Y) * Stages[0].VScale * DetailScale;
							V->Diffuse	= D3DColor( 0x80, 0x80, 0x80, 0 );
							V++;
						}
						if( IsNear[i] )
						{
							V->RHW		= Sn.RHW;
							V->SZ		= Sn.SZ;
							V->SX		= Sn.SX;
							V->SY		= Sn.SY;
							V->U0		= (Sn.U - Surface.DetailTexture->Pan.X) * Stages[0].UScale * DetailScale;
							V->V0		= (Sn.V - Surface.DetailTexture->Pan.Y) * Stages[0].VScale * DetailScale;
							DWORD A		= Min<DWORD>( appRound(100.f * (NearZ / Poly->Pts[i]->Point.Z - 1.f)), 255 );
							V->Diffuse	= D3DColor( 0x80, 0x80, 0x80, A );
							V++;
						}
					}
					n -= Poly->NumPts;
					INT NumNear = V - Near;
					appMemcpy( AddFan(NumNear), Near, NumNear * sizeof(FHardwareVertex) );
					StatPolys++;
				}
				n += Poly->NumPts;
			}
			DetailScale *= 4.223f;
			NearZ /= 4.223f;
		}
		if( AreDetailing )
		{
			States.ColorOp0	= HCOLOROP_Modulate;
			States.ZBias	= 0;
		}
	}
	else if( Surface.FogMap )
	{
		// The fog map, over it all.
		SetBlending( PF_Highlighted );
		SetTexture( 0, *Surface.FogMap, 0, 0 );
		DWORD Clr = FColor(Stages[0].MaxColor).TrueColor() | 0xff000000;
		INT n=0;
		for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
		{
			FHardwareVertex* V = AddFan( Poly->NumPts );
			for( INT i=0; i<Poly->NumPts; i++, n++, V++ )
			{
				const FSurfaceVertex& S = SurfaceVerts(n);
				V->Diffuse	= Clr;
				V->SX		= S.SX;
				V->SY		= S.SY;
				V->RHW		= S.RHW;
				V->SZ		= S.SZ;
				V->U0		= (S.U - Surface.FogMap->Pan.X + 0.5f * Surface.FogMap->UScale) * Stages[0].UScale;
				V->V0		= (S.V - Surface.FogMap->Pan.Y + 0.5f * Surface.FogMap->VScale) * Stages[0].VScale;
			}
			StatPolys++;
		}
	}

	if( IsSelected )
	{
		// The editor's selection: a color added over the surface.
		SetBlending( PF_Translucent|PF_NoOcclude );
		States.AlphaBlendEnable	= 1;
		States.SrcBlend			= HBLEND_One;
		States.DestBlend		= HBLEND_InvSrcColor;
		States.ColorOp0			= HCOLOROP_Disable;
		States.ZFunc			= (Surface.PolyFlags & PF_Masked) ? HCMP_LessEqual : HCMP_Equal;
		States.SpecularEnable	= 1;
		INT n=0;
		for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
		{
			FHardwareVertex* V = AddFan( Poly->NumPts );
			for( INT i=0; i<Poly->NumPts; i++, n++, V++ )
			{
				const FSurfaceVertex& S = SurfaceVerts(n);
				V->SX		= S.SX;
				V->SY		= S.SY;
				V->SZ		= S.SZ;
				V->RHW		= S.RHW;
				V->Specular	= D3DColor( 10, 5, 60, 255 );
				V->Diffuse	= D3DColor( 0, 0, 0, 0 );
			}
			StatPolys++;
		}
		States.ColorOp0			= HCOLOROP_Modulate;
		States.ZFunc			= HCMP_LessEqual;
		States.SpecularEnable	= 0;
		SetBlending( 0 );
	}

	// Masks are done with.
	if( Surface.PolyFlags & PF_Masked )
		States.ZFunc = HCMP_LessEqual;
	unguard;
}

void UHardwareRenderDevice::DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, INT NumPts, DWORD PolyFlags, FSpanBuffer* Span )
{
	guard(UHardwareRenderDevice::DrawGouraudPolygon);
	StatPolys++;
	PolyFlags &= ~PF_Memorized;
	UBOOL DoFog = UseVertexFog && ((PolyFlags & (PF_RenderFog|PF_Translucent|PF_Modulated|PF_Blended|PF_Subtractive))==PF_RenderFog);
	SetTexture( 0, Info, PolyFlags, 0 );
	SetBlending( PolyFlags );

	// The shadows traced on a mesh (PLAN.md M78), if Render gave its lights.
	ShadowData = Tracing() ? TraceActorShadows( PolyFlags ) : 0;
	ShadowKind = SCENE_MeshShadows;

	// With light past the original's ceiling (PLAN.md M82), Render lights a
	// mesh up to 2: the diffuse color stops at full, as before, and what is
	// past it goes in Over, for the lit styles that multiply the texture.
	OverbrightDraw = UnclampedLightMaps && !(PolyFlags & (PF_Blended|PF_Modulated));
	FHardwareVertex* V = AddFan( NumPts );
	for( INT i=0; i<NumPts; i++, V++ )
	{
		FTransTexture* P = Pts[i];
		if( ShadowData )
			LightTraceVertex( *V, *P );
		V->RHW	= P->RZ * Frame->RProj.Z;
		V->SX	= P->ScreenX + Frame->XB - 0.5f;
		V->SY	= P->ScreenY + Frame->YB - 0.5f;
		V->SZ	= ProjectionZ33 + ProjectionZ43 * V->RHW;
		V->U0	= P->U * Stages[0].UScale;
		V->V0	= P->V * Stages[0].VScale;
		if( PolyFlags & PF_Blended )
		{
			// Lit past full (PLAN.md M82), it stops at full, as the
			// original had it.
			FVector Light = P->Light;
			if( UnclampedLightMaps )
				Light = FVector( Min(Light.X, 1.f), Min(Light.Y, 1.f), Min(Light.Z, 1.f) );
			V->Diffuse = D3DColor
			(
				appRound(Light.X * Stages[0].MaxColor.X * BlendRatio * 255.f),
				appRound(Light.Y * Stages[0].MaxColor.Y * BlendRatio * 255.f),
				appRound(Light.Z * Stages[0].MaxColor.Z * BlendRatio * 255.f),
				(INT)(BlendRatio * 255.f)
			);
		}
		else if( PolyFlags & PF_Modulated )
		{
			V->Diffuse = D3DColor( 240, 240, 240, 255 );
		}
		else if( OverbrightDraw )
		{
			FVector Light( P->Light.X * Stages[0].MaxColor.X, P->Light.Y * Stages[0].MaxColor.Y, P->Light.Z * Stages[0].MaxColor.Z );
			if( DoFog )
				V->Specular	= D3DColor( appRound(P->Fog.X*255.f), appRound(P->Fog.Y*255.f), appRound(P->Fog.Z*255.f), 255 );
			V->Diffuse = D3DColor
			(
				appRound(Min(Light.X, 1.f) * 255.f),
				appRound(Min(Light.Y, 1.f) * 255.f),
				appRound(Min(Light.Z, 1.f) * 255.f),
				DoFog ? 120 : 255
			);
			V->Over = D3DColor
			(
				appRound(Clamp(Light.X - 1.f, 0.f, 1.f) * 255.f),
				appRound(Clamp(Light.Y - 1.f, 0.f, 1.f) * 255.f),
				appRound(Clamp(Light.Z - 1.f, 0.f, 1.f) * 255.f),
				0
			);
		}
		else if( DoFog )
		{
			V->Specular	= D3DColor( appRound(P->Fog.X*255.f), appRound(P->Fog.Y*255.f), appRound(P->Fog.Z*255.f), 255 );
			V->Diffuse	= D3DColor
			(
				appRound(P->Light.X * Stages[0].MaxColor.X * 255.f),
				appRound(P->Light.Y * Stages[0].MaxColor.Y * 255.f),
				appRound(P->Light.Z * Stages[0].MaxColor.Z * 255.f),
				120
			);
		}
		else
		{
			V->Diffuse = D3DColor
			(
				appRound(P->Light.X * Stages[0].MaxColor.X * 255.f),
				appRound(P->Light.Y * Stages[0].MaxColor.Y * 255.f),
				appRound(P->Light.Z * Stages[0].MaxColor.Z * 255.f),
				255
			);
		}
	}
	ShadowData = 0;
	OverbrightDraw = 0;
	unguard;
}

void UHardwareRenderDevice::DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, class FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags )
{
	guard(UHardwareRenderDevice::DrawTile);
	StatTiles++;
	PolyFlags &= ~PF_Memorized;
	if( Info.Palette && Info.Palette[128].A!=255 && !(PolyFlags & PF_Translucent) )
		PolyFlags |= PF_Highlighted;
	SetBlending( PolyFlags );
	SetTexture( 0, Info, PolyFlags, 0 );
	FLOAT RZ	= 1.f / Z;
	FLOAT SZ	= ProjectionZ33 + ProjectionZ43 * RZ;
	X			+= Frame->XB - 0.5f;
	Y			+= Frame->YB - 0.5f;
	DWORD Clr	= (PolyFlags & PF_Modulated) ? D3DColor(240,240,240,255) : FColor(Stages[0].MaxColor * Color).TrueColor() | 0xff000000;
	FHardwareVertex* VB = AddFan( 4 );
	VB[0].SX = X;    VB[0].SY = Y;    VB[0].U0 = (U     ) * Stages[0].UScale; VB[0].V0 = (V     ) * Stages[0].VScale;
	VB[1].SX = X;    VB[1].SY = Y+YL; VB[1].U0 = (U     ) * Stages[0].UScale; VB[1].V0 = (V + VL) * Stages[0].VScale;
	VB[2].SX = X+XL; VB[2].SY = Y+YL; VB[2].U0 = (U + UL) * Stages[0].UScale; VB[2].V0 = (V + VL) * Stages[0].VScale;
	VB[3].SX = X+XL; VB[3].SY = Y;    VB[3].U0 = (U + UL) * Stages[0].UScale; VB[3].V0 = (V     ) * Stages[0].VScale;
	for( INT i=0; i<4; i++ )
	{
		VB[i].RHW		= RZ;
		VB[i].SZ		= SZ;
		VB[i].Diffuse	= Clr;
	}
	unguard;
}

void UHardwareRenderDevice::Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 )
{
	guard(UHardwareRenderDevice::Draw2DLine);

	// The color alone, blended as the last polygon was.
	States.ColorOp0 = HCOLOROP_Disable;
	DWORD Clr = FColor(Color).TrueColor() | 0xff000000;
	FLOAT SZ = ProjectionZ33 + ProjectionZ43;
	FHardwareVertex* V = AddLineStrip( 2 );
	V[0].SX = P1.X - 0.5f; V[0].SY = P1.Y - 0.5f;
	V[1].SX = P2.X - 0.5f; V[1].SY = P2.Y - 0.5f;
	for( INT i=0; i<2; i++ )
	{
		V[i].RHW		= 1.f;
		V[i].SZ			= SZ;
		V[i].Diffuse	= Clr;
	}
	States.ColorOp0 = HCOLOROP_Modulate;
	unguard;
}

void UHardwareRenderDevice::Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z )
{
	guard(UHardwareRenderDevice::Draw2DPoint);

	// An outlined box, as Direct3D's device drew it.
	States.ColorOp0 = HCOLOROP_Disable;
	DWORD Clr = FColor(Color).TrueColor() | 0xff000000;
	FLOAT SZ = ProjectionZ33 + ProjectionZ43;
	FHardwareVertex* V = AddLineStrip( 5 );
	V[0].SX = X1 - 0.5f; V[0].SY = Y1 - 0.5f;
	V[1].SX = X2 - 1.5f; V[1].SY = Y1 - 1.f;
	V[2].SX = X2 - 1.5f; V[2].SY = Y2 - 1.5f;
	V[3].SX = X1 - 0.5f; V[3].SY = Y2 - 1.5f;
	V[4].SX = X1 - 0.5f; V[4].SY = Y1 - 0.5f;
	for( INT i=0; i<5; i++ )
	{
		V[i].RHW		= 1.f;
		V[i].SZ			= SZ;
		V[i].Diffuse	= Clr;
	}
	States.ColorOp0 = HCOLOROP_Modulate;
	unguard;
}

//
// The screen flash: the fog color added over the frame, which is scaled.
//
void UHardwareRenderDevice::EndFlash()
{
	guard(UHardwareRenderDevice::EndFlash);
	if( FlashScale!=FVector(.5,.5,.5) || FlashFog!=FVector(0,0,0) )
	{
		FColor C = FColor(FPlane(FlashFog.X, FlashFog.Y, FlashFog.Z, Min(FlashScale.X*2.f,1.f)));
		DWORD Clr = D3DColor( C.R, C.G, C.B, C.A );
		SetBlending( PF_Translucent|PF_NoOcclude );
		States.AlphaBlendEnable	= 1;
		States.SrcBlend			= HBLEND_One;
		States.DestBlend		= HBLEND_SrcAlpha;
		States.ColorOp0			= HCOLOROP_Disable;
		States.ZFunc			= HCMP_Always;
		FLOAT SZ = ProjectionZ33 + ProjectionZ43 * 0.5f;
		FHardwareVertex* V = AddFan( 4 );
		V[0].SX = 0;                     V[0].SY = 0;
		V[1].SX = 0;                     V[1].SY = (FLOAT)Viewport->SizeY;
		V[2].SX = (FLOAT)Viewport->SizeX; V[2].SY = (FLOAT)Viewport->SizeY;
		V[3].SX = (FLOAT)Viewport->SizeX; V[3].SY = 0;
		for( INT i=0; i<4; i++ )
		{
			V[i].RHW		= 0.5f;
			V[i].SZ			= SZ;
			V[i].Diffuse	= Clr;
		}
		States.ColorOp0	= HCOLOROP_Modulate;
		States.ZFunc	= HCMP_LessEqual;
		SetBlending( 0 );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Blending and fog.
-----------------------------------------------------------------------------*/

//
// Sets the render states for polygons with PolyFlags, by Unreal's rules of
// which flag comes first. Only what changed since the last call is set, as
// Direct3D's device did; what other calls set in between stays.
//
void UHardwareRenderDevice::SetBlending( DWORD PolyFlags )
{
	guard(UHardwareRenderDevice::SetBlending);

	// Fogged gouraud polygons, in one pass with the specular color.
	if( (PolyFlags & (PF_RenderFog|PF_Translucent|PF_Modulated))!=PF_RenderFog || !UseVertexFog )
		PolyFlags &= ~PF_RenderFog;
	if( !(PolyFlags & (PF_Translucent|PF_Modulated|PF_Blended|PF_Subtractive)) )
		PolyFlags |= PF_Occlude;
	else if( PolyFlags & PF_Translucent )
		PolyFlags &= ~PF_Masked;

	DWORD Xor = CurrentPolyFlags ^ PolyFlags;
	if( Xor & (PF_Translucent|PF_Modulated|PF_Invisible|PF_Occlude|PF_Masked|PF_Highlighted|PF_NoSmooth|PF_RenderFog|PF_Memorized|PF_Blended|PF_Subtractive) )
	{
		if( Xor & (PF_Invisible|PF_Translucent|PF_Modulated|PF_Highlighted|PF_Blended|PF_Subtractive) )
		{
			if( !(PolyFlags & (PF_Invisible|PF_Translucent|PF_Modulated|PF_Highlighted|PF_Blended|PF_Subtractive)) )
			{
				States.AlphaBlendEnable = 0;
			}
			else if( PolyFlags & PF_Invisible )
			{
				States.AlphaBlendEnable = 1;
				States.SrcBlend = HBLEND_Zero;
				States.DestBlend = HBLEND_One;
			}
			else if( PolyFlags & PF_Translucent )
			{
				States.AlphaBlendEnable = 1;
				States.SrcBlend = HBLEND_One;
				States.DestBlend = HBLEND_InvSrcColor;
			}
			else if( PolyFlags & PF_Subtractive )
			{
				States.AlphaBlendEnable = 1;
				States.SrcBlend = HBLEND_Zero;
				States.DestBlend = HBLEND_SrcColor;
			}
			else if( PolyFlags & PF_Blended )
			{
				States.AlphaBlendEnable = 1;
				States.SrcBlend = HBLEND_SrcAlpha;
				States.DestBlend = HBLEND_InvSrcAlpha;
			}
			else if( PolyFlags & PF_Modulated )
			{
				States.AlphaBlendEnable = 1;
				States.SrcBlend = HBLEND_DestColor;
				States.DestBlend = HBLEND_SrcColor;
			}
			else if( PolyFlags & PF_Highlighted )
			{
				States.AlphaBlendEnable = 1;
				States.SrcBlend = HBLEND_One;
				States.DestBlend = HBLEND_InvSrcAlpha;
			}
		}
		if( Xor & PF_Invisible )
		{
			// (Over what was just set, as Direct3D's device had it.)
			States.AlphaBlendEnable = (PolyFlags & PF_Invisible)!=0;
			States.SrcBlend = HBLEND_Zero;
			States.DestBlend = HBLEND_One;
		}
		if( Xor & PF_Occlude )
			States.ZWriteEnable = (PolyFlags & PF_Occlude)!=0;
		if( Xor & PF_Masked )
			States.AlphaTestEnable = (PolyFlags & PF_Masked)!=0;
		if( Xor & PF_NoSmooth )
			States.PointFilter0 = (PolyFlags & PF_NoSmooth)!=0;
		if( Xor & PF_RenderFog )
			States.SpecularEnable = (PolyFlags & PF_RenderFog)!=0;
		if( Xor & PF_Memorized )
			States.ColorOp1 = (PolyFlags & PF_Memorized)!=0;
		CurrentPolyFlags = PolyFlags;
	}

	// Distance fog: black for what blends, none for what modulates.
	if( FogDistance>0.f )
	{
		if( PolyFlags & (PF_Translucent|PF_Modulated|PF_Highlighted|PF_Blended|PF_Subtractive) )
		{
			if( PolyFlags & PF_Modulated )
				SetFogActive( 0, 0 );
			else
				SetFogActive( 1, 1 );
		}
		else SetFogActive( 1, 0 );
	}
	unguard;
}

//
// Turns the distance fog on or off, to black if bBlack.
//
void UHardwareRenderDevice::SetFogActive( UBOOL bActive, UBOOL bBlack )
{
	if( bActive && FogDistance>0.f )
	{
		States.FogEnable = 1;
		if( bBlack )
		{
			if( !FogColorIsBlack && !FogIsBlack )
			{
				States.FogColor = FColor(0,0,0,0);
				FogIsBlack = 1;
			}
		}
		else if( FogIsBlack )
		{
			States.FogColor = FogColor;
			FogIsBlack = 0;
		}
	}
	else States.FogEnable = 0;
}

//
// Sets the distance at which the fog is full, 0 for none; a negative one
// leaves it as it is.
//
UBOOL UHardwareRenderDevice::SetFogDistance( FLOAT Distance, FColor Color )
{
	if( !UseDistanceFog )
		return 0;
	if( Distance>=0.f )
	{
		if( FogDistance!=Distance )
		{
			FogDistance = Distance;
			if( Distance!=0.f )
			{
				States.FogStart	= 0.f;
				States.FogEnd	= Distance;
				States.FogEnable = 1;
				SetFogActive( 1, 0 );
			}
			else SetFogActive( 0, 0 );
		}
		if( FogColor!=Color )
		{
			FogColor = Color;
			States.FogColor = Color;
		}
		FogColorIsBlack = Color==FColor(0,0,0,0);
	}
	return 1;
}

UBOOL UHardwareRenderDevice::SetBlendRatio( FLOAT Ratio )
{
	BlendRatio = Ratio;
	return 1;
}

UBOOL UHardwareRenderDevice::SetDepthBias( FLOAT Bias )
{
	return 0;
}

UBOOL UHardwareRenderDevice::SetZBufferTest( EZBufferTest Test )
{
	switch( (INT)Test )
	{
		case ZTEST_Less:			States.ZFunc = HCMP_Less;			break;
		case ZTEST_LessEqual:		States.ZFunc = HCMP_LessEqual;		break;
		case ZTEST_Equal:			States.ZFunc = HCMP_Equal;			break;
		case ZTEST_GreaterEqual:	States.ZFunc = HCMP_GreaterEqual;	break;
		case ZTEST_Greater:			States.ZFunc = HCMP_Greater;		break;
		case ZTEST_Always:			States.ZFunc = HCMP_Always;			break;
	}
	return 1;
}

/*-----------------------------------------------------------------------------
	Textures.
-----------------------------------------------------------------------------*/

//
// Makes a texture current on a stage, from the cache, or converted and
// uploaded as Direct3D's device did: 8 bits a channel, paletted ones
// through their palette (with color 0 clear when masked), light maps
// doubled from their 7 bits.
//
void UHardwareRenderDevice::SetTexture( INT Stage, FTextureInfo& Info, DWORD PolyFlags, UBOOL Precache )
{
	guard(UHardwareRenderDevice::SetTexture);
	if( Stages[Stage].TextureCacheID==Info.CacheID && Stages[Stage].Texture )
		return;

	FHardwareTexture* Tex = Textures.FindRef( Info.CacheID );
	if( !Tex )
	{
		// The format. (The engine passes DXT1 only to devices that say
		// they take it; this one doesn't, as Direct3D's didn't.)
		UBOOL BC1 = Info.Format==TEXF_DXT1 && SupportsTC && SupportsBC;

		// Too large textures start further down their mipmaps.
		Info.bRealtimeChanged = 1;
		INT FirstMip=0, USize=0, VSize=0;
		while( (USize=Info.Mips[FirstMip]->USize)>MAX_TEX_SIZE || (VSize=Info.Mips[FirstMip]->VSize)>MAX_TEX_SIZE )
			if( ++FirstMip>=Info.NumMips )
				appErrorf( TEXT("%s: a texture too large without the mipmaps to make it smaller: '%s'"), ApiName(), Info.Texture ? Info.Texture->GetFullName() : TEXT("NULL") );

		// Direct3D's device took textures at least 4 texels a side, and
		// no more than twice as long as wide; it tiled smaller or narrower
		// ones up to that.
		for( ; ; )
		{
			if( USize<4 || USize*2<VSize )
				USize *= 2;
			else if( VSize<4 || VSize*2<USize )
				VSize *= 2;
			else
				break;
		}

		// Its mipmaps went down to the smaller side's 2 texels; of those,
		// the ones the texture has.
		INT Levels = Clamp<INT>( Info.NumMips - FirstMip, 1, Min(appCeilLogTwo(USize), appCeilLogTwo(VSize)) );

		Tex = CreateTexture( Info.CacheID, BC1, USize, VSize, Levels );
		Tex->FirstMip	= FirstMip;
		Tex->UScale		= 1.f / (USize * (1<<FirstMip) * Info.UScale);
		Tex->VScale		= 1.f / (VSize * (1<<FirstMip) * Info.VScale);
		Textures.Set( Info.CacheID, Tex );
	}

	// The texture's data, when it changed.
	if( Info.bRealtimeChanged || (Info.Format==TEXF_RGBA7 && GET_COLOR_DWORD(*Info.MaxColor)==0xffffffff) )
	{
		Info.CacheMaxColor();
		Tex->MaxColor = FColor(255,255,255,1);
		Tex->HalfLight = UnclampedLightMaps && !Tex->BC1 && Info.Format!=TEXF_P8;
		if( Info.Format==TEXF_P8 )
		{
			for( INT i=0; i<NUM_PAL_COLORS; i++ )
				AlphaPalette[i] = D3DColor( Info.Palette[i].R, Info.Palette[i].G, Info.Palette[i].B, Info.Palette[i].A );
			if( PolyFlags & PF_Masked )
				AlphaPalette[0] = 0;
		}
		StartUpload( Tex );
		for( INT Level=0; Level<Tex->Levels; Level++ )
		{
			FMipmapBase* Mip = Info.Mips[Tex->FirstMip + Level];
			INT LevelU = Max( Tex->USize>>Level, 1 );
			INT LevelV = Max( Tex->VSize>>Level, 1 );
			INT Pitch;
			if( Tex->BC1 )
			{
				// The blocks as they are, in rows of blocks.
				INT RowSize = ((LevelU+3)/4) * 8, Rows = (LevelV+3)/4;
				BYTE* Dest = UploadLevel( Tex, Level, RowSize, Rows, Pitch );
				INT Size = Mip->DataPtr ? Min( RowSize*Rows, Mip->USize*Mip->VSize/2 ) : 0;
				for( INT Row=0; Row<Rows; Row++ )
				{
					INT Count = Clamp( Size - Row*RowSize, 0, RowSize );
					if( Count )
						appMemcpy( Dest + Row*Pitch, Mip->DataPtr + Row*RowSize, Count );
					if( Count<RowSize )
						appMemzero( Dest + Row*Pitch + Count, RowSize - Count );
				}
				continue;
			}
			BYTE* Dest = UploadLevel( Tex, Level, LevelU*4, LevelV, Pitch );
			for( INT v=0; v<LevelV; v++ )
				appMemzero( Dest + v*Pitch, LevelU*4 );
			if( !Mip->DataPtr )
				continue;
			if( Info.Format==TEXF_P8 )
			{
				// Tiled, if the mipmap is smaller than the level.
				for( INT v=0; v<LevelV; v++ )
				{
					DWORD* Row = (DWORD*)(Dest + v*Pitch);
					for( INT u=0; u<LevelU; u++ )
						Row[u] = AlphaPalette[Mip->DataPtr[(v % Mip->VSize) * Mip->USize + (u % Mip->USize)]];
				}
			}
			else if( Level==0 )
			{
				// Light and fog maps (and, as Direct3D's device had it, any
				// other format): their 7 bits doubled, where they are used.
				// With light past the original's ceiling (PLAN.md M82), Render
				// lets the channels go on to 255, and they go up as they
				// are, with half their light, which the shader doubles.
				const DWORD* Src = (const DWORD*)Mip->DataPtr;
				INT UClamp = Min( Info.UClamp, LevelU ), VClamp = Min( Info.VClamp, LevelV );
				for( INT v=0; v<VClamp; v++ )
				{
					DWORD* Row = (DWORD*)(Dest + v*Pitch);
					if( Tex->HalfLight )
						appMemcpy( Row, Src + v*Info.USize, UClamp*sizeof(DWORD) );
					else for( INT u=0; u<UClamp; u++ )
						Row[u] = Src[v*Info.USize + u] * 2;
				}
			}
		}
		FinishUpload( Tex );
		Info.bRealtimeChanged = 0;
		if( Info.Texture )
			Info.Texture->bRealtimeChanged = 0;
	}
	if( Precache )
		return;

	// The stage.
	Stages[Stage].Texture			= Tex;
	Stages[Stage].UScale			= Tex->UScale;
	Stages[Stage].VScale			= Tex->VScale;
	Stages[Stage].MaxColor			= Tex->MaxColor.Plane();
	Stages[Stage].TextureCacheID	= Info.CacheID;
	Stages[Stage].UseMips			= UseMipmapping && Info.NumMips>1;
	unguard;
}

//
// Whether Render lights past the original's ceiling, for this device to
// draw (PLAN.md M82).
//
UBOOL UHardwareRenderDevice::UnclampedLighting()
{
	return UnclampedLightMaps;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
