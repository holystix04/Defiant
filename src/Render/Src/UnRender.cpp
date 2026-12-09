/*=============================================================================
	UnRender.cpp: the renderer's main functions and its occlusion pipe.
=============================================================================*/

#include "Render.h"
#include "UnNet.h"


// C3DEngine.cpp; called through its import thunk.
void C3DReinitialiseIfNecessary( AActor* Actor );

/*-----------------------------------------------------------------------------
	Class registration.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(URender);

/*-----------------------------------------------------------------------------
	Globals.
-----------------------------------------------------------------------------*/

// The renderer's static members.
DWORD						URender::Stamp;
FMemStack					URender::VectorMem;
UBOOL						URender::DrawingLoneActor;
URender::FStampedPoint*		URender::PointCache;
URender::FDynamicsCache*	URender::DynamicsCache;
INT							URender::NumDynLightSurfs;
INT							URender::NumDynLightLeaves;
INT							URender::MaxSurfLights;
INT							URender::MaxLeafLights;
FActorLink**				URender::SurfLights=NULL;
FVolActorLink**				URender::LeafLights=NULL;
INT							URender::DynLightSurfs[MAX_DYN_LIGHT_SURFS];
INT							URender::DynLightLeaves[MAX_DYN_LIGHT_LEAVES];

// Statistics.
FRenderStats				GStat;

// The renderer.
RENDER_API URender*			GRender;

// What the pipe works on.
INT							GFrameStamp=0;
FSceneNode*					GFrame;
FBspNode*					GNodes;
FBspSurf*					GSurfs;
FVert*						GVerts;
TArray<FVector>*			GPoints;

/*-----------------------------------------------------------------------------
	Starting and stopping.
-----------------------------------------------------------------------------*/

//
// Constructor.
//
URender::URender()
{
	guard(URender::URender);

	// Check the sizes the renderer relies on.
	if( sizeof(*this)!=GetClass()->GetPropertiesSize() )
		GError->Logf( TEXT("Render size mismatch: C=%i U=%i"), sizeof(*this), GetClass()->GetPropertiesSize() );
	check((INT) FBspNode::MAX_NODE_VERTICES<=(INT) FPoly::MAX_VERTICES);
	check(sizeof(FVector)==12);
	check(sizeof(FRotator)==12);
	check(sizeof(FCoords)==48);

	unguard;
}

//
// Nothing to set up for the class.
//
void URender::StaticConstructor()
{
	guard(URender::StaticConstructor);
	unguard;
}

//
// Start the renderer and allocate what it keeps between frames.
//
void URender::Init( UEngine* InEngine )
{
	guard(URender::Init);

	// Scratch memory.
	GDynMem.Init( 65536 );
	GSceneMem.Init( 32768 );

	// The engine.
	URenderBase::Init( InEngine );

	// There is only one renderer.
	GRender = this;

	// Defaults.
	NumDynLightSurfs		= 0;
	NumDynLightLeaves		= 0;
	GlobalMeshLOD			= 1.f;
	GlobalShapeLOD			= 1.f;
	GlobalShapeLODAdjust	= 1.f;
	ShapeLODMode			= 1;
	ShapeLODFix				= 1.f;

	// What is kept per point and per node.
	PointCache    = (FStampedPoint *)appMalloc( MAX_POINTS * sizeof(FStampedPoint ), TEXT("FStampedPoint" ) );
	DynamicsCache = (FDynamicsCache*)appMalloc( MAX_NODES  * sizeof(FDynamicsCache), TEXT("FDynamicsCache") );
	appMemzero( DynamicsCache, MAX_NODES * sizeof(FDynamicsCache) );
	GCache.Flush();
	for( INT i=0; i<MAX_POINTS; i++ )
		PointCache[i].Stamp = Stamp;
	VectorMem.Init( 16384 );

	// Start counting.
	STAT(appMemzero(&GStat,sizeof(GStat)));

	// Lighting.
	GLightManager->Init();

	debugf( NAME_Init, TEXT("Rendering initialized") );
	unguard;
}

//
// Shut the renderer down.
//
void URender::Destroy()
{
	guard(URender::Destroy);

	GDynMem.Exit();
	GSceneMem.Exit();

	appFree( PointCache );
	appFree( DynamicsCache );
	if( SurfLights ) appFree(SurfLights);
	if( LeafLights ) appFree(LeafLights);

	GLightManager->Exit();
	VectorMem.Exit();

	debugf( NAME_Exit, TEXT("Rendering shut down") );

	Super::Destroy();
	unguard;
}

//
// Give the render device every texture that may be drawn.
//
void URender::Precache( UViewport* Viewport )
{
	guard(URender::Precache);
	for( TObjectIterator<UModel> ItM; ItM; ++ItM )
	{
		for( INT i=0; i<ItM->Surfs.Num(); i++ )
		{
			UTexture* It = ItM->Surfs(i).Texture;
			if( It )
			{
				guard(LevelTexture);
				FTextureInfo T;
				It->Lock( T, Viewport->LastUpdateTime, -1, Viewport->RenDev );
				Viewport->RenDev->PrecacheTexture( T, It->PolyFlags );
				It->Unlock( T );

				// Some textures were imported without masking.
				ItM->Surfs(i).Texture->PolyFlags |= ItM->Surfs(i).PolyFlags & (PF_Masked|PF_NoSmooth);
				unguardf((TEXT("(%s)"),It->GetPathName()));
			}
		}
	}
	for( TObjectIterator<UTexture> It; It; ++It )
	{
		if( !It->bParametric )
		{
			guard(NormalTexture);
			FTextureInfo T;
			It->Lock( T, Viewport->LastUpdateTime, -1, Viewport->RenDev );
			Viewport->RenDev->PrecacheTexture( T, It->PolyFlags );
			It->Unlock( T );
			unguardf((TEXT("(%s)"),It->GetPathName()));
		}
	}
	unguard;
}

//
// The zone whose fog a zone is drawn with.
//
AZoneInfo* URender::GetFogZone( ULevel* Level, INT iZone )
{
	AZoneInfo* Zone = Level->Model->Zones[iZone].ZoneActor;
	if( !Zone || Zone->DistanceFogging==0 )
		Zone = Level->GetLevelInfo();
	return Zone;
}

/*-----------------------------------------------------------------------------
	Statistics.
-----------------------------------------------------------------------------*/

//
// Show one line of the performance alarms, counted from the bottom of the screen.
//
void VARARGS ShowAlarm( FSceneNode* Frame, INT Line, const TCHAR* Fmt, ... )
{
	TCHAR TempStr[4096];
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), Fmt );

	DOUBLE Bottom = Frame->Y*0.88;
	Frame->Viewport->Canvas->CurX = 0;
	Frame->Viewport->Canvas->CurY = Bottom - (Line+1)*8;
	Frame->Viewport->Canvas->WrappedPrintf( Frame->Viewport->Canvas->SmallFont, 0, TEXT(" %s\n"), TempStr );
}

//
// Follow the average of a time, and show its worst value for a second after it got too high.
//
void CheckAlarm( FSceneNode* Frame, INT Line, FLOAT& Average, FLOAT Value, FLOAT Limit, FLOAT& EndTime, FLOAT& Worst, const TCHAR* Name )
{
	if( EndTime - Frame->Level->TimeSeconds > 1.0 )
		EndTime = Frame->Level->TimeSeconds;
	Average = Average*0.95 + Value*0.05;
	if( Average>Limit && Average>Worst )
	{
		Worst   = Average;
		EndTime = Frame->Level->TimeSeconds + 1.0;
	}
	if( Worst>0.0 && EndTime>Frame->Level->TimeSeconds )
		ShowAlarm( Frame, Line, TEXT("%s: %03.1f"), Name, Worst );
	else
		Worst = 0;
}

void URender::DrawStats( FSceneNode* Frame )
{
	guard(URender::DrawStats);
	TCHAR TempStr[256];

	EndTime          = appSeconds();
	FTime FrameTime  = EndTime - LastEndTime;
	FTime RenderTime = EndTime - StartTime;

	// The frame rate line.
	Frame->Viewport->Canvas->Color = FColor(255,255,255);
	if( FpsStats )
	{
		Frame->Viewport->Canvas->CurX=0;
		Frame->Viewport->Canvas->CurY=Frame->Y-10;
		Frame->Viewport->Canvas->WrappedPrintf
		(
			Frame->Viewport->Canvas->SmallFont,
			1,
			TEXT("Frame=%05.1f MSEC Render=%05.1f MSEC Nodes=%03i Polys=%03i"),
			FrameTime*1000.0,
			RenderTime*1000.0,
			NodesDraw,
			PolysDraw
		);
	}
	Frame->Viewport->Canvas->CurX=0;
	Frame->Viewport->Canvas->CurY=16;
	if( GlobalStats )
	{
		ShowStat( Frame, TEXT("GLOBAL:") );
		ShowStat
		(
			Frame,
			TEXT("  FRAME=%04.1f: GAME=%04.1f CLI=%04.1f BLIT=%04.1f PLAT=%04.1f"),
			FrameTime*1000.0,
			Engine->GameCycles*GSecondsPerCycle*1000.0,
			(Engine->ClientCycles-Frame->Viewport->GetOuterUClient()->DrawCycles)*GSecondsPerCycle*1000.0,
			Frame->Viewport->GetOuterUClient()->DrawCycles*GSecondsPerCycle*1000.0,
			Abs(FrameTime - Engine->TickCycles*GSecondsPerCycle)*1000.0
		);
		Frame->Viewport->Actor->GetLevel()->GetStats( TempStr );
		ShowStat( Frame, TEXT("  %s"), TempStr );
		ShowStat
		(
			Frame,
			TEXT("  RENDER=%04.1f MESH=%04.1f POLYV=%04.1f ILLUM=%04.1f OCC=%04.1f FILT=%04.1f EX=%04.1f"),
			RenderTime*1000.0,
			GStat.MeshTime*GSecondsPerCycle*1000.0,
			GStat.PolyVTime*GSecondsPerCycle*1000.0,
			GStat.IllumTime*GSecondsPerCycle*1000.0,
			GStat.OcclusionTime*GSecondsPerCycle*1000.0,
			GStat.FilterTime*GSecondsPerCycle*1000.0,
			GStat.ExtraTime*GSecondsPerCycle*1000.0
		);
		ShowStat
		(
			Frame,
			TEXT("  GenTime1=%04.1f GenTime2=%04.1f GenTime3=%04.1f"),
			GCoreStat.Counters[0]*GSecondsPerCycle*1000.0,
			GCoreStat.Counters[1]*GSecondsPerCycle*1000.0,
			GCoreStat.Counters[2]*GSecondsPerCycle*1000.0
		);
		ShowStat( Frame, TEXT(" ") );
	}
	static UBOOL OldNetStats=0;
	if( NetStats )
	{
		UNetConnection* Conn;
		if( Frame->Level->NetDriver && (Conn=Frame->Level->NetDriver->ServerConnection)!=NULL )
		{
			INT ChCount=0;
			for( INT i=0; i<UNetConnection::MAX_CHANNELS; i++ )
				ChCount += (Conn->Channels[i]!=NULL);
			ShowStat( Frame, TEXT("NET (IN/OUT):") );
			ShowStat( Frame, TEXT("  % 4i          Ping"),          (INT)(1000.0*Conn->BestLag) );
			ShowStat( Frame, TEXT("  % 4i          Channels"),      ChCount );
			ShowStat( Frame, TEXT("  % 4i    % 4i  Unordered/Sec"), (INT)Conn->InOrder, (INT)Conn->OutOrder );
			ShowStat( Frame, TEXT(" % 4i%%   % 4i%%  Packet Loss"), (INT)Conn->InLoss, (INT)Conn->OutLoss );
			ShowStat( Frame, TEXT("% 6i  % 6i  Packets/Sec"),       (INT)Conn->InPackets, (INT)Conn->OutPackets );
			ShowStat( Frame, TEXT("% 6i  % 6i  Bunches/Sec"),       (INT)Conn->InBunches, (INT)Conn->OutBunches );
			ShowStat( Frame, TEXT("% 6i%s % 6i%s Bytes/Sec"),       (INT)Conn->InRate, Conn->InRate*0.95>Conn->CurrentNetSpeed ? "*" : " ", (INT)Conn->OutRate, Conn->OutRate*0.95>Conn->CurrentNetSpeed ? "*" : " " );
			ShowStat( Frame, TEXT("% 6i  % 6i  %sSpeed"),           Conn->CurrentNetSpeed, Conn->CurrentNetSpeed, Frame->Level->NetDriver->ServerConnection->URL.HasOption(TEXT("LAN")) ? TEXT("Lan") : TEXT("Net") );
			ShowStat( Frame, TEXT(" ") );
			static FTime SavedTime=0.0;
			if( SavedTime!=Conn->StatUpdateTime )
			{
				SavedTime = Conn->StatUpdateTime;
				if( !OldNetStats )
				{
					debugf( TEXT("Ping  Ch Loss IRate ORate IBnch OBnch  IPkt  OPkt ILoss OLoss") );
					debugf( TEXT("---- --- ---- ----- ----- ----- ----- ----- ----- ----- -----") );
				}
				debugf
				(
					TEXT("% 4i % 3i % 3i%% % 5i % 5i % 5i % 5i % 5i % 5i % 5i % 5i"),
					(INT)(1000.0*Conn->BestLag),
					ChCount,
					(INT)Conn->InLoss,
					(INT)Conn->InRate,
					(INT)Conn->OutRate,
					(INT)Conn->InBunches,
					(INT)Conn->OutBunches,
					(INT)Conn->InPackets,
					(INT)Conn->OutPackets,
					(INT)Conn->InLoss,
					(INT)Conn->OutLoss
				);
			}
		}
	}
	OldNetStats = NetStats;
	if( HardwareStats )
	{
		ShowStat( Frame, TEXT("HARDWARE:") );
		Frame->Viewport->RenDev->GetStats( TempStr );
		ShowStat( Frame, TEXT("  %s"), TempStr );
		ShowStat( Frame, TEXT(" ") );
		Frame->Viewport->RenDev->DrawStats( Frame );
	}
	if( MeshStats )
	{
		ShowStat( Frame, TEXT("MESH: %04.1f"), GStat.MeshTime*GSecondsPerCycle*1000.0 );
		ShowStat
		(
			Frame,
			TEXT("  GetFrame=%04.1f Process=%04.1f LightSet=%04.1f Light=%04.1f"),
			GStat.MeshGetFrameTime*GSecondsPerCycle*1000.0,
			GStat.MeshProcessTime*GSecondsPerCycle*1000.0,
			GStat.MeshLightSetupTime*GSecondsPerCycle*1000.0,
			GStat.MeshLightTime*GSecondsPerCycle*1000.0
		);
		ShowStat
		(
			Frame,
			TEXT("  Sub=%04.1f Clip=%04.1f Tmap=%04.1f"),
			GStat.MeshSubTime*GSecondsPerCycle*1000.0,
			GStat.MeshClipTime*GSecondsPerCycle*1000.0,
			GStat.MeshTmapTime*GSecondsPerCycle*1000.0
		);
		ShowStat
		(
			Frame,
			TEXT("  MeshCount=%i MeshPolyCount=%i MeshSubCount=%i MeshLights=%i MeshVtrics=%i VertLights=%i"),
			GStat.MeshCount,
			GStat.MeshPolyCount,
			GStat.MeshSubCount,
			GStat.MeshLightCount,
			GStat.MeshVtricCount,
			GStat.MeshVertLightCount
		);
		ShowStat( Frame, TEXT(" ") );
	}

	// Performance alarms.
	INT     SavedCurY  = Frame->Viewport->Canvas->CurY;
	AActor* WorstActor = NULL;
	FLOAT   WorstTime  = 0.f;
	if( Engine->PerformanceAlarms )
	{
		ULevel* Level = Frame->Level;
		ShowAlarm( Frame, 1, TEXT("Memory: %.1fMb"), (GMalloc->GetCurrentUsed() + (Engine->Audio ? Engine->Audio->SoundMem : 0))/(1024.f*1024.f) + 9.4f );

		// The slowest actor.
		static FLOAT   TickWorst;
		static FLOAT   TickEnd;
		static AActor* TickActor;
		UBOOL Found=0;
		for( INT i=Level->iFirstDynamicActor; i<Level->Actors.Num(); i++ )
		{
			AActor* Actor = Level->Actors(i);
			if( Actor )
			{
				if( Actor->ScriptCycles>WorstTime && !Actor->IsA(APlayerPawn::StaticClass()) )
				{
					WorstActor = Actor;
					WorstTime  = Actor->ScriptCycles;
				}
				if( Actor==TickActor )
					Found = 1;
			}
		}
		if( WorstTime>0.75 && WorstTime>TickWorst )
		{
			TickWorst = WorstTime;
			TickActor = WorstActor;
			TickEnd   = Level->TimeSeconds + 1.0;
			Found     = 1;
		}
		if( Found && TickWorst>0 && TickEnd>Level->TimeSeconds )
			ShowAlarm( Frame, 2, TEXT("Tick  : %03.1f %s"), TickWorst, TickActor->GetName() );
		else
			TickWorst = 0;

		// The times of the engine's parts.
		static FLOAT ActorAverage,  ActorEnd,  ActorWorst;
		static FLOAT IllumAverage,  IllumEnd,  IllumWorst;
		static FLOAT MeshAverage,   MeshEnd,   MeshWorst;
		static FLOAT OccAverage,    OccEnd,    OccWorst;
		static FLOAT PathAverage,   PathEnd,   PathWorst;
		static FLOAT AudioAverage,  AudioEnd,  AudioWorst;
		static FLOAT RenderAverage, RenderEnd, RenderWorst;
		static FLOAT FrameAverage,  FrameEnd,  FrameWorst;
		CheckAlarm( Frame,  3, ActorAverage,  Level->ActorTickCycles*GSecondsPerCycle*1000.0,    5, ActorEnd,  ActorWorst,  TEXT("Actor ") );
		CheckAlarm( Frame,  4, IllumAverage,  GStat.IllumTime*GSecondsPerCycle*1000.0,           4, IllumEnd,  IllumWorst,  TEXT("Illum ") );
		CheckAlarm( Frame,  5, MeshAverage,   GStat.MeshTime*GSecondsPerCycle*1000.0,            9, MeshEnd,   MeshWorst,   TEXT("Mesh  ") );
		CheckAlarm( Frame,  6, OccAverage,    GStat.OcclusionTime*GSecondsPerCycle*1000.0,       4, OccEnd,    OccWorst,    TEXT("Occ   ") );
		CheckAlarm( Frame,  7, PathAverage,   Level->FindPathCycles*GSecondsPerCycle*1000.0,     1, PathEnd,   PathWorst,   TEXT("Path  ") );
		CheckAlarm( Frame,  8, AudioAverage,  Level->AudioTickCycles*GSecondsPerCycle*1000.0,    3, AudioEnd,  AudioWorst,  TEXT("Audio ") );
		CheckAlarm( Frame,  9, RenderAverage, RenderTime*1000.0,                                40, RenderEnd, RenderWorst, TEXT("Render") );
		CheckAlarm( Frame, 10, FrameAverage,  Min( (FLOAT)FrameTime*1000.f, 1000.f ),           50, FrameEnd,  FrameWorst,  TEXT("Frame ") );

		if( NodesDraw>400 )
			ShowAlarm( Frame, 11, TEXT("Nodes : %d"), NodesDraw );
	}
	Frame->Viewport->Canvas->CurY = SavedCurY;

	if( ActorStats )
	{
		ShowStat( Frame, TEXT("ACTOR:") );
		ShowStat( Frame, TEXT("  NumActors=%i (Static=%i)"), GStat.NumActors, Frame->Level->iFirstDynamicActor );
		ShowStat( Frame, TEXT(" ") );

		// Find the ten actors that take longest on average.
		FLOAT   MinTime   = 0.f;
		INT     NumActive = 0;
		AActor* Worst[10];
		ULevel* Level     = Frame->Level;
		INT i;
		for( i=0; i<10; i++ )
			Worst[i] = NULL;
		for( i=Level->iFirstDynamicActor; i<Level->Actors.Num(); i++ )
		{
			AActor* Actor = Level->Actors(i);
			if( Actor )
			{
				if( !Actor->bForceStasis )
					NumActive++;
				if( !Actor->IsA(APlayerPawn::StaticClass()) )
				{
					if( Actor->ScriptCycles > 0.5 )
					{
						if( Actor->IsA(APawn::StaticClass()) )
							debugf( TEXT("TICK WARNING: %.2f - %s - %s"), Actor->ScriptCycles, Actor->GetName(), *Actor->GetStateName() );
						else
							debugf( TEXT("TICK WARNING: %.2f - %s"), Actor->ScriptCycles, Actor->GetName() );
					}
					if( Actor->ScriptCycles > WorstTime )
					{
						WorstActor = Actor;
						WorstTime  = Actor->ScriptCycles;
					}
					if( Actor->AveScriptCycles > MinTime )
					{
						MinTime  = 100000000.f;
						INT iMin = 10;
						INT j;
						for( j=0 ; j<10; j++ )
						{
							if( !Worst[j] )
							{
								MinTime = 0.f;
								iMin    = j;
								break;
							}
							if( Worst[j]->AveScriptCycles < MinTime )
							{
								MinTime = Worst[j]->AveScriptCycles;
								iMin    = j;
							}
						}
						if( iMin!=10 && (!Worst[iMin] || Worst[iMin]->AveScriptCycles < Actor->AveScriptCycles) )
							Worst[iMin] = Actor;
					}
				}
			}
		}
		if( WorstActor )
			ShowStat( Frame, TEXT("Worst This Tick: %.2f - %32s"), WorstActor->ScriptCycles, WorstActor->GetName() );
		ShowStat( Frame, TEXT("  ----------------------------- TOP TEN WORST ACTORS ----------------------------") );
		ShowStat( Frame, TEXT("   #  avge tick  wrn   log                  name                        state") );
		ShowStat( Frame, TEXT("  -----------------------------------------------------------------------------------") );
		// The loop counter serves again as the rank (it decides the stack slots).
		i = 1;
		for( ;; )
		{
			FLOAT MaxTime = 0.f;
			INT   iMax    = 10;
			INT j;
			for( j=0; j<10; j++ )
			{
				if( Worst[j] && Worst[j]->AveScriptCycles > MaxTime )
				{
					MaxTime = Worst[j]->AveScriptCycles;
					iMax    = j;
				}
			}
			if( iMax==10 || !Worst[iMax] )
				break;

			// Look through the actor that was asked for.
			if( i==Level->GetLevelInfo()->Player->WorstViewTarget )
			{
				Level->GetLevelInfo()->Player->ViewTarget      = Worst[iMax];
				Level->GetLevelInfo()->Player->WorstViewTarget = 0;
			}
			FStateFrame* StateFrame = Worst[iMax]->GetStateFrame();
			const TCHAR* State = StateFrame && StateFrame->StateNode ? StateFrame->StateNode->GetName() : TEXT("None");
			ShowStat
			(
				Frame,
				TEXT("  %2d: %.2f %.2f %4d %4d - %32s - %s"),
				i++,
				Worst[iMax]->AveScriptCycles,
				Worst[iMax]->ScriptCycles,
				Worst[iMax]->NumWarnings,
				Worst[iMax]->NumLogs,
				Worst[iMax]->GetName(),
				State ? State : TEXT("NULL")
			);
			if( i==1 )
				Level->GetLevelInfo()->Player->ViewTarget = Worst[iMax];
			Worst[iMax] = NULL;
		}
		ShowStat( Frame, TEXT(" ") );
		ShowStat( Frame, TEXT("  Active=%i Shutdown=%i"), NumActive, Level->Actors.Num() - Level->iFirstDynamicActor - NumActive );
		ShowStat( Frame, TEXT(" ") );
	}
	if( ShadowStats )
	{
		ShowStat
		(
			Frame,
			TEXT("  SHADOW: Num=%i Time=%04.2f Tris=%i"),
			GStat.ShadowCount,
			GStat.ShadowTime*GSecondsPerCycle*1000.0,
			GStat.ShadowTriCount
		);
	}
	if( FogStats )
	{
		ShowStat
		(
			Frame,
			TEXT("  DISTANCE FOG: Time=%04.2f, Illum=%04.2f"),
			GStat.FogTime*GSecondsPerCycle*1000.0,
			GStat.IllumTime*GSecondsPerCycle*1000.0
		);
	}
	if( ZoneStats )
	{
		ShowStat
		(
			Frame,
			TEXT("Zones: Visible=%i/%i Reject=%i"),
			GStat.VisibleZones,
			GStat.NumZones,
			GStat.MaskRejectZones
		);
		ShowStat( Frame, TEXT(" ") );
	}
	if( OcclusionStats )
	{
		ShowStat
		(
			Frame,
			TEXT("Occlusion=%04.1f:"),
			GStat.OcclusionTime*GSecondsPerCycle*1000.0
		);
		ShowStat
		(
			Frame,
			TEXT("   Clip=%04.1f Raster=%04.1f Span=%04.1f Visit=%i/%i Points=%i"),
			GStat.ClipTime*GSecondsPerCycle*1000.0,
			GStat.RasterTime*GSecondsPerCycle*1000.0,
			GStat.SpanTime*GSecondsPerCycle*1000.0,
			GStat.NodesDone,
			GStat.NodesTotal,
			GStat.NumPoints
		);
		ShowStat
		(
			Frame,
			TEXT("   Transform=%i Clip=%i Raster=%i RasterAccept=%i DrawNodes=%i"),
			GStat.NumTransform,
			GStat.NumClip,
			GStat.NumRasterPolys+GStat.NumRasterBoxReject,
			GStat.NumRasterPolys,
			NodesDraw
		);
		ShowStat
		(
			Frame,
			TEXT("   BoxTime=%04.1f BoxChecks=%i BoxBacks=%i BoxIn=%i BoxOutPyr=%i BoxSpanOcc=%i"),
			GStat.BoxTime*GSecondsPerCycle*1000.0,
			GStat.BoxChecks,
			GStat.BoxBacks,
			GStat.BoxIn,
			GStat.BoxOutOfPyramid,
			GStat.BoxSpanOccluded
		);
		ShowStat( Frame, TEXT(" ") );
	}
	if( GameStats )
	{
		ShowStat( Frame, TEXT("GAME:") );
		Frame->Viewport->Actor->GetLevel()->GetStats( TempStr );
		ShowStat( Frame, TEXT("   %s"), TempStr );
		ShowStat( Frame, TEXT(" ") );
	}
	if( CacheStats )
	{
		ShowStat( Frame, TEXT("CACHE:") );
		GCache.Status( TempStr );
		ShowStat( Frame, TEXT("   %s"), TempStr );
		ShowStat( Frame, TEXT(" ") );
	}
	unguard;
}

//
// Show one line of statistics.
//
void URender::ShowStat( FSceneNode* Frame, const TCHAR* Fmt, ... )
{
	TCHAR TempStr[4096];
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), Fmt );

	guard(URender::ShowStat);
	Frame->Viewport->Canvas->WrappedPrintf( Frame->Viewport->Canvas->SmallFont, 0, TEXT(" %s\n"), TempStr );
	unguard;
}

/*-----------------------------------------------------------------------------
	The METRICS overlay.
-----------------------------------------------------------------------------*/

//
// The overlay is a block of lines in the top right corner, in the small
// font at a whole scale that grows with the frame (1 up to 800 lines, 2 at
// 1080, 3 at 1440, 4 at 2160), each line with a shadow so that it reads
// over any scene.
//
struct FMetricsLine
{
	TCHAR	Text[256];
	FColor	Color;
};

static INT MetricsScale( UCanvas* Canvas )
{
	return Max( 1, appRound(Canvas->ClipY/540.f) );
}

static void DrawMetricsLines( UCanvas* Canvas, FMetricsLine* Lines, INT NumLines )
{
	UFont* Font  = Canvas->SmallFont;
	if( !Font )
		return;
	INT    Scale = MetricsScale( Canvas );
	FLOAT  SavedX = Canvas->CurX, SavedY = Canvas->CurY;
	FColor SavedColor = Canvas->Color;

	// The block is as wide as its widest line.
	INT Width = 0, Height = 0;
	for( INT i=0; i<NumLines; i++ )
	{
		INT XL=0, YL=0;
		Canvas->CurX = Canvas->CurY = 0;
		Canvas->WrappedPrint( STY_None, XL, YL, Font, 0, Lines[i].Text );
		Width  = Max( Width, XL );
		Height = Max( Height, YL );
	}
	FLOAT X = Max( 0.f, Canvas->ClipX - (Width + 4) * Scale );
	FLOAT Y = 2 * Scale;
	for( INT i=0; i<NumLines; i++ )
	{
		INT XL=0, YL=0;
		Canvas->Color = FColor(0,0,0);
		Canvas->CurX  = X + Scale;
		Canvas->CurY  = Y + Scale;
		Canvas->WrappedScaledPrint( STY_Normal, XL, YL, Font, 0, Lines[i].Text, Scale );
		Canvas->Color = Lines[i].Color;
		Canvas->CurX  = X;
		Canvas->CurY  = Y;
		Canvas->WrappedScaledPrint( STY_Normal, XL, YL, Font, 0, Lines[i].Text, Scale );
		Y += Height * Scale;
	}
	Canvas->CurX  = SavedX;
	Canvas->CurY  = SavedY;
	Canvas->Color = SavedColor;
}

//
// Green at 60 frames a second or more, yellow from 30, red below.
//
static FColor RateColor( FLOAT Fps )
{
	return Fps>=59.f ? FColor(96,255,96) : Fps>=29.f ? FColor(255,224,64) : FColor(255,80,64);
}

void URender::DrawMetrics( FSceneNode* Frame )
{
	guard(URender::DrawMetrics);
	UViewport* Viewport = Frame->Viewport;
	UClient*   Client   = Viewport->GetOuterUClient();
	UCanvas*   Canvas   = Viewport->Canvas;
	if( !Client || !Canvas || Client->Metrics==METRICS_Off || !GDrawOverlays || GHarness.Active || GIsEditor )
		return;
	const FFrameSummary& S = GFrameMetrics.Summary();
	FMetricsLine Lines[12];
	INT NumLines = 0;
	FColor White(255,255,255);
	#define METRICS_LINE(LineColor,...) \
		{ Lines[NumLines].Color = LineColor; appSprintf( Lines[NumLines].Text, __VA_ARGS__ ); NumLines++; }

	if( Client->Metrics==METRICS_Normal )
	{
		if( S.Frames )
			METRICS_LINE( RateColor(S.Fps), TEXT("%.0f FPS"), S.Fps )
		else
			METRICS_LINE( White, TEXT("-- FPS") )
	}
	else
	{
		// The frames of the last half second.
		METRICS_LINE( RateColor(S.Fps), TEXT("FPS %.1f   1%% low %.1f"), S.Fps, S.LowFps )
		METRICS_LINE( White, TEXT("Frame %.2f ms   min %.2f   max %.2f"), S.AvgMs, S.MinMs, S.MaxMs )

		// Where the last frame's time went: the game's tick, the scene
		// up to here, and the rest of the frame (sound, waiting for the
		// display and the frame-rate limit).
		ULevel* Level = Frame->Level;
		FLOAT GameMs  = Engine->GameCycles * GSecondsPerCycle * 1000.0;
		FLOAT DrawMs  = (appSeconds() - StartTime) * 1000.0;
		METRICS_LINE( White, TEXT("Game %.2f ms (actors %.2f, audio %.2f)   Draw %.2f ms"),
			GameMs,
			Level ? Level->ActorTickCycles * GSecondsPerCycle * 1000.0 : 0.0,
			Level ? Level->AudioTickCycles * GSecondsPerCycle * 1000.0 : 0.0,
			DrawMs )

		// What the renderer drew.
		METRICS_LINE( White, TEXT("Nodes %i   polys %i   zones %i/%i"), NodesDraw, PolysDraw, GStat.VisibleZones, GStat.NumZones )
		METRICS_LINE( White, TEXT("Meshes %i (%i tris)   sprites %i   dynamic lights %i   actors %i"),
			GStat.MeshCount, GStat.MeshPolyCount, GStat.NumSprites, GStat.DynLightActors, GStat.NumActors )

		// What the device drew, and with what; what it traced goes on a
		// line of its own.
		TCHAR DeviceStats[1024] = TEXT("");
		Viewport->RenDev->GetStats( DeviceStats );
		TCHAR* Traced = appStrstr( DeviceStats, TEXT(" traced: ") );
		if( Traced )
			*Traced++ = 0;
		if( appStrlen(DeviceStats)>200 )
			DeviceStats[200] = 0;
		METRICS_LINE( White, TEXT("%s"), DeviceStats )
		if( Traced )
		{
			if( appStrlen(Traced)>200 )
				Traced[200] = 0;
			METRICS_LINE( White, TEXT("%s"), Traced )
		}
		METRICS_LINE( White, TEXT("%s %ix%i   memory %.1f MB"),
			Viewport->RenDev->GetClass()->GetName(),
			Viewport->SizeX, Viewport->SizeY,
			GMalloc->GetCurrentUsed() / (1024.f*1024.f) )
	}
	#undef METRICS_LINE
	DrawMetricsLines( Canvas, Lines, NumLines );
	unguard;
}

/*-----------------------------------------------------------------------------
	Before and after a frame.
-----------------------------------------------------------------------------*/

static FMemMark Mark;

//
// Get ready to render a frame.
//
void URender::PreRender( FSceneNode* Frame )
{
	guard(URender::PreRender);

	// Start counting.
	STAT(appMemzero(&GStat,sizeof(GStat)));
	STAT(appMemzero(&GCoreStat,sizeof(GCoreStat)));
	LastEndTime = EndTime;
	StartTime   = appSeconds();

	// No nodes or polygons yet.
	NodesDraw = 0;
	PolysDraw = 0;

	// Remember the memory stack's top.
	Mark = FMemMark(GMem);

	// New random numbers for the lights.
	GRandoms->Tick( Frame->Viewport->Actor->GetLevel()->GetLevelInfo()->TimeSeconds );
	STAT(GStat.NumActors = Frame->Viewport->Actor->GetLevel()->Actors.Num());

	unguard;
}

//
// The frame is done: show the statistics.
//
void URender::PostRender( FSceneNode* Frame )
{
	guard(URender::PostRender);

	// The statistics, unless the view is a wireframe or a map.
	if( Frame->Viewport->Actor->RendMap==REN_Polys || Frame->Viewport->Actor->RendMap==REN_PolyCuts || Frame->Viewport->Actor->RendMap==REN_DynLight || Frame->Viewport->Actor->RendMap==REN_PlainTex )
		DrawStats( Frame );

	// The METRICS overlay, over everything else, and the settings over it.
	DrawMetrics( Frame );
	GSettingsOverlay.PostRender( Frame );

	unguard;
}

/*-----------------------------------------------------------------------------
	Console commands.
-----------------------------------------------------------------------------*/

//
// The console commands of the renderer.
//
UBOOL URender::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(URender::Exec);
	const TCHAR* Str = Cmd;
	if( ParseCommand(&Str,TEXT("STAT")) )
	{
		if( ParseCommand(&Str,TEXT("Net"      )) ) NetStats       ^= 1;
		if( ParseCommand(&Str,TEXT("Fps"      )) ) FpsStats       ^= 1;
		if( ParseCommand(&Str,TEXT("Global"   )) ) GlobalStats    ^= 1;
		if( ParseCommand(&Str,TEXT("Mesh"     )) ) MeshStats      ^= 1;
		if( ParseCommand(&Str,TEXT("Actor"    )) ) ActorStats     ^= 1;
		if( ParseCommand(&Str,TEXT("Filter"   )) ) FilterStats    ^= 1;
		if( ParseCommand(&Str,TEXT("Reject"   )) ) RejectStats    ^= 1;
		if( ParseCommand(&Str,TEXT("Span"     )) ) SpanStats      ^= 1;
		if( ParseCommand(&Str,TEXT("Zone"     )) ) ZoneStats      ^= 1;
		if( ParseCommand(&Str,TEXT("Light"    )) ) LightStats     ^= 1;
		if( ParseCommand(&Str,TEXT("Occlusion")) ) OcclusionStats ^= 1;
		if( ParseCommand(&Str,TEXT("Game"     )) ) GameStats      ^= 1;
		if( ParseCommand(&Str,TEXT("Soft"     )) ) SoftStats      ^= 1;
		if( ParseCommand(&Str,TEXT("Cache"    )) ) CacheStats     ^= 1;
		if( ParseCommand(&Str,TEXT("PolyV"    )) ) PolyVStats     ^= 1;
		if( ParseCommand(&Str,TEXT("PolyC"    )) ) PolyCStats     ^= 1;
		if( ParseCommand(&Str,TEXT("Illum"    )) ) IllumStats     ^= 1;
		if( ParseCommand(&Str,TEXT("Hardware" )) ) HardwareStats  ^= 1;
		if( ParseCommand(&Str,TEXT("Shadow"   )) ) ShadowStats    ^= 1;
		if( ParseCommand(&Str,TEXT("Fog"      )) ) FogStats       ^= 1;
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("REND")) )
	{
		if     ( ParseCommand(&Str,TEXT("LEAK")) ) LeakCheck ^= 1;
		else if( ParseCommand(&Str,TEXT("T"   )) ) Toggle    ^= 1;
		else return 0;
		Ar.Log( TEXT("Rendering option recognized") );
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("TLOD")) )
	{
		if( !appStrcmp(Str,TEXT("")) )
		{
			Ar.Logf( TEXT("%f"), (FLOAT)GlobalMeshLOD );
			return 1;
		}
		if( appAtof(Str)>0 )
			GlobalMeshLOD = appAtof(Str);
		Ar.Logf( TEXT("Global mesh texture LOD distance %f"), (FLOAT)GlobalMeshLOD );
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("MLOD")) )
	{
		if( !appStrcmp(Str,TEXT("")) )
		{
			Ar.Logf( TEXT("%f"), (FLOAT)GlobalShapeLOD );
			return 1;
		}
		if( appAtof(Str)>0 )
			GlobalShapeLOD = appAtof(Str);
		Ar.Logf( TEXT("Global mesh shape LOD distance %f"), (FLOAT)GlobalShapeLOD );
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("MLMODE")) )
	{
		if( !appStrcmp(Str,TEXT("")) )
		{
			Ar.Logf( TEXT("%i"), (INT)ShapeLODMode );
			return 1;
		}
		if( appAtoi(Str)>=0 )
			ShapeLODMode = appAtoi(Str);
		Ar.Logf( TEXT("Shape LOD draw mode %i"), (INT)ShapeLODMode );
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("MLFIX")) )
	{
		if( !appStrcmp(Str,TEXT("")) )
		{
			Ar.Logf( TEXT("%f"), (FLOAT)ShapeLODFix );
			return 1;
		}
		if( appAtof(Str)>=0 )
			ShapeLODFix = appAtof(Str);
		Ar.Logf( TEXT("Shape LOD scaling fixed at %f"), (FLOAT)ShapeLODFix );
		return 1;
	}
	else return 0;
	unguard;
}

/*--------------------------------------------------------------------------
	Points to the screen.
--------------------------------------------------------------------------*/

//
// Transform a point, find its outcode, and project it if it is inside the view.
// The original's FPU code computed RZ even for a point outside the view.
//
static void Pipe( FTransform& Result, const FSceneNode* Frame, const FVector& InVector )
{
	Result.Point = InVector.TransformPointBy( Frame->Coords );
	Result.ComputeOutcode( Frame );
	Result.RZ = Frame->Proj.Z / Result.Point.Z;
	if( !Result.Flags )
	{
		Result.ScreenX = Result.Point.X * Result.RZ + Frame->FX15;
		Result.ScreenY = Result.Point.Y * Result.RZ + Frame->FY15;
		Result.IntY    = appFloor( Result.ScreenY );
	}
}

// Distances of the points from the plane that is being clipped to.
static FLOAT Dot[FBspNode::MAX_FINAL_VERTICES];

/*-----------------------------------------------------------------------------
	Clipping a polygon to a plane.
-----------------------------------------------------------------------------*/

static inline INT Clip( FTransform** Dest, FTransform** Src, INT SrcNum )
{
	INT DestNum=0;
	for( INT i=0,j=SrcNum-1; i<SrcNum; j=i++ )
	{
		if( *(INT*)(Dot+j) >= 0 )
		{
			Dest[DestNum++] = Src[j];
		}
		if( (*(INT*)(Dot+j) ^ *(INT*)(Dot+i)) < 0 )
		{
			FTransform* T = Dest[DestNum++] = New<FTransform>( GDynMem );
			FLOAT Alpha   = Dot[j] / (Dot[j]-Dot[i]);
			T->Point.X    = Src[j]->Point.X + (Src[i]->Point.X-Src[j]->Point.X) * Alpha;
			T->Point.Y    = Src[j]->Point.Y + (Src[i]->Point.Y-Src[j]->Point.Y) * Alpha;
			T->Point.Z    = Src[j]->Point.Z + (Src[i]->Point.Z-Src[j]->Point.Z) * Alpha;
			T->Project( GFrame );
		}
	}
	return DestNum;
}

//
// Bring a node's polygon into view space and cut it to the view.
//
INT URender::ClipBspSurf( INT iNode, FTransform**& Result )
{
	guard(URender::ClipBspSurf);
	static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];

	// The corners, each done once per frame.
	STAT(GStat.NumTransform++);
	FBspNode* Node     = &GNodes[iNode];
	INT       NumPts   = Node->NumVertices;
	FVert*    VertPool = &GVerts[Node->iVertPool];
	BYTE      Outcode  = FVF_OutReject;
	BYTE      AllCodes = 0;
	INT i;
	for( i=0; i<NumPts; i++ )
	{
		INT pPoint = VertPool[i].pVertex;
		FStampedPoint& S = PointCache[pPoint];
		if( S.Stamp != Stamp )
		{
			S.Stamp = Stamp;
			S.Point = new(VectorMem)FTransform;
			Pipe( *S.Point, GFrame, (*GPoints)(pPoint) );
			STAT(GStat.NumPoints++);
		}
		LocalPts[i] = S.Point;
		BYTE Flags  = S.Point->Flags;
		Outcode    &= Flags;
		AllCodes   |= Flags;
	}
	if( Outcode )
		return 0;

	// Cut to each side that some corner lies beyond.
	STAT(GStat.NumClip++);
	FTransform** Pts = LocalPts;
	if( AllCodes )
	{
		if( AllCodes & FVF_OutXMin )
		{
			static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = GFrame->PrjXM * Pts[i]->Point.Z + Pts[i]->Point.X;
			NumPts = Clip( LocalPts, Pts, NumPts );
			if( !NumPts )
				return 0;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutXMax )
		{
			static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = GFrame->PrjXP * Pts[i]->Point.Z - Pts[i]->Point.X;
			NumPts = Clip( LocalPts, Pts, NumPts );
			if( !NumPts )
				return 0;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutYMin )
		{
			static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = GFrame->PrjYM * Pts[i]->Point.Z + Pts[i]->Point.Y;
			NumPts = Clip( LocalPts, Pts, NumPts );
			if( !NumPts )
				return 0;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutYMax )
		{
			static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = GFrame->PrjYP * Pts[i]->Point.Z - Pts[i]->Point.Y;
			NumPts = Clip( LocalPts, Pts, NumPts );
			if( !NumPts )
				return 0;
			Pts = LocalPts;
		}
	}
	if( GFrame->NearClip.W != 0.0 )
	{
		UBOOL Clipped=0;
		for( i=0; i<NumPts; i++ )
		{
			Dot[i] = GFrame->NearClip.PlaneDot(Pts[i]->Point);
			Clipped |= (Dot[i]<0.0);
		}
		if( Clipped )
		{
			static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];
			NumPts = Clip( LocalPts, Pts, NumPts );
			if( !NumPts )
				return 0;
			Pts = LocalPts;
		}
	}
	if( GFrame->FarPlane.W != 0.0 )
	{
		UBOOL Clipped=0;
		for( i=0; i<NumPts; i++ )
		{
			Dot[i] = GFrame->FarPlane.PlaneDot(Pts[i]->Point);
			Clipped |= (Dot[i]<0.0);
		}
		if( Clipped )
		{
			static FTransform* LocalPts[FBspNode::MAX_FINAL_VERTICES];
			NumPts = Clip( LocalPts, Pts, NumPts );
			if( !NumPts )
				return 0;
			Pts = LocalPts;
		}
	}
	Result = Pts;
	return NumPts;
	unguard;
}

/*-----------------------------------------------------------------------------
	Distance fog.
-----------------------------------------------------------------------------*/

//
// Cut the view off where the fog of the frame's zone gets solid.
//
void URender::SetDistanceClipping( FSceneNode* Frame )
{
	AZoneInfo* Zone = GetFogZone( Frame->Level, Frame->ZoneNumber );
	if( Frame->Viewport->GetOuterUClient()->DistanceFogging && Zone->DistanceFogging>0 && !Zone->IsA(ASkyZoneInfo::StaticClass()) )
		Frame->FarPlane = FPlane( 0, 0, -1, Zone->DistanceFogging * -1.f );
}

//
// Tell the render device about the fog. Without fog, nothing is cut off.
//
void URender::SetDistanceFogging( FSceneNode* Frame )
{
	Frame->Level->GetLevelInfo()->Player->Camera->LightType = LT_None;
	AZoneInfo* Zone = GetFogZone( Frame->Level, Frame->ZoneNumber );
	if( !Frame->Viewport->RenDev->SetFogDistance( -Frame->FarPlane.W, Zone->DistanceFogColor ) && Frame->FarPlane.W!=0 )
	{
		Frame->FarPlane       = FPlane( 0, 0, 0, 0 );
		Zone->DistanceFogging = 0;
	}
}

/*-----------------------------------------------------------------------------
	Views.
-----------------------------------------------------------------------------*/

//
// The view of a viewport.
//
FSceneNode* URender::CreateMasterFrame( UViewport* Viewport, FVector Location, FRotator Rotation, FScreenBounds* Bounds )
{
	guard(URender::CreateMasterFrame);

	// Remember where the memory stacks were.
	if( ++SceneCount==1 )
	{
		MemMark   = FMemMark(GMem);
		DynMark   = FMemMark(GDynMem);
		SceneMark = FMemMark(GSceneMem);
	}

	// The viewport's whole screen, and nothing to draw yet.
	FSceneNode* Frame	= new(GSceneMem)FSceneNode;
	Frame->Viewport		= Viewport;
	Frame->X			= Viewport->SizeX;
	Frame->Y			= Viewport->SizeY;
	Frame->XB			= 0;
	Frame->YB			= 0;
	Frame->Level		= Viewport->Actor->GetLevel();
	Frame->Parent		= NULL;
	Frame->Sibling		= NULL;
	Frame->Child		= NULL;
	Frame->iSurf		= INDEX_NONE;
	Frame->Recursion	= 0;
	Frame->Mirror		= 1.f;
	Frame->Recursion	= 0;
	Frame->NearClip		= FPlane(0,0,0,0);
	Frame->Draw[0]		= NULL;
	Frame->Draw[1]		= NULL;
	Frame->Draw[2]		= NULL;
	Frame->Sprite		= NULL;
	Frame->Span			= new(GSceneMem)FSpanBuffer;
	Frame->Span->AllocIndexForScreen( Viewport->SizeX, Viewport->SizeY, &GSceneMem );

	// The view's axes.
	Frame->ComputeRenderCoords( Location, Rotation );

	// The zone the view is in.
	FPointRegion Region	= Viewport->Actor->GetLevel()->Model->PointRegion( Viewport->Actor->GetLevel()->GetLevelInfo(), Frame->Coords.Origin );
	Frame->ZoneNumber	= Region.ZoneNumber;

	// Fog may end the view before the level does.
	Frame->FarPlane		= FPlane(0,0,0,0);
	if( !GIsEditor )
		SetDistanceClipping( Frame );

	return Frame;
	unguard;
}

//
// A master frame is done; the last one gives the memory back.
//
void URender::FinishMasterFrame()
{
	guard(URender::FinishMasterFrame);
	if( --SceneCount==0 )
	{
		MemMark  .Pop();
		DynMark  .Pop();
		SceneMark.Pop();
	}
	check(SceneCount>=0);
	unguard;
}

//
// The view through a portal.
//
FSceneNode* URender::CreateChildFrame(
	FSceneNode*		Parent,
	FSpanBuffer*	Span,
	ULevel*			Level,
	INT				iSurf,
	INT				iZone,
	FLOAT			Mirror,
	const FPlane&	NearClip,
	const FCoords&	Coords,
	FScreenBounds*	Bounds )
{
	guard(URender::CreateChildFrame);

	// Another piece of the same portal may have made it.
	FSceneNode* Frame;
	for( Frame=Parent->Child; Frame; Frame=Frame->Sibling )
	{
		if
		(	Frame->Level==Level
		&&	Frame->iSurf==iSurf
		&&	Frame->Parent==Parent
		&&	Frame->NearClip==NearClip
		&&	Frame->ZoneNumber==iZone )
		{
			// Then it only grows.
			Frame->Span->MergeWith( *Span );
			if( Bounds )
			{
				Frame->PrjXM = Max( Frame->PrjXM, (Bounds->MinX - Frame->FX2)*(-Frame->RProj.Z) );
				Frame->PrjXP = Max( Frame->PrjXP, (Bounds->MaxX - Frame->FX2)*(+Frame->RProj.Z) );
				Frame->PrjYM = Max( Frame->PrjYM, (Bounds->MinY - Frame->FY2)*(-Frame->RProj.Z) );
				Frame->PrjYP = Max( Frame->PrjYP, (Bounds->MaxY - Frame->FY2)*(+Frame->RProj.Z) );
			}
			break;
		}
	}
	if( Frame == NULL )
	{
		// None yet: start from the parent.
		Frame				= new(GSceneMem)FSceneNode(*Parent);
		Frame->Span			= new(GSceneMem)FSpanBuffer;
		Frame->Viewport		= Parent->Viewport;
		Frame->Level		= Level;
		Frame->iSurf		= iSurf;
		Frame->ZoneNumber	= iZone;
		Frame->Recursion	= Parent->Recursion+1;
		Frame->Mirror		= Mirror;
		Frame->NearClip		= NearClip;
		Frame->Coords		= Coords;
		Frame->Uncoords		= Coords.Transpose();	// Its inverse, as the axes are orthogonal.
		Frame->Draw[0]		= NULL;
		Frame->Draw[1]		= NULL;
		Frame->Draw[2]		= NULL;
		Frame->Sprite		= NULL;

		// Link it under its parent.
		Frame->Parent		= Parent;
		Frame->Child		= NULL;
		Frame->Sibling		= Parent->Child;
		Parent->Child		= Frame;

		// The projection, cut down to the portal's extent.
		Frame->ComputeRenderSize();
		if( Bounds )
		{
			Frame->PrjXM = (Bounds->MinX - Frame->FX2)*(-Frame->RProj.Z);
			Frame->PrjXP = (Bounds->MaxX - Frame->FX2)*(+Frame->RProj.Z);
			Frame->PrjYM = (Bounds->MinY - Frame->FY2)*(-Frame->RProj.Z);
			Frame->PrjYP = (Bounds->MaxY - Frame->FY2)*(+Frame->RProj.Z);
		}

		// Its own copy of the spans.
		Frame->Span->AllocIndex( 0, 0, &GSceneMem );
		Frame->Span->MergeWith( *Span );

		// Fog may end the view before the level does.
		Frame->FarPlane		= FPlane(0,0,0,0);
		if( !GIsEditor )
			SetDistanceClipping( Frame );
	}
	return Frame;
	unguard;
}

/*-----------------------------------------------------------------------------
	Polygons to spans.
-----------------------------------------------------------------------------*/

#define MAX_SCREEN_Y 2880

// The polygon that is being rasterized, and its extent.
FRasterSpan HackRaster[MAX_SCREEN_Y];
INT RasterStartY;
INT RasterEndY;
INT RasterStartX;
INT RasterEndX;

static UBOOL SetupRaster( FTransform** Pts, INT NumPts, FSpanBuffer* Span, INT EndY )
{
	guard(SetupRaster);

	// Find the extent.
	RasterStartY = RasterEndY = Pts[0]->IntY;
	RasterStartX = RasterEndX = appFloor( Pts[0]->ScreenX );
	for( INT i=1; i<NumPts; i++ )
	{
		INT Y = Pts[i]->IntY;
		if( Y < RasterStartY )
			RasterStartY = Y;
		else if( Y > RasterEndY )
			RasterEndY = Y;

		INT X = appFloor( Pts[i]->ScreenX );
		if( X < RasterStartX )
			RasterStartX = X;
		else if( X > RasterEndX )
			RasterEndX = X;
	}
	if( RasterStartY<0 || RasterEndY>EndY )
	{
		RasterStartY = Clamp( RasterStartY, 0, EndY );
		RasterEndY   = Clamp( RasterEndY,   0, EndY );
		for( INT i=0; i<NumPts; i++ )
		{
			Pts[i]->IntY    = Clamp( Pts[i]->IntY, 0, EndY );
			Pts[i]->ScreenY = Clamp( Pts[i]->IntY, 0, EndY );
		}
	}

	// Skip it if all of that is hidden.
	if( Span && !Span->BoxIsVisible( RasterStartX, RasterStartY, RasterEndX, RasterEndY ) )
	{
		STAT(GStat.NumRasterBoxReject++);
		return 0;
	}
	STAT(GStat.NumRasterPolys++);

	// Walk down each edge, one scanline at a time.
	FTransform **Last=Pts+NumPts, *P[2], *Top, *Bot;
	for( P[0]=Pts[NumPts-1],P[1]=Pts[0]; Pts<Last; P[0]=*Pts,Pts++,P[1]=*Pts )
	{
		if( P[1]->IntY != P[0]->IntY )
		{
			INT    Index = P[1]->IntY > P[0]->IntY;
			Bot          = P[Index];
			Top          = P[1-Index];
			SWORD* Set   = HackRaster->X + Top->IntY*2 + Index;
			DOUBLE FDX   = 65536.0 * (Bot->ScreenX - Top->ScreenX) / (Bot->ScreenY - Top->ScreenY);
			FLOAT  YAdj  = Top->IntY - Top->ScreenY;
			INT    X     = appFloor( 65536.0 * Top->ScreenX + YAdj * FDX );
			INT    DX    = appFloor( FDX );
			INT    Count = Bot->IntY - Top->IntY;
			while( Count >= 4 )
			{
				X += DX; Set[0] = Unfix(X);
				X += DX; Set[2] = Unfix(X);
				X += DX; Set[4] = Unfix(X);
				X += DX; Set[6] = Unfix(X);
				Set   += 2*4;
				Count -= 4;
			}
			while( Count > 0 )
			{
				X    += DX;
				*Set  = Unfix(X);
				Set  += 2;
				Count--;
			}
		}
	}
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Surfaces around a point.
-----------------------------------------------------------------------------*/

void URender::GetVisibleSurfs( UViewport* Viewport, TArray<INT>& iSurfs )
{
	guard(URender::GetVisibleSurfs);

	// Look in six directions.
	for( INT i=0; i<6; i++ )
	{
		// Turn the player that way.
		FMemMark VectorMark(VectorMem);
		Viewport->Actor->ViewRotation
		=	i==0 ? FRotator(0x4000,0     ,0)
		:	i==1 ? FRotator(0xC000,0     ,0)
		:	i==2 ? FRotator(0     ,0     ,0)
		:	i==3 ? FRotator(0     ,0x8000,0)
		:	i==4 ? FRotator(0     ,0xC000,0)
		:          FRotator(0     ,0x4000,0);
		FSceneNode* Frame = CreateMasterFrame( Viewport, Viewport->Actor->Location, Viewport->Actor->ViewRotation, NULL );

		// Add what is visible.
		UBOOL SavedFogZone = Viewport->RenDev->VolumetricLighting;
		Viewport->RenDev->VolumetricLighting = 0;
		OccludeBsp( Frame );
		for( INT i=0; i<3; i++ )
			for( FBspDrawList* Draw=Frame->Draw[i]; Draw; Draw=Draw->Next )
				iSurfs.AddUniqueItem( Draw->iSurf );
		Viewport->RenDev->VolumetricLighting = SavedFogZone;
		FinishMasterFrame();
		VectorMark.Pop();
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	What is visible.
-----------------------------------------------------------------------------*/

//
// See if any of a box may be visible, and where it is on the screen.
//
UBOOL URender::BoundVisible( FSceneNode* Frame, FBox* Bound, FSpanBuffer* SpanBuffer, FScreenBounds& Result )
{
	guard(URender::BoundVisible);
	STAT(GStat.BoxChecks++);
	STAT(clock(GStat.BoxTime));

	FCoords		BoxDot[2];
	FTransform	Pts[8], *Pt;
	FLOAT       BoxMinZ, BoxMaxZ;
	INT         BoxX, BoxY;
	INT 		BoxMinX, BoxMaxX, BoxMinY, BoxMaxY;
	INT			OutCode;

	// Orthogonal views.
	if( Frame->Viewport->IsOrtho() )
	{
		Project( Frame, Bound->Min, Result.MinX, Result.MinY, NULL );
		Project( Frame, Bound->Max, Result.MaxX, Result.MaxY, NULL );
		if( Result.MinX > Result.MaxX ) Exchange( Result.MinX, Result.MaxX );
		if( Result.MinY > Result.MaxY ) Exchange( Result.MinY, Result.MaxY );
		STAT(unclock(GStat.BoxTime));
		return Result.MaxX>0.0 && Result.MaxY>0.0 && Result.MinX<Frame->FX && Result.MinY<Frame->FY;
	}

	// The view's place against the box's sides.
	FVector NewMin  = Bound->Min - Frame->Coords.Origin;
	FVector NewMax  = Bound->Max - Frame->Coords.Origin;
	INT     HullPos = 0;
	if     ( NewMin.X > 0.0 ) HullPos += 1;
	else if( NewMax.X < 0.0 ) HullPos += 2;
	if     ( NewMin.Y > 0.0 ) HullPos += 3;
	else if( NewMax.Y < 0.0 ) HullPos += 6;
	if     ( NewMin.Z > 0.0 ) HullPos += 9;
	else if( NewMax.Z < 0.0 ) HullPos += 17;

	// All of the screen if the view is inside the box.
	if( HullPos==0 )
	{
		Result.MinX = 0;
		Result.MinY = 0;
		Result.MaxX = Frame->FX;
		Result.MaxY = Frame->FY;
		Result.MinZ = 0;
		STAT(GStat.BoxIn++);
		STAT(unclock(GStat.BoxTime));
		return 1;
	}

	// The box is behind the view if each part of the corners' dot products is.
	BoxDot[0].ZAxis = NewMin * Frame->Coords.ZAxis;
	BoxDot[1].ZAxis = NewMax * Frame->Coords.ZAxis;
	if
	(	BoxDot[0].ZAxis.X<0.0 && BoxDot[0].ZAxis.Y<0.0 && BoxDot[0].ZAxis.Z<0.0
	&&	BoxDot[1].ZAxis.X<0.0 && BoxDot[1].ZAxis.Y<0.0 && BoxDot[1].ZAxis.Z<0.0 )
	{
		STAT(GStat.BoxBacks++);
		STAT(unclock(GStat.BoxTime));
		return 0;
	}

	// The other axes.
	BoxDot[0].XAxis = NewMin * Frame->Coords.XAxis;
	BoxDot[1].XAxis = NewMax * Frame->Coords.XAxis;
	BoxDot[0].YAxis = NewMin * Frame->Coords.YAxis;
	BoxDot[1].YAxis = NewMax * Frame->Coords.YAxis;

	// Outcodes of the corners.
	INT ThisCode, AllCodes;
	BoxMinZ = Pts[0].Point.Z;
	BoxMaxZ = Pts[0].Point.Z;
	OutCode  = 1|2|4|8;
	AllCodes = 0;
	#define CMD(i,j,k,First,P)\
		ThisCode = 0;\
		\
		P.Point.Z = BoxDot[i].ZAxis.X + BoxDot[j].ZAxis.Y + BoxDot[k].ZAxis.Z;\
		if( First || P.Point.Z < BoxMinZ ) BoxMinZ = P.Point.Z;\
		if( First || P.Point.Z > BoxMaxZ ) BoxMaxZ = P.Point.Z;\
		\
		P.Point.X = BoxDot[i].XAxis.X + BoxDot[j].XAxis.Y + BoxDot[k].XAxis.Z;\
		if( Frame->PrjXM * P.Point.Z + P.Point.X < 0 ) ThisCode |= 1;\
		if( Frame->PrjXP * P.Point.Z - P.Point.X < 0 ) ThisCode |= 2;\
		\
		P.Point.Y = BoxDot[i].YAxis.X + BoxDot[j].YAxis.Y + BoxDot[k].YAxis.Z;\
		if( Frame->PrjYM * P.Point.Z + P.Point.Y < 0 ) ThisCode |= 4;\
		if( Frame->PrjYP * P.Point.Z - P.Point.Y < 0 ) ThisCode |= 8;\
		\
		OutCode  &= ThisCode;\
		AllCodes |= ThisCode;
	CMD(0,0,0,1,Pts[0]); CMD(1,0,0,0,Pts[1]); CMD(0,1,0,0,Pts[2]); CMD(1,1,0,0,Pts[3]);
	CMD(0,0,1,0,Pts[4]); CMD(1,0,1,0,Pts[5]); CMD(0,1,1,0,Pts[6]); CMD(1,1,1,0,Pts[7]);
	#undef CMD
	if( OutCode )
	{
		// All outside of one side of the view.
		STAT(GStat.BoxOutOfPyramid++);
		STAT(unclock(GStat.BoxTime));
		return 0;
	}

	// Project the corners, and find their extent.
	Pt       = &Pts[0];
	FLOAT RZ = Frame->Proj.Z / Pt->Point.Z;
	BoxMinX  = BoxMaxX = appFloor( Frame->FX2 + Pt->Point.X * RZ );
	BoxMinY  = BoxMaxY = appFloor( Frame->FY2 + Pt->Point.Y * RZ );
	if( AllCodes & 1 ) BoxMinX = 0;
	if( AllCodes & 2 ) BoxMaxX = Frame->X;
	if( AllCodes & 4 ) BoxMinY = 0;
	if( AllCodes & 8 ) BoxMaxY = Frame->Y;
	Pt++;
	for( INT i=1; i<8; i++,Pt++ )
	{
		FLOAT RZ = Frame->Proj.Z / Pt->Point.Z;
		BoxX     = appFloor( Frame->FX2 + Pt->Point.X * RZ );
		BoxY     = appFloor( Frame->FY2 + Pt->Point.Y * RZ );
		if     ( BoxX < BoxMinX ) BoxMinX = BoxX;
		else if( BoxX > BoxMaxX ) BoxMaxX = BoxX;
		if     ( BoxY < BoxMinY ) BoxMinY = BoxY;
		else if( BoxY > BoxMaxY ) BoxMaxY = BoxY;
	}
	Result.MinX = ::Max(BoxMinX,0);
	Result.MinY = ::Max(BoxMinY,0);
	Result.MaxX = ::Min(BoxMaxX,Frame->X);
	Result.MaxY = ::Min(BoxMaxY,Frame->Y);
	Result.MinZ = ::Max(BoxMinZ,0.f);
	if( !SpanBuffer || SpanBuffer->BoxIsVisible( BoxMinX, BoxMinY, BoxMaxX, BoxMaxY ) )
	{
		STAT(unclock(GStat.BoxTime));
		return 1;
	}
	else
	{
		STAT(GStat.BoxSpanOccluded++);
		STAT(unclock(GStat.BoxTime));
		return 0;
	}
	unguard;
}

enum ENodePass
{
	PASS_Front=0,
	PASS_Plane=1,
};

// What to come back to when a subtree is done.
struct FNodeStack
{
	INT				iNode;
	INT				iFarNode;
	INT				FarOutside;
	INT				Outside;
	ENodePass		Pass;
	FNodeStack*		Next;
};

//
// See if a volumetric light reaches into the cone of a polygon's edge planes.
//
static inline UBOOL VolumetricOccludes( const FVolActorLink* Link, FVector* VolCross, INT NumVolCross )
{
	for( INT i=0; i<NumVolCross; i++ )
		if( (Link->Location | VolCross[i]) > Link->Actor->WorldVolumetricRadius() )
			return 0;
	return 1;
}

//
// Collect the volumetric lights of a leaf.
//
void URender::LeafVolumetricLighting( FSceneNode* Frame, UModel* Model, INT iLeaf )
{
	guardSlow(URender::LeafVolumetricLighting);

	// The level's own volumetric lights.
	FLeaf& Leaf = Model->Leaves(iLeaf);
	if( Leaf.iVolumetric != INDEX_NONE )
	{
		AActor* Actor;
		for( INT i=Leaf.iVolumetric; (Actor=Model->Lights(i))!=NULL; i++ )
		{
			if( Actor->LightingTag!=(INT)Stamp )
			{
				Actor->LightingTag = Stamp;
				if( FDistSquared( Frame->Coords.Origin, Actor->Location ) > Square(Actor->WorldVolumetricRadius()) )
					for( int i=0; i<4; i++ )
						if( Frame->ViewPlanes[i].PlaneDot(Actor->Location) < -Actor->WorldVolumetricRadius() )
							goto Skip;
				FirstVolumetric = new(GDynMem)FVolActorLink( Frame->Coords, Actor, FirstVolumetric, 1 );
				Skip:;
			}
		}
	}

	// The moving ones.
	for( FVolActorLink* Link=LeafLights[iLeaf]; Link; Link=Link->Next )
	{
		if( Link->Volumetric && Link->Actor->LightingTag!=(INT)Stamp )
		{
			Link->Actor->LightingTag = Stamp;
			FirstVolumetric = new(GDynMem)FVolActorLink( *Link, FirstVolumetric );
		}
	}
	unguardSlow;
}

//
// Find what is visible: fill the frame's draw lists, and make child frames
// for the sky, mirrors and warp zones.
//
void URender::OccludeBsp( FSceneNode* Frame )
{
	UModel*				Model;
	FSpanBuffer			ZoneSpanBuffer[FBspNode::MAX_ZONES];
	FSpanBuffer*		SpanBuffer;
	FBspDrawList*		TempDrawList;
	FBspDrawList**		AllPolyDrawLists;
	FBspDrawList*		Merge;
	FBspNode*			Node;
	FBspSurf*			Poly;
	FNodeStack*			Stack;
	FTransform 			**Pts;
	FVector				Origin;
	DWORD				PolyFlags, PolyFlagMask, ExtraPolyFlags;
	QWORD				ActiveZoneMask;
	INT          		iNode,iOriginalNode,iThingZone;
	BYTE				iViewZone;
	BYTE				iZone;
	BYTE				ViewZoneMask;
	INT           		Visible;
	INT					Mergeable;
	INT					Outside;
	INT					Pass;
	INT					NumPts;
	INT					IsVolumetric;
	INT					DrawBin;
	INT					NumActiveZones;
	BYTE				ActiveZones[64];
	guard(URender::OccludeBsp);

	// An empty level shows nothing.
	Model = Frame->Level->Model;
	check(Frame->Level->Model->Nodes.Num()<=MAX_NODES);
	check(Frame->Level->Model->Points.Num()<=MAX_POINTS);
	if( !Model->Nodes.Num() )
		return;

	// Time the rest.
	STAT(clock(GStat.OcclusionTime));
	Stamp++;

	// What the walk needs.
	UViewport* Viewport = Frame->Viewport;
	URenderDevice* RenDev = Viewport->RenDev;
	TempDrawList		= new(GMem)FBspDrawList;
	AllPolyDrawLists	= new(GMem,MEM_Zeroed,Model->Surfs.Num())FBspDrawList*;
	Origin				= Frame->Coords.Origin;
	iViewZone			= Frame->ZoneNumber;
	ViewZoneMask		= iViewZone ? ~0 : 0;
	NumActiveZones		= 1;
	ActiveZones[0]		= iViewZone;
	ActiveZoneMask		= ((QWORD)1) << iViewZone;
	IsVolumetric		= RenDev->VolumetricLighting && RenDev->SupportsFogMaps && Viewport->Actor->Region.Zone->bFogZone;
	PolyFlagMask		= (Viewport->Actor->ShowFlags & SHOW_PlayerCtrl) ? ~0 : ~PF_Invisible;
	ExtraPolyFlags		= Viewport->ExtraPolyFlags;
	FirstVolumetric		= NULL;
	GFrame				= Frame;
	GNodes				= &Model->Nodes(0);
	GSurfs				= &Model->Surfs(0);
	GVerts				= &Model->Verts(0);
	GPoints				= &Model->Points;
	FLOAT TimeSeconds	= Frame->Level->GetLevelInfo()->TimeSeconds;
	Model->Zones[iViewZone].LastRenderTime = TimeSeconds;

	// The nodes that are drawn in any case.
	INT   iForceRender	= 0;
	UBOOL ForceRender	= 0;

	// Inside a warp zone, all there is to see is on its other side.
	AWarpZoneInfo* Warp = (AWarpZoneInfo*)Model->Zones[iViewZone].ZoneActor;
	if( Warp && Warp->IsA(AWarpZoneInfo::StaticClass()) && Warp->OtherSideActor && Warp->OtherSideLevel )
	{
		guard(HandleInWarp);
		CreateChildFrame
		(
			Frame,
			Frame->Span,
			Frame->Level,
			INDEX_NONE,
			Warp->OtherSideActor->iWarpZone,
			Frame->Mirror,
			Frame->NearClip,
			Frame->Coords * Warp->WarpCoords * Warp->OtherSideActor->WarpCoords.Transpose(),
			NULL
		);
		STAT(unclock(GStat.OcclusionTime));
		unguard;
		return;
	}

	// Only the view's own zone is open at first.
	INT i;
	for( i=0; i<FBspNode::MAX_ZONES; i++ )
		ZoneSpanBuffer[i].AllocIndex(0,0,&GDynMem);
	ZoneSpanBuffer[iViewZone] = *Frame->Span;

	// The tree walk keeps its own stack.
	Stack				= New<FNodeStack>(GMem);
	Stack->Next			= NULL;
	iNode				= 0;
	Outside				= Model->RootOutside;
	Pass				= PASS_Front;

	// Walk the tree, near side first.
	for( ;; )
	{
		Node = &GNodes[iNode];

		// Pass 1: Reject the node if it's hidden, then go into its front.
		if( Pass==PASS_Front )
		{
			// Skip what lies only in zones that are not visible yet.
			if( iViewZone && !(Node->ZoneMask & ActiveZoneMask) )
			{
				STAT(GStat.MaskRejectZones++);
				goto PopStack;
			}

			// Skip what lies in a hidden box. Most boxes are not tested every frame.
			if
			(	Node->iRenderBound!=INDEX_NONE
			&&	(!Frame->Level->BrushTracker || !Frame->Level->BrushTracker->SurfIsDynamic(Node->iSurf))
			&&	((Node->NodeFlags&NF_BoxOccluded) || !((iNode^GFrameStamp)&15)) )
			{
				Node->NodeFlags &= ~NF_BoxOccluded;
				FScreenBounds Results;
				if( !BoundVisible( Frame, &Model->Bounds(Node->iRenderBound), iViewZone?NULL:&ZoneSpanBuffer[0], Results ) )
				{
					Node->NodeFlags |= NF_BoxOccluded;
					goto PopStack;
				}
				if( iViewZone )
				{
					INT i;
					for( i=0; i<NumActiveZones; i++ )
					{
						BYTE iZone = ActiveZones[i];
						if
						(	(Node->ZoneMask & ((QWORD)1<<iZone))
						&&	(ZoneSpanBuffer[iZone].BoxIsVisible((INT)Results.MinX,(INT)Results.MinY,(INT)Results.MaxX,(INT)Results.MaxY)) )
							break;
					}
					if( i==NumActiveZones )
					{
						STAT(GStat.BoxSpanOccluded++);
						Node->NodeFlags |= NF_BoxOccluded;
						goto PopStack;
					}
				}
			}

			// Pass the moving things down the tree.
			for( FDynamicItem* Item = Dynamic(iNode,0); Item; Item=Item->FilterNext )
				Item->Filter( Viewport, Frame, iNode, Outside );

			// Note the far side for later, and take the near side first.
			INT IsFront       = Node->Plane.PlaneDot(Origin) > 0.0;
			Stack->iFarNode   = Node->iChild[1-IsFront];
			Stack->FarOutside = Node->ChildOutside(1-IsFront,Outside);
			if( Node->iChild[IsFront] != INDEX_NONE )
			{
				Stack->iNode		= iNode;
				Stack->Outside		= Outside;
				Stack->Pass  		= PASS_Plane;

				FNodeStack* Next	= Stack;
				Stack				= New<FNodeStack>(GMem);
				Stack->Next			= Next;

				iNode				= Node->iChild[IsFront];
				Outside				= Node->ChildOutside(IsFront,Outside);
				Pass				= PASS_Front;

				continue;
			}
			Pass = PASS_Plane;
		}

		// Pass 2: Process the polygons on the node, then go into its back.
		if( Pass == PASS_Plane )
		{
			// Skip what lies only in zones that are not visible yet.
			if( iViewZone && !(Node->ZoneMask & ActiveZoneMask) )
			{
				STAT(GStat.MaskRejectZones++);
				goto PopStack;
			}

			// The side the view is on, and that side's zone.
			ProcessNode:
			iOriginalNode	= iNode;
			FLOAT Dot		= Node->Plane.PlaneDot(Origin);
			INT IsFront		= Dot>0.0;
			iThingZone		= Node->iZone[IsFront] & ViewZoneMask;

			// Moving things on the near side.
			if( IsVolumetric && Node->iLeaf[IsFront]!=INDEX_NONE )
				LeafVolumetricLighting( Frame, Model, Node->iLeaf[IsFront] );
			if( ZoneSpanBuffer[iThingZone].ValidLines && (Node->ChildOutside(IsFront,Outside)||Toggle) )
				for( FDynamicItem* Item = Dynamic(iNode,1-IsFront); Item; Item=Item->FilterNext )
					Item->PreRender( Viewport, Frame, &ZoneSpanBuffer[iThingZone], iNode, FirstVolumetric );

			// Reject the plane and what is behind it if the view is all in front of it.
			FLOAT Sign = IsFront ? 1.0 : -1.0;
			if
			(	(Sign * (Node->Plane | Frame->ViewSides[0]) > 0.0)
			&&	(Sign * (Node->Plane | Frame->ViewSides[1]) > 0.0)
			&&	(Sign * (Node->Plane | Frame->ViewSides[2]) > 0.0)
			&&	(Sign * (Node->Plane | Frame->ViewSides[3]) > 0.0) )
			{
				if( !ForceRender )
					goto PopStack;
				else
					goto NextCoplanar;
			}

			// Also if it is too far away.
			if
			(	!ForceRender
			&&	Frame->FarPlane.W!=0
			&&	(Sign * Node->Plane.PlaneDot(Frame->FarCorners[0]) > 0.0)
			&&	(Sign * Node->Plane.PlaneDot(Frame->FarCorners[1]) > 0.0)
			&&	(Sign * Node->Plane.PlaneDot(Frame->FarCorners[2]) > 0.0)
			&&	(Sign * Node->Plane.PlaneDot(Frame->FarCorners[3]) > 0.0) )
				goto PopStack;

			// The node's polygon and those in the same plane.
			for( ;; )
			{
				Poly		= &GSurfs[Node->iSurf];
				PolyFlags	= Poly->PolyFlags | ExtraPolyFlags;

				// Surfaces that come later.
				if( !GIsEditor && !ForceRender && (PolyFlags & PF_SpecialPoly) )
					goto NextCoplanar;

				// Facing away, or a portal with no zones.
				if( !IsFront && Dot<-1.0 && !(PolyFlags & (PF_TwoSided|PF_Portal)) )
					goto NextCoplanar;
				if( (PolyFlags & PF_Portal) && iViewZone==0 )
					goto NextCoplanar;

				// The spans of the zone in front.
				iZone         = Node->iZone[IsFront] & ViewZoneMask;
				SpanBuffer    = &ZoneSpanBuffer[iZone];

				// Nothing to do where the zone is already covered.
				if( SpanBuffer->ValidLines <= 0 )
					goto NextCoplanar;

				// Clip it. The sky is not cut off by the distance fog.
				STAT(clock(GStat.ClipTime));
				STAT(GStat.NodesDone++);
				FLOAT SavedW; SavedW = Frame->FarPlane.W;
				if( PolyFlags & PF_FakeBackdrop )
					Frame->FarPlane.W = 0;
				NumPts = ClipBspSurf( iNode, Pts );
				Frame->FarPlane.W = SavedW;
				STAT(unclock(GStat.ClipTime));
				if( !NumPts )
					goto NextCoplanar;

				// Seen from behind, or in a mirror, the corners run the other way.
				if( (!IsFront && (PolyFlags & (PF_TwoSided | PF_Portal))) ^ (Frame->Mirror==-1.f) )
					for( INT i=0; i<NumPts/2; i++ )
						Exchange( Pts[i], Pts[NumPts-i-1] );

				// Its scanlines.
				STAT(clock(GStat.RasterTime));
				if( !SetupRaster( Pts, NumPts, (Node->NodeFlags & NF_PolyOccluded) ? SpanBuffer : NULL, Frame->Y ) )
				{
					STAT(unclock(GStat.RasterTime));
					goto NextCoplanar;
				}
				STAT(unclock(GStat.RasterTime));

				// Add the texture's flags.
				if( Poly->Texture )
					PolyFlags |= Poly->Texture->PolyFlags;
				PolyFlags &= PolyFlagMask;

				// Solid pieces of a surface in one zone are drawn as one.
				Mergeable = !(PolyFlags & (PF_NoOcclude|PF_NoMerge|PF_Portal));
				Merge = NULL;
				if( Mergeable )
				{
					AZoneInfo* ZoneActor = Frame->Level->GetZoneActor(Node->iZone[IsFront]);
					for( Merge=AllPolyDrawLists[Node->iSurf]; Merge; Merge=Merge->SurfNext )
						if( Merge->Zone==ZoneActor )
							break;
				}

				// Spans for this piece.
				TempDrawList->Span.AllocIndex( RasterStartY, RasterEndY, (Merge || !RenDev->SpanBased) ? &GMem : &GDynMem );

				// Clip it to the span buffer, and take it from there if it hides what is behind it.
				STAT(clock(GStat.SpanTime));
				if
				(	!(PolyFlags & PF_NoOcclude)
				||	(PolyFlags & (PF_Portal|PF_Invisible))==(PF_Portal|PF_Invisible)
				||	(PolyFlags & PF_Mirrored) )
					Visible = TempDrawList->Span.CopyFromRasterUpdate( *SpanBuffer, RasterStartY, RasterEndY, HackRaster+RasterStartY );
				else
					Visible = TempDrawList->Span.CopyFromRaster( *SpanBuffer, RasterStartY, RasterEndY, HackRaster+RasterStartY );
				STAT(unclock(GStat.SpanTime));

				// What becomes of the visible spans.
				DrawBin = 1 + ((PolyFlags & PF_NoOcclude)!=0);
				if( !Visible )
				{
					// Something in front covers all of it.
					Node->NodeFlags |= NF_PolyOccluded;
					TempDrawList->Span.Release();
				}
				else if
				(	(PolyFlags & PF_FakeBackdrop)
				&&	(Frame->Level->GetZoneActor(iZone)->SkyZone)
				&&	(Frame->Recursion<MAX_FRAME_RECURSION-1)
				&&	(Viewport->Actor->ShowFlags & SHOW_PlayerCtrl) )
				{
					// Look around from the sky zone instead.
					guard(HandleSkyWarp);
					AZoneInfo* SkyZone = Frame->Level->GetZoneActor(iZone)->SkyZone;
					FCoords Coords = Frame->Coords;
					Coords *= Frame->Coords.Origin;
					Coords /= SkyZone->Rotation;
					Coords /= SkyZone->Location;

					FScreenBounds Bounds;
					Bounds.MinY = RasterStartY;
					Bounds.MaxY = RasterEndY;
					Bounds.MinX = RasterStartX;
					Bounds.MaxX = RasterEndX;

					CreateChildFrame
					(
						Frame,
						&TempDrawList->Span,
						Frame->Level,
						0,
						SkyZone->Region.ZoneNumber,
						Frame->Mirror,
						Frame->NearClip,
						Coords,
						Toggle ? NULL : &Bounds
					);
					unguard;
				}
				else if
				(	(PolyFlags & PF_Mirrored)
				&&	(Frame->Recursion<MAX_FRAME_RECURSION-1)
				&&	(Viewport->Actor->ShowFlags & SHOW_PlayerCtrl) )
				{
					// Look at the level from behind the mirror.
					guard(HandleMirrorWarp);
					if( (PolyFlags & PF_Translucent) && (!RenDev->ShinySurfaces || !Frame->Level->GetLevelInfo()->bHighDetailMode) )
					{
						PolyFlags &= ~PF_Translucent;
						PolyFlags |= PF_Occlude;
						DrawBin = 1;
						goto DrawIt;
					}

					FScreenBounds Bounds;
					Bounds.MinY = RasterStartY;
					Bounds.MaxY = RasterEndY;
					Bounds.MinX = RasterStartX;
					Bounds.MaxX = RasterEndX;

					CreateChildFrame
					(
						Frame,
						&TempDrawList->Span,
						Frame->Level,
						0,
						iZone,
						-Frame->Mirror,
						Node->Plane.TransformPlaneByOrtho( Frame->Coords ).Flip(),
						Frame->Coords.MirrorByPlane(Node->Plane),
						Toggle ? NULL : &Bounds
					);
					DrawBin = 0;
					if( !(PolyFlags & PF_NoOcclude) )
					{
						if( RenDev->SpanBased )
							goto NextCoplanar;
						PolyFlags |= PF_Invisible;
					}
					PolyFlags |= PF_Occlude;
					goto DrawIt;
					unguard;
				}
				else if( (PolyFlags & PF_Portal) && (Viewport->Actor->RendMap!=REN_Zones || (PolyFlags&PF_NoOcclude) ) )
				{
					UBOOL RenderPortal = !(PolyFlags & PF_Invisible);
					BYTE iOppositeZone = Node->iZone[1-IsFront] & ViewZoneMask;
					if( iOppositeZone!=0 && (PolyFlags&PF_NoOcclude) )
					{
						AWarpZoneInfo* Warp = (AWarpZoneInfo*)Model->Zones[iOppositeZone].ZoneActor;
						if( !Warp || !Warp->IsA(AWarpZoneInfo::StaticClass()) || Frame->Recursion>=MAX_FRAME_RECURSION-1 )
						{
							// The zone beyond is seen too, through these spans.
							NormalZone:;
							QWORD OldMask = ActiveZoneMask;
							ActiveZoneMask |= ((QWORD)1)<<iOppositeZone;
							if( ActiveZoneMask != OldMask )
								ActiveZones[NumActiveZones++] = iOppositeZone;
							STAT(clock(GStat.SpanTime));
							if( RenderPortal )
								ZoneSpanBuffer[iOppositeZone].MergeWith( FSpanBuffer( TempDrawList->Span, GDynMem) );
							else
								ZoneSpanBuffer[iOppositeZone].MergeWith( TempDrawList->Span );
							Model->Zones[iOppositeZone].LastRenderTime = TimeSeconds;
							STAT(unclock(GStat.SpanTime));
						}
						else
						{
							// A warp zone whose other side is not linked yet gets a chance.
							if( Warp->OtherSideLevel==NULL || Warp->OtherSideActor==NULL )
							{
								Warp->eventGenerate();
								if( Warp->OtherSideLevel==NULL || Warp->OtherSideActor==NULL )
									goto NormalZone;
							}

							// Look out of the other side.
							guard(HandleWarpPortal);
							CreateChildFrame
							(
								Frame,
								&TempDrawList->Span,
								(ULevel*)Warp->OtherSideLevel,
								Node->iSurf,
								Warp->OtherSideActor->iWarpZone,
								Frame->Mirror,
								(IsFront ? Node->Plane.Flip() : Node->Plane).TransformPlaneByOrtho(Frame->Coords),
								Frame->Coords * Warp->WarpCoords * Warp->OtherSideActor->WarpCoords.Transpose(),
								NULL
							);
							DrawBin = 0;
							if( (PolyFlags & PF_Invisible) && RenDev->SpanBased )
								goto NextCoplanar;
							PolyFlags |= PF_Occlude;
							goto DrawIt;
							unguard;
						}
					}
					if( RenderPortal )
					{
						// The editor may want to see the portal.
						Merge = 0;
						goto DrawIt;
					}
				}
				else if( !(PolyFlags & PF_Invisible) )
				{
					// Something that is drawn here and now.
					DrawIt:

					// The planes through the view and each edge, for the fog lights.
					static FVector VolCross[32];
					INT NumVolCross=0;
					if( FirstVolumetric )
					{
						for( FTransform** P1=Pts,**P2=Pts+NumPts-1; P1<Pts+NumPts; P2=P1++ )
						{
							if( (*P2)->IntY!=INDEX_NONE )
							{
								VolCross[NumVolCross] = (*P1)->Point ^ (*P2)->Point;
								VolCross[NumVolCross] *= DivSqrtApprox(VolCross[NumVolCross].SizeSquared());
								NumVolCross++;
							}
						}
					}

					// Note it in the draw lists.
					if( !Merge )
					{
						// The first piece of its surface here.
						TempDrawList->iNode		 = iNode;
						TempDrawList->iZone		 = Node->iZone[IsFront];
						TempDrawList->Zone       = Frame->Level->GetZoneActor(Node->iZone[IsFront]);
						TempDrawList->iSurf		 = Node->iSurf;
						TempDrawList->PolyFlags	 = PolyFlags;
						TempDrawList->Next       = Frame->Draw[DrawBin];

						// And to the pieces of its surface.
						TempDrawList->SurfNext  = AllPolyDrawLists[Node->iSurf];
						AllPolyDrawLists[Node->iSurf] = TempDrawList;

						// The fog lights that reach it.
						TempDrawList->Volumetrics = NULL;
						for( FVolActorLink* Link=FirstVolumetric; Link; Link=Link->Next )
							if( VolumetricOccludes( Link, VolCross, NumVolCross ) )
								TempDrawList->Volumetrics = new(GDynMem)FActorLink( Link->Actor, TempDrawList->Volumetrics );

						// Hardware wants the corners rather than the spans.
						if( !RenDev->SpanBased )
						{
							FSavedPoly* Saved   = (FSavedPoly*)New<BYTE>(GDynMem,sizeof(FSavedPoly)+NumPts*sizeof(FTransform*));
							Saved->Next         = NULL;
							TempDrawList->Polys = Saved;
							Saved->NumPts       = NumPts;
							for( INT i=0; i<NumPts; i++ )
								Saved->Pts[i] = Pts[i];
							TempDrawList->Span.Release();
						}

						// Order by zone, palette and texture.
						TempDrawList->Key = TempDrawList->Zone->GetIndex() << (32-6);
						if( Poly->Texture )
						{
							TempDrawList->Key += Poly->Texture->GetIndex();
							if( Poly->Texture->Palette )
								TempDrawList->Key += Poly->Texture->Palette->GetIndex() << 12;
						}

						Frame->Draw[DrawBin] = TempDrawList;
						TempDrawList = New<FBspDrawList>(GDynMem);
						PolysDraw++;
					}
					else
					{
						// One more piece of it.
						if( !RenDev->SpanBased )
						{
							// Hardware wants the corners rather than the spans.
							FSavedPoly* Saved   = (FSavedPoly*)New<BYTE>(GDynMem,sizeof(FSavedPoly)+NumPts*sizeof(FTransform*));
							Saved->Next         = Merge->Polys;
							Merge->Polys        = Saved;
							Saved->NumPts       = NumPts;
							for( INT i=0; i<NumPts; i++ )
								Saved->Pts[i] = Pts[i];
						}
						else
						{
							STAT(clock(GStat.SpanTime));
							Merge->Span.MergeWith( TempDrawList->Span );
							STAT(unclock(GStat.SpanTime));
						}
						TempDrawList->Span.Release();

						// The fog lights that reach this piece as well.
						for( FVolActorLink* Link=FirstVolumetric; Link; Link=Link->Next )
						{
							FActorLink* Other;
							for( Other=Merge->Volumetrics; Other; Other=Other->Next )
								if( Other->Actor == Link->Actor )
									break;
							if( Other==NULL && VolumetricOccludes( Link, VolCross, NumVolCross ) )
								Merge->Volumetrics = new(GDynMem)FActorLink( Link->Actor, Merge->Volumetrics );
						}
					}
					Node->NodeFlags &= ~NF_PolyOccluded;
					NodesDraw++;

					// A covered zone needs no more looking at.
					if( SpanBuffer->ValidLines <= 0 )
					{
						INT i, j;
						for( i=0,j=0; i<NumActiveZones; j+=ActiveZones[i++]!=iZone )
							ActiveZones[j] = ActiveZones[i];
						NumActiveZones=j;
						ActiveZoneMask &= ~(((QWORD)1)<<iZone);
						if( NumActiveZones==0 )
							goto DoneRendering;
					}
				}

				NextCoplanar:
				if( ForceRender )
					goto NextForceRender;
				iNode = Node->iPlane;
				if( iNode==INDEX_NONE )
					break;
				Node	= &GNodes[iNode];
				Dot		= Node->Plane.PlaneDot(Origin);
				IsFront	= Dot > 0.0;
			}
			iNode      = iOriginalNode;
			Node       = &GNodes[iNode];
			Dot		   = Node->Plane.PlaneDot( Origin );
			IsFront	   = Dot > 0.0;
			iThingZone = Node->iZone[1-IsFront] & ViewZoneMask;

			// Moving things on the far side.
			if( IsVolumetric && Node->iLeaf[1-IsFront]!=INDEX_NONE )
				LeafVolumetricLighting( Frame, Model, Node->iLeaf[1-IsFront] );
			if( ZoneSpanBuffer[iThingZone].ValidLines && (Node->ChildOutside(1-IsFront,Outside)||Toggle) )
				for( FDynamicItem* Item = Dynamic(iNode,IsFront); Item; Item=Item->FilterNext )
					Item->PreRender( Viewport, Frame, &ZoneSpanBuffer[iThingZone], iNode, FirstVolumetric );

			// Then the far side.
			if( Stack->iFarNode != INDEX_NONE )
			{
				iNode				= Stack->iFarNode;
				Outside				= Stack->FarOutside;
				Pass				= PASS_Front;
				continue;
			}
		}

		// This subtree is done.
		PopStack:
		Stack = Stack->Next;
		if( !Stack )
			break;

		iNode		= Stack->iNode;
		Outside		= Stack->Outside;
		Pass		= Stack->Pass;
	}
	DoneRendering:

	// Now the nodes whose surfaces are drawn in any case.
	if( !ForceRender && !GIsEditor )
	{
		ForceRender = 1;
		NextForceRender:
		if( iForceRender < Model->ForceRenderNodes.Num() )
		{
			iNode = Model->ForceRenderNodes(iForceRender++);
			Node  = &GNodes[iNode];
			goto ProcessNode;
		}
	}

	// Totals.
	STAT(GStat.NumZones += Model->NumZones);
	STAT(GStat.CurZone=iViewZone);
	for( i=0; i<FBspNode::MAX_ZONES; i++ )
		if( ZoneSpanBuffer[i].EndY )
			STAT(GStat.VisibleZones++);

	STAT(unclock(GStat.OcclusionTime));
	unguard;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

//
// Lets the draw lists be sorted in place.
//
struct FBspDrawListPtr
{
	FBspDrawList* Ptr;
	friend inline INT Compare( const FBspDrawListPtr& A, const FBspDrawListPtr& B )
	{
		return A.Ptr->Key - B.Ptr->Key;
	}
};

//
// The coronas on the screen.
//
struct FCoronaLight
{
	AActor* _Actor;
	INT     iActor;
	FLOAT   Bright;
};
#define MAX_CORONA_LIGHTS 32

//
// Brighten the corona of a light that can be seen.
//
static void GAddCorona( FSceneNode* Frame, FCoronaLight* CoronaLights, INT& iFree, AActor* Light, FLOAT Delta )
{
	FCheckResult Hit;
	if
	(	Light->bCorona
	&&	Light->Skin
	&& !Light->bDeleteMe
	&&  Frame->Level->SingleLineCheck( Hit, NULL, Light->Location, Frame->Coords.Origin, TRACE_VisBlocking, FVector(0,0,0) ) )
	{
		INT i;
		for( i=0; i<MAX_CORONA_LIGHTS; i++ )
			if( CoronaLights[i]._Actor == Light )
				break;
		if( i<MAX_CORONA_LIGHTS )
		{
			CoronaLights[i].Bright = Min(1.f,CoronaLights[i].Bright+2.f*Delta);
		}
		else
		{
			while( iFree<MAX_CORONA_LIGHTS && CoronaLights[iFree]._Actor )
				iFree++;
			if( iFree<MAX_CORONA_LIGHTS )
			{
				CoronaLights[iFree]._Actor = Light;
				CoronaLights[iFree].iActor = Light->GetLevel()->GetActorIndex(Light);
				CoronaLights[iFree].Bright = Min(1.f,2.f*Delta);
			}
		}
	}
}

//
// Find what is visible in a scene frame and its children.
//
void URender::OccludeFrame( FSceneNode* Frame )
{
	guard(URender::OccludeFrame);
	UViewport* Viewport = Frame->Viewport;
	ULevel*    Level    = Frame->Level;
	UModel*	   Model    = Level->Model;
	check(Model->Nodes.Num()>0);

	// Tables as large as the level needs.
	if( SurfLights==NULL || Model->Surfs.Num()>MaxSurfLights )
	{
		MaxSurfLights = Model->Surfs.Num();
		SurfLights    = (FActorLink**)appRealloc( SurfLights, MaxSurfLights * sizeof(FActorLink*), TEXT("SurfLights") );
		appMemzero( SurfLights, MaxSurfLights * sizeof(FActorLink*) );
	}
	if( Level->Model->Leaves.Num() && (LeafLights==NULL || Level->Model->Leaves.Num()>MaxLeafLights) )
	{
		MaxLeafLights = Level->Model->Leaves.Num();
		LeafLights    = (FVolActorLink**)appRealloc( LeafLights, MaxLeafLights * sizeof(FVolActorLink*), TEXT("LeafLights") );
		appMemzero( LeafLights, MaxLeafLights * sizeof(FVolActorLink*) );
	}
	NumDynLightSurfs  = 0;
	NumDynLightLeaves = 0;
	NumPostDynamics   = 0;
	PostDynamics      = New<FDynamicsCache*>( GDynMem, Level->Model->Nodes.Num() );

	// Sort the moving things in, then see what shows.
	SetupDynamics( Frame, (Viewport->Actor->bBehindView || Frame->Parent!=NULL) ? NULL : Viewport->Actor->ViewTarget ? Viewport->Actor->ViewTarget : Viewport->Actor );
	OccludeBsp( Frame );

	// Tell the visible surfaces their lights.
	INT i;
	for( i=0; i<3; i++ )
		for( FBspDrawList* Draw=Frame->Draw[i]; Draw; Draw=Draw->Next )
			Draw->SurfLights = SurfLights[Draw->iSurf];

	// Tell the visible actors their leaf's lights.
	if( Level->Model->Leaves.Num() )
		for( FDynamicSprite* Sprite = Frame->Sprite; Sprite; Sprite=Sprite->RenderNext )
			if( Sprite->Actor->Region.iLeaf!=INDEX_NONE )
				Sprite->LeafLights = LeafLights[ Sprite->Actor->Region.iLeaf ];

	// Leave the tables clean for the next frame.
	for( i=0; i<NumPostDynamics; i++ )
	{
		PostDynamics[i]->Dynamics[0] = NULL;
		PostDynamics[i]->Dynamics[1] = NULL;
	}
	for( i=0; i<NumDynLightSurfs; i++ )
	{
		SurfLights[ DynLightSurfs[i] ] = NULL;
	}
	for( i=0; i<NumDynLightLeaves; i++ )
	{
		LeafLights[ DynLightLeaves[i] ] = NULL;
	}

	// The views through portals.
	for( FSceneNode* F=Frame->Child; F; F=F->Sibling )
		OccludeFrame( F );

	unguard;
}

//
// Draw what was found to be visible.
//
void URender::DrawFrame( FSceneNode* Frame )
{
	guard(URender::DrawFrame);
	UViewport* Viewport = Frame->Viewport;
	UModel*	   Model    = Frame->Level->Model;
	check(Model->Nodes.Num()>0);

	// What is seen through portals goes behind.
	for( FSceneNode* F=Frame->Child; F; F=F->Sibling )
		DrawFrame( F );

	// Clear the Z-buffer if something is seen through portals.
	if( Frame->Draw[0] )
		Viewport->RenDev->ClearZ( Frame );

	// Distance fog.
	if( !GIsEditor )
		SetDistanceFogging( Frame );

	// How many there are in each pass.
	INT Num[3]={0,0,0};
	INT Pass;
	for( Pass=0; Pass<3; Pass++ )
		for( FBspDrawList* Draw = Frame->Draw[Pass]; Draw; Draw = Draw->Next )
			Num[Pass]++;

	// Make a list for each pass.
	FBspDrawListPtr* FirstDraw [3];
	FirstDraw[0] = new(GMem,Num[0])FBspDrawListPtr;
	FirstDraw[1] = new(GMem,Num[1])FBspDrawListPtr;
	FirstDraw[2] = new(GMem,Num[2])FBspDrawListPtr;
	FBspDrawListPtr* LastDraw  [3] = {FirstDraw[0],FirstDraw[1],FirstDraw[2]};
	for( Pass=0; Pass<3; Pass++ )
		for( FBspDrawList* Draw = Frame->Draw[Pass]; Draw; Draw = Draw->Next )
			(LastDraw[Pass]++)->Ptr = Draw;
	for( INT i=0; i<Num[0]/2; i++ )
		Exchange( FirstDraw[0][i], FirstDraw[0][Num[0]-i-1] );

	// Solid surfaces may go in any order: fewest texture changes wins.
	Sort( FirstDraw[1], Num[1] );

	// Portals first, then solid things, then the rest.
	for( Pass=0; Pass<3; Pass++ )
	{
		// The surfaces of this pass.
		for( FBspDrawListPtr* DrawPtr = FirstDraw[Pass]; DrawPtr<LastDraw[Pass]; DrawPtr++ )
		{
			// What is drawn.
			FBspDrawList*	Draw = DrawPtr->Ptr;
			FBspSurf*		Surf = &Model->Surfs( Draw->iSurf );

			// The texture's current frame.
			INT BaseMip = -1;
			UTexture* Texture = Surf->Texture ? Surf->Texture->Get(Viewport->CurrentTime) : Viewport->Actor->Level->DefaultTexture;

			// Moving textures.
			FLOAT PanU = Surf->PanU;
			if( Surf->PolyFlags & PF_AutoUPan )
			{
				PanU += ((INT)(Draw->Zone->TexUPanSpeed * Frame->Level->GetLevelInfo()->TimeSeconds * 35.f * 256.0)&0x3ffff)/256.0;
			}
			FLOAT PanV = Surf->PanV;
			if( Surf->PolyFlags & PF_AutoVPan )
			{
				PanV += ((INT)(Draw->Zone->TexVPanSpeed * Frame->Level->GetLevelInfo()->TimeSeconds * 35.f * 256.0)&0x3ffff)/256.0;
			}
			if( Surf->PolyFlags & PF_SmallWavy )
			{
				FLOAT T = Frame->Level->GetLevelInfo()->TimeSeconds;
				PanU += 8.0 * appSin(T) + 4.0 * appCos(2.3*T);
				PanV += 8.0 * appCos(T) + 4.0 * appSin(2.3*T);
			}

			// No maps so far.
			FSurfaceInfo Surface;
			Surface.Level			= Frame->Level;
			Surface.PolyFlags		= Draw->PolyFlags;
			Surface.LightMap		= NULL;
			Surface.MacroTexture	= NULL;
			Surface.DetailTexture	= NULL;
			Surface.FogMap			= NULL;

			// The texture itself.
			FTextureInfo TextureMap;
			Texture->Lock( TextureMap, Viewport->CurrentTime, BaseMip, Viewport->RenDev );
			TextureMap.Pan			= FVector( -PanU, -PanV, 0 );
			Surface.Texture			= &TextureMap;

			// The fine one, at full world detail.
			FTextureInfo DetailTexture;
			if( Texture->DetailTexture && !(Surface.PolyFlags & PF_Portal) && BaseMip<2 && UTexture::__Client && UTexture::__Client->TextureLODSet[LODSET_World]==0 )
			{
				Texture->DetailTexture->Lock( DetailTexture, Viewport->CurrentTime, -1, Viewport->RenDev );
				Surface.DetailTexture = &DetailTexture;
			}

			// The coarse texture over it.
			FTextureInfo MacroTexture;
			if( Texture->MacroTexture )
			{
				Texture->MacroTexture->Lock( MacroTexture, Viewport->CurrentTime, -1, Viewport->RenDev );
				Surface.MacroTexture = &MacroTexture;
			}

			// Shape and texture axes.
			FSurfaceFacet Facet;
			Facet.Polys = Draw->Polys;
			Facet.Span = &Draw->Span;
			Facet.MapCoords = FCoords
			(
				Model->Points (Surf->pBase),
				Model->Vectors(Surf->vTextureU),
				Model->Vectors(Surf->vTextureV),
				Model->Vectors(Surf->vNormal)
			);

			// Light and fog maps.
			if
			(	Surf->iLightMap!=INDEX_NONE
			&&	Viewport->Actor->RendMap==REN_DynLight
			&&	Model->LightMap.Num()
			&&	!Viewport->GetOuterUClient()->NoLighting )
				GLightManager->SetupForSurf
				(
					Frame,
					Facet.MapCoords,
					Draw,
					Surface.LightMap,
					Surface.FogMap,
					Pass==0
				);

			// Into view space.
			Facet.MapCoords *= Frame->Coords;

			// One color per polygon.
			if
			(	Viewport->Actor->RendMap==REN_Polys
			||	Viewport->Actor->RendMap==REN_PolyCuts
			||	Viewport->Actor->RendMap==REN_Zones )
			{
				UModel*		Model		= Viewport->Actor->GetLevel()->Model;
				INT			iNode		= Draw->iNode;
				FBspNode*	Node 		= &Model->Nodes( Draw->iNode );
				FBspSurf*	Surf 		= &Model->Surfs( Node->iSurf );
				UTexture*	Texture		= Surf->Texture ? Surf->Texture->Get(Viewport->CurrentTime) : Viewport->Actor->Level->DefaultTexture;
				FVector		Color;
				if( Viewport->Actor->RendMap==REN_Polys )
				{
					INT Index = Texture->GetIndex();
					Color = FVector( (Index*67)&255, (Index*1371)&255, (Index*1991)&255 )/256.f;
				}
				else if( Viewport->Actor->RendMap==REN_Zones && Model->NumZones )
				{
					if( Draw->iZone == 0 )
						Color = Texture->MipZero.Plane();
					else
						Color = FVector( (Draw->iZone*67)&255, (Draw->iZone*1371)&255, (Draw->iZone*1991)&255 )/256.f;
					Color *= (0.5 + (iNode&7)/16.0);
				}
				else Color = Texture->MipZero.Plane() * (0.5 + (iNode&7)/16.0);

				// The nodes that are being looked at.
				if( iNode==Model->DebugSurf1 || iNode==Model->DebugSurf2 )
				{
					Color = FVector(0,0,0);
					if( iNode==Model->DebugSurf1 )
						Color.Z = 255;
					if( iNode==Model->DebugSurf2 )
						Color.X = 255;
				}
				Surface.FlatColor = FColor(Color);
				Surface.PolyFlags |= PF_FlatShaded;
			}

			// Hand it to the render device.
			PUSH_HIT(Frame,HBspSurf(Draw->iSurf));
			STAT(clock(GStat.PolyVTime));
			Viewport->RenDev->DrawComplexSurface( Frame, Surface, Facet );
			STAT(unclock(GStat.PolyVTime));
			POP_HIT(Frame);

			// Draw its decals.
			guard(DrawDecals);
			if( !Viewport->RenDev->SpanBased && Viewport->GetOuterUClient()->Decals )
			{
				for( INT i=0; i<Surf->Decals.Num(); i++ )
				{
					FDecal*			DecalIt = &Surf->Decals(i);
					UTexture*		DecalTexture;
					FTextureInfo	DecalTextureInfo;
					check(DecalIt->Actor);

					guard(LockDecalTexture);
					DecalTexture = DecalIt->Actor->Texture ? DecalIt->Actor->Texture->Get(Viewport->CurrentTime) : Viewport->Actor->Level->DefaultTexture;
					DecalTexture->Lock( DecalTextureInfo, Viewport->CurrentTime, -1, Viewport->RenDev );
					unguard;

					guard(ActuallyDrawDecals);
					for( FSavedPoly* PolyIt=Facet.Polys; PolyIt; PolyIt=PolyIt->Next )
					{
						INT				DecalNumPoints = 0;
						FTransTexture**	DecalPoints    = NULL;
						ClipDecal( Frame, DecalIt, Model, Surf, PolyIt, DecalPoints, DecalNumPoints );
						if( DecalNumPoints )
						{
							DecalIt->Actor->LastRenderTime = DecalIt->Actor->Level->TimeSeconds + 10.f;
							Viewport->RenDev->DrawGouraudPolygon( Frame, DecalTextureInfo, DecalPoints, DecalNumPoints, PF_Modulated|PF_Selected, &Draw->Span );
						}
					}
					unguard;

					DecalTexture->Unlock( DecalTextureInfo );
				}
			}
			unguard;

			// Let go of the textures and light maps.
			Texture->Unlock( TextureMap );
			if( Surface.DetailTexture )
				Texture->DetailTexture->Unlock( DetailTexture );
			if( Surface.MacroTexture )
				Texture->MacroTexture->Unlock( MacroTexture );
			if( Surface.LightMap || Surface.FogMap )
				GLightManager->FinishSurf();
		}

		// Draw the solid sprites after the solid surfaces, and the rest after the
		// transparent surfaces, with the projected shadows.
		for( FDynamicSprite* Sprite = Frame->Sprite; Sprite; Sprite=Sprite->RenderNext )
		{
			UBOOL Transparent
			=	Sprite->Actor
			&&	!(Sprite->Actor->IsA(AWeapon::StaticClass()) && Sprite->Actor->Owner && Sprite->Actor->Owner->Style<=STY_Normal && !Sprite->Actor->Owner->bMultiTextureOn)
			&&	(Sprite->Actor->Style>STY_Normal || (Sprite->Actor->bMultiTextureOn && Sprite->Actor->MultiTextureOneStyle>STY_Normal && Sprite->Actor->MultiTextureTwoStyle>STY_Normal));
			UBOOL Shadow = Pass==2 && Sprite->Actor && Sprite->Actor->bProjectsShadows && !Viewport->RenDev->SpanBased;
			if
			(	(Pass==2 && Transparent)
			||	(Viewport->RenDev->SpanBased ? Pass==2 : (Pass==1 && !Transparent))
			||	Shadow )
			{
				AActor* Actor = Sprite->Actor;
				if( !Shadow || Transparent )
				{
					if( Actor->MultiMesh && (Actor->MultiMesh->Next || Actor->bMultiMeshRenderInitial) )
					{
						// Save what the instances replace.
						FLOAT		DrawScale	= Actor->DrawScale;
						FLOAT		LifeSpan	= Actor->LifeSpan;
						FLOAT		ScaleGlow	= Actor->ScaleGlow;
						INT			Style		= Actor->Style;
						FVector		Location	= Actor->Location;
						FVector		AxisScale	= Actor->AxisScale;
						FRotator	Rotation	= Actor->Rotation;
						UTexture*	Texture		= Actor->Texture;
						FVector		ColorFilter	= Actor->ColorFilter;

						if( Actor->bMultiMeshSlowFilter )
						{
							// The instances are sprites of their own.
							if( Sprite->MultiMesh )
								DrawActorSpriteMM( Frame, Sprite, Sprite->MultiMesh );
							else
								DrawActorSprite( Frame, Sprite );
						}
						else
						{
							if( Actor->bMultiMeshRenderInitial )
								DrawActorSprite( Frame, Sprite );
							for( FDynamicMultiMesh* MM=Sprite->MultiMeshes; MM; MM=MM->Next )
							{
								Sprite->Persp   = MM->Persp;
								Sprite->ScreenX = MM->ScreenX;
								Sprite->ScreenY = MM->ScreenY;
								Sprite->Z       = MM->Z;
								DrawActorSpriteMM( Frame, Sprite, MM->MultiMesh );
							}
						}

						Actor->DrawScale	= DrawScale;
						Actor->LifeSpan		= LifeSpan;
						Actor->ScaleGlow	= ScaleGlow;
						Actor->Location		= Location;
						Actor->AxisScale	= AxisScale;
						Actor->Rotation		= Rotation;
						Actor->Texture		= Texture;
						Actor->ColorFilter	= ColorFilter;
						Actor->Style		= Style;
					}
					else DrawActorSprite( Frame, Sprite );
				}
				if( Shadow && Sprite->ShadowVerts )
				{
					DrawProjectedShadow( Sprite, Frame );
					CleanupProjectedShadow( Sprite );
				}
			}
		}
	}

	// Coronas.
	if
	(	Viewport->Actor->Region.iLeaf!=INDEX_NONE
	&&	Viewport->Actor->Region.Zone
	&&	Viewport->RenDev->Coronas
	&&	Frame->Recursion==0 )
	{
		// The coronas of the last frame.
		FMemCache::FCacheItem*   Item         = NULL;
		QWORD         CacheID      = MakeCacheID( CID_CoronaCache, (UObject*)0 );
		FCoronaLight* CoronaLights = (FCoronaLight*)GCache.Get( CacheID, Item );
		if( !CoronaLights )
		{
			CoronaLights = (FCoronaLight*)GCache.Create( CacheID, Item, MAX_CORONA_LIGHTS * sizeof(FCoronaLight) );
			for( int i=0; i<MAX_CORONA_LIGHTS; i++ )
				CoronaLights[i]._Actor = NULL;
		}

		// Fade them, and add those that can be seen.
		static FTime LastTime = appSeconds();
		FLOAT Delta            = 3.0 * (appSeconds() - LastTime);
		LastTime               = appSeconds();
		INT i;
		for( i=0; i<MAX_CORONA_LIGHTS; i++ )
			if( CoronaLights[i]._Actor && (CoronaLights[i].Bright-=Delta)<0 )
				CoronaLights[i]._Actor = NULL;
		INT iFree=0;
		INT iPermeating = Viewport->Actor->GetLevel()->Model->Leaves(Viewport->Actor->Region.iLeaf).iPermeating;
		if( iPermeating!=INDEX_NONE )
		{
			AActor** LightPtr = &Viewport->Actor->GetLevel()->Model->Lights(iPermeating);
			while( *LightPtr )
				GAddCorona( Frame, CoronaLights, iFree, *LightPtr++, Delta );
		}
		for( FVolActorLink* Link=LeafLights[Viewport->Actor->Region.iLeaf]; Link; Link=Link->Next )
			GAddCorona( Frame, CoronaLights, iFree, Link->Actor, Delta );
		for( i=0; i<MAX_CORONA_LIGHTS; i++ )
		{
			AActor* Light = CoronaLights[i]._Actor;
			if
			(	Light
			&&	CoronaLights[i].iActor<=Viewport->Actor->GetLevel()->Actors.Num()
			&&	Viewport->Actor->GetLevel()->Actors(CoronaLights[i].iActor)==Light )
			{
				check(Light->IsValid());
				FVector Loc = Light->Location.TransformPointBy( Frame->Coords );
				if( Loc.Z > 1.0 )
				{
					BYTE    H     = Light->LightHue;
					FVector Hue   = (H<86) ? FVector((85-H)/85.f,(H-0)/85.f,0) : (H<171) ? FVector(0,(170-H)/85.f,(H-85)/85.f) : FVector((H-170)/85.f,0,(255-H)/84.f);
					FLOAT   Alpha = Light->LightSaturation / 255.0;
					FVector Color = (Hue + Alpha * (FVector(1,1,1) - Hue));
					FLOAT   RZ    = Frame->Proj.Z / Loc.Z;
					FLOAT   X     = Loc.X * RZ + Frame->FX2;
					FLOAT   Y     = Loc.Y * RZ + Frame->FY2;
					FLOAT   Scale = Frame->X * Light->DrawScale * 0.8f;
					Viewport->Canvas->DrawIcon( Light->Skin, X-Scale/2, Y-Scale/2, Scale, Scale, NULL, 1.f, CoronaLights[i].Bright * Color, FPlane(0,0,0,0), PF_TwoSided | PF_Translucent );
				}
			}
		}
		Item->Unlock();
	}

	// A sky's depths mean nothing to the level in front of it.
	if( Cast<ASkyZoneInfo>(Frame->Level->Model->Zones[Frame->ZoneNumber].ZoneActor) )
		Viewport->RenDev->ClearZ( Frame );

	// Totals.
	STAT(GStat.GMem += GMem.GetByteCount());
	STAT(GStat.GDynMem += GDynMem.GetByteCount());
	STAT(GStat.NodesTotal += Frame->Level->Model->Nodes.Num());
	unguard;
}

//
// Clip a decal to a polygon of its surface.
//
INT URender::ClipDecal( FSceneNode* Frame, FDecal* Decal, UModel* Model, FBspSurf* Surf, FSavedPoly* Poly, FTransTexture**& DecalPoints, INT& NumPts )
{
	guard(URender::ClipDecal);
	static FVector			Pts[FBspNode::MAX_FINAL_VERTICES];
	static FVector			PolyPts[FBspNode::MAX_FINAL_VERTICES];
	static FTransTexture*	LocalDecalPointsArr[FBspNode::MAX_FINAL_VERTICES];
	static FTransTexture	LocalDecalPoints[FBspNode::MAX_FINAL_VERTICES];
	static FLOAT			Dots[FBspNode::MAX_FINAL_VERTICES];
	FVector& SurfNormal = Model->Vectors(Surf->vNormal);
	FVector& SurfBase   = Model->Points(Surf->pBase);
	NumPts = 4;
	FVector Adj = SurfNormal;
	Adj.Normalize();
	INT i;
	for( i=0; i<NumPts; i++ )
		Pts[i] = SurfBase + Decal->Vertices[i] + Adj;
	for( i=0; i<Poly->NumPts; i++ )
		PolyPts[i] = Poly->Pts[i]->Point.TransformPointBy( Frame->Uncoords );

	guard(ClipToPolyEdges);
	INT Prev = Poly->NumPts - 1;
	for( INT i=0; i<Poly->NumPts; i++ )
	{
		// The plane through this edge and the view.
		FPlane  ClipPlane;
		FVector Edge = PolyPts[Prev] - PolyPts[i];
		FVector View = Frame->Coords.Origin - PolyPts[i];
		ClipPlane = FPlane( PolyPts[i], Edge ^ View );
		INT j;
		for( j=0; j<NumPts; j++ )
			Dots[j] = ClipPlane.PlaneDot( Pts[j] );
		for( j=0; j<NumPts; j++ )
		{
			if
			(	(Dots[j] > 0 && Dots[(j+1)%NumPts] < 0)
			||	(Dots[j] < 0 && Dots[(j+1)%NumPts] > 0) )
			{
				guard(InsertClippingPoint);
				FVector NewPoint = FLinePlaneIntersection( Pts[j], Pts[(j+1)%NumPts], ClipPlane );
				if( j < NumPts-1 )
				{
					appMemmove( &Dots[j+2], &Dots[j+1], sizeof(FLOAT) * (NumPts - j - 1) );
					appMemmove( &Pts[j+2], &Pts[j+1], sizeof(FVector) * (NumPts - j - 1) );
				}
				Pts[j+1] = NewPoint;
				Dots[j+1] = 0;
				NumPts++;
				j++;
				check(NumPts < FBspNode::MAX_FINAL_VERTICES);
				unguard;
			}
		}

		guard(DeleteClippedPoints);
		for( j=0; j<NumPts; j++ )
		{
			if( Dots[j] < 0 )
			{
				appMemmove( &Dots[j], &Dots[j+1], sizeof(FLOAT) * (NumPts - j - 1) );
				appMemmove( &Pts[j], &Pts[j+1], sizeof(FVector) * (NumPts - j - 1) );
				j--;
				NumPts--;
			}
		}
		unguard;
		if( NumPts == 0 )
			return 0;
		Prev = i;
	}
	unguard;

	guard(PipeAndTexturePts);
	FLOAT Unlit = Clamp( Decal->Actor->ScaleGlow*0.5f + Decal->Actor->AmbientGlow/256.f, 0.f, 1.f );
	DecalPoints = LocalDecalPointsArr;
	for( INT i=0; i<NumPts; i++ )
	{
		DecalPoints[i] = &LocalDecalPoints[i];
		Pipe( *DecalPoints[i], Frame, Pts[i] );
		if( DecalPoints[i]->Flags )
		{
			DecalPoints[i]->Project( Frame );
			DecalPoints[i]->ScreenX = Clamp<FLOAT>(DecalPoints[i]->ScreenX, 0, Frame->X - 1);
			DecalPoints[i]->ScreenY = Clamp<FLOAT>(DecalPoints[i]->ScreenY, 0, Frame->Y - 1);
		}
		DecalPoints[i]->U = ((Pts[i] - SurfBase - Decal->Vertices[0]) | (Decal->Vertices[1] - Decal->Vertices[0]) / (Decal->Vertices[1] - Decal->Vertices[0]).Size()) / Decal->Actor->DrawScale;
		DecalPoints[i]->V = ((Pts[i] - SurfBase - Decal->Vertices[0]) | (Decal->Vertices[3] - Decal->Vertices[0]) / (Decal->Vertices[3] - Decal->Vertices[0]).Size()) / Decal->Actor->DrawScale;
		DecalPoints[i]->Light = FVector( Unlit, Unlit, Unlit );
		DecalPoints[i]->Fog   = FPlane(0,0,0,0);
	}
	unguard;
	return NumPts;
	unguard;
}

//
// Draw the paths between navigation points, and the line checks of the last half second.
//
void URender::DrawPaths( FSceneNode* Frame )
{
	guard(DrawPaths);
	ULevel* Level = Frame->Level;
	if( ((GIsEditor && (Frame->Viewport->Actor->ShowFlags & SHOW_Paths)) || (Level->GetLevelInfo()->UnHideFlag & 2)) && Level->ReachSpecs.Num() )
	{
		for( INT i=0; i<Level->ReachSpecs.Num(); i++ )
		{
			FReachSpec& Spec = Level->ReachSpecs(i);
			if( Spec.Start && Spec.End && !Spec.bPruned )
			{
				FPlane PathColor = FPlane(0,0,0,0);
				INT Kind = Spec.MonsterPath( Frame->Level );
				if     ( Kind==1 ) PathColor.X = 1.f;
				else if( Kind==2 ) PathColor.Y = 1.f;
				else if( Kind==3 ) PathColor.Z = 1.f;
				else if( Kind==4 ) PathColor = FPlane(1,0,1,0);
				else if( Kind==5 ) PathColor = FPlane(0,1,1,0);
				else if( Kind==6 ) PathColor = FPlane(1,1,0,0);
				Frame->Viewport->RenDev->Draw3DLine( Frame, PathColor, LINE_DepthCued, Spec.Start->Location, Spec.End->Location );
			}
		}
	}
	if( !GIsEditor )
	{
		if( Level->GetLevelInfo()->UnHideFlag & 4 )
			Level->bTraceLines = 1;
		else
			Level->bTraceLines = 0;
		if( Level->bTraceLines )
		{
			INT i;
			guard(DrawTraces);
			for( i=0; i<Level->TracedLines.Num(); i++ )
			{
				FLOAT Bright = Max( 0.0, 0.5 - (Level->TimeSeconds - Level->TracedLines(i).Time) );
				if( Bright>0.0 )
				{
					FPlane Color;
					Frame->Viewport->RenDev->SetBlendRatio( Bright*2 );
					if( Cast<ACTVE_PlayerPawn>(Level->TracedLines(i).Actor) )
						Color = FPlane(1,0,0,0);
					else if( Cast<APawn>(Level->TracedLines(i).Actor) )
						Color = FPlane(0,1,0,0);
					else
						Color = FPlane(0,0,1,0);
					Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Level->TracedLines(i).Start, Level->TracedLines(i).End );
				}
			}
			Level->TracedLines.Empty();
			unguardf(( TEXT("%d %s"), i, Level->TracedLines(i).Actor->GetName() ));
		}
	}
	unguard;
}

//
// Remember how the visible actors of a frame and its children are posed.
//
void C3DRenderGetAnimState( FSceneNode* Frame, URender* Render )
{
	guard(C3DRenderGetAnimState);
	for( FSceneNode* F=Frame->Child; F; F=F->Sibling )
		C3DRenderGetAnimState( F, Render );
	for( FDynamicSprite* Sprite=Frame->Sprite; Sprite; Sprite=Sprite->RenderNext )
		if( Sprite->Actor )
			Sprite->Actor->C3DGetActorAnimState();
	unguard;
}

//
// Draw a frame: find, pose, draw.
//
void URender::DrawWorld( FSceneNode* Frame )
{
	guard(URender::DrawWorld);
	FMemMark SceneMark(GSceneMem);
	FMemMark MemMark(GMem);
	FMemMark DynMark(GDynMem);
	FMemMark VectorMark(VectorMem);
	GFrameStamp++;

	// Light built for the other ceiling (PLAN.md M82), when the device's
	// setting changes, is built again.
	static INT LastUnclamped = -1;
	INT Unclamped = Frame->Viewport->RenDev->UnclampedLighting() ? 1 : 0;
	if( LastUnclamped!=-1 && LastUnclamped!=Unclamped )
		GCache.Flush();
	LastUnclamped = Unclamped;

	// No cheating with the view.
	if( !Frame->Viewport->Actor->bAdmin && Frame->Viewport->Actor->Level->bNoCheating && !GIsEditor )
	{
		Frame->Viewport->Actor->RendMap = REN_DynLight;
		Frame->Viewport->GetOuterUClient()->NoLighting = 0;
	}

	// Let the audio subsystem look at the geometry around the listener.
	if( Engine->Audio && !GIsEditor )
		Engine->Audio->RenderAudioGeometry( Frame );

	// Less detail if the frame rate is too low.
	if( Frame->Viewport->Actor->GetLevel()->GetLevelInfo()->bDropDetail )
		GlobalShapeLODAdjust = Clamp( GlobalShapeLODAdjust+0.1f, 1.f, 1.6f );
	else if( GlobalShapeLODAdjust > 1.0 )
		GlobalShapeLODAdjust = Clamp( GlobalShapeLODAdjust-0.1f, 1.f, 1.6f );

	// Set up the C3D meshes that changed.
	AActor* Actor = NULL;
	ULevel* Level;
	INT     Num;
	guard(URender::C3DCheckMesh);
	Level = Frame->Viewport->Actor->GetLevel();
	Num   = Level->Actors.Num();
	for( INT i=Level->iFirstDynamicActor; i<Num; i++ )
	{
		Actor = Level->Actors(i);
		if( Actor && !Actor->bDeleteMe && Actor->Mesh && Actor->Mesh->C3DMesh )
			C3DReinitialiseIfNecessary( Actor );
	}
	unguard;

	// Find what is visible.
	OccludeFrame( Frame );

	// Pose the visible C3D meshes, and those something visible is attached to.
	guard(URender::C3DUpdateAnims);
	C3DRenderGetAnimState( Frame, this );
	for( INT i=Level->iFirstDynamicActor; i<Num; i++ )
	{
		Actor = Level->Actors(i);
		if( Actor && !Actor->bDeleteMe )
		{
			if( Actor->Mesh && Actor->Mesh->C3DMesh && Actor->C3DOurMeshState->LastUpdate < Level->AnimTime )
			{
				UC3DMESHSTATE* State = Actor->C3DOurMeshState;
				if( State->Attachments.Num )
				{
					INT j;
					for( j=0; j<State->Attachments.Num; j++ )
					{
						AActor* Other = ((UC3DMESHSTATE*)State->Attachments.Data[j].Other)->Attached;
						if( Other && Other->C3DOurMeshState && Other->C3DOurMeshState->LastUpdate >= Level->AnimTime )
							break;
					}
					if( j!=State->Attachments.Num )
					{
						Actor->C3DGetActorAnimState();
						Actor->LastRenderTime = Level->TimeSeconds;
					}
				}
			}
			if( Actor->bC3DCallPreRender )
				Actor->eventC3DPreRender();

			// Script time: milliseconds, and a slow average.
			Actor->ScriptCycles    = Actor->ScriptCycles*GSecondsPerCycle*1000.0;
			Actor->AveScriptCycles = Actor->AveScriptCycles*0.98 + Actor->ScriptCycles*0.02;
		}
	}
	unguardf(( TEXT("%s"), Actor ? Actor->GetName() : TEXT("NULL") ));

	// Give a device that traces shadows the scene this frame is drawn in.
	if( Frame->Viewport->RenDev->TracesShadows() )
		TraceScene( Frame );

	// Draw all that, unless the world is switched off.
	if( Frame->Viewport->Actor->ShowFlags & SHOW_World )
		DrawFrame( Frame );
	DrawPaths( Frame );

	MemMark.Pop();
	DynMark.Pop();
	SceneMark.Pop();
	VectorMark.Pop();
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
