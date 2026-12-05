/*=============================================================================
	UnLevAct.cpp: The actors of a level: spawning, destroying, moving.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"

// Gives an actor's C3D mesh state its mesh (C3DEngine.cpp).
void C3DActorInit( AActor* Actor );

/*-----------------------------------------------------------------------------
	Ghosts: actors that were shut down, and can come back.
-----------------------------------------------------------------------------*/

UBOOL ULevel::MakeGhostActor( AActor* Actor )
{
	if( !Actor->bIsGhost && DestroyActor( Actor, 0, 1 ) )
	{
		Actor->bIsGhost = 1;
		Ghosts.AddItem( Actor );
		if( Actor->IsA(ALight::StaticClass()) )
			Actor->LastRenderTime = TimeSeconds;
		return 1;
	}
	debugf( TEXT("ERROR: Failed to turn actor %s into a ghost"), Actor->GetName() );
	return 0;
}

UBOOL ULevel::ReviveGhostActor( AActor* Actor )
{
	if( Actor->bIsGhost && SpawnActor( Actor->GetClass(), Actor->Tag, Actor->Owner, NULL, Actor->Location, Actor->Rotation, Actor, 1, 0, Actor )==Actor )
	{
		Actor->bIsGhost = 0;
		Ghosts.RemoveItem( Actor );
		if( Actor->IsA(ALight::StaticClass()) )
			Actor->LastRenderTime = TimeSeconds;
		return 1;
	}
	debugf( TEXT("ERROR: Failed to revive actor %s from a ghost"), Actor->GetName() );
	return 0;
}

/*-----------------------------------------------------------------------------
	Spawning.
-----------------------------------------------------------------------------*/

// Makes a new actor, or puts a ghost back into the level. Returns NULL if
// that is not possible.
AActor* ULevel::SpawnActor
(
	UClass*			Class,
	FName			InName,
	AActor*			Owner,
	AActor*			Instigator,
	FVector			Location,
	FRotator		Rotation,
	AActor*			Template,
	UBOOL			bNoCollisionFail,
	UBOOL			bRemoteOwned,
	AActor*			Ghost
)
{
	guard(ULevel::SpawnActor);
	if( !Ghost )
	{
		// The class must be fit for it.
		if( !Class )
		{
			debugf( NAME_Warning, TEXT("SpawnActor failed because no class was specified") );
			return NULL;
		}
		if( Class->ClassFlags & CLASS_Abstract )
		{
			debugf( NAME_Warning, TEXT("SpawnActor failed because class %s is abstract"), Class->GetName() );
			return NULL;
		}
		else if( !Class->IsChildOf(AActor::StaticClass()) )
		{
			debugf( NAME_Warning, TEXT("SpawnActor failed because %s is not an actor class"), Class->GetName() );
			return NULL;
		}
		else if( !GIsEditor && (Class->GetDefaultActor()->bStatic || Class->GetDefaultActor()->bNoDelete) )
		{
			debugf( NAME_Warning, TEXT("SpawnActor failed because class %s has bStatic or bNoDelete"), Class->GetName() );
			return NULL;
		}

		// Without a template, it is like its class's default.
		if( !Template )
			Template = Class->GetDefaultActor();
		check(Template!=NULL);

		// Find room for it.
		if( (Template->bCollideWorld || (Template->bCollideWhenPlacing && (GetLevelInfo()->NetMode != NM_Client))) && !bNoCollisionFail )
		{
			if( !FindSpot( Template->GetCylinderExtent(), Location, 0, 1 ) )
			{
				debugf( NAME_Warning, TEXT("SpawnActor failed because actor %s cannot fit at location"), Class->GetName() );
				return NULL;
			}
		}
	}

	// List it.
	INT iActor = Actors.Add();
	AActor* Actor = Actors(iActor) = Ghost ? Ghost : (AActor*)StaticConstructObject( Class, GetOuter(), InName, 0, Template );
	if( !Ghost )
		Actor->bIsGhost = 0;
	Actor->SetFlags( RF_Transactional );

	// Pose its C3D mesh.
	if( Actor->Mesh && Actor->Mesh->bC3D && !Ghost )
	{
		if( Template )
			Actor->C3DOurMeshState = NULL;
		check(Actor->C3DOurMeshState==NULL);
		UClass* StateClass = FindObject<UClass>( ANY_PACKAGE, TEXT("C3DMESHSTATE") );
		UObject* Default = StateClass->GetDefaultObject();
		Actor->C3DOurMeshState = (UC3DMESHSTATE*)StaticConstructObject( StateClass, Actor, NAME_None, 0, Default );
		C3DActorInit( Actor );
	}

	// A copied spline or commander starts without its neighbours.
	if( GIsEditor && Template )
	{
		if( Actor->IsA(ACTVE_Spline::StaticClass()) )
		{
			ACTVE_Spline* Spline = Cast<ACTVE_Spline>( Actor );
			Spline->Next = NULL;
			Spline->Prev = NULL;
			Spline->bHeadOfChain = 1;
			Spline->TangentActor = NULL;
			Spline->Commander = NULL;
		}
		else if( Actor->IsA(ACTVE_Commander::StaticClass()) )
		{
			ACTVE_Commander* Commander = Cast<ACTVE_Commander>( Actor );
			Commander->Refs = 0;
			Commander->Closest = NULL;
			Commander->Spline = NULL;
			Commander->Commander = NULL;
			Commander->Next = NULL;
		}
	}

	// Basics.
	if( !Ghost )
		Actor->Tag	= Class->GetFName();
	Actor->Region	= FPointRegion( GetLevelInfo() );
	Actor->Level	= GetLevelInfo();
	Actor->bTicked  = !Ticked;
	Actor->XLevel	= this;

	// Network role.
	check(Actor->Role==ROLE_Authority);
	if( bRemoteOwned )
		Exchange( Actor->Role, Actor->RemoteRole );

	// A moving brush can't be duplicated.
	if( Actor->Brush )
		Actor->Brush = NULL;

	// Place.
	Actor->Location = Location;
	Actor->OldLocation = Location;
	Actor->Rotation = Rotation;
	if( Actor->bCollideActors && Hash  )
		Hash->AddActor( Actor );

	// Zone.
	Actor->Region = FPointRegion( GetLevelInfo() );
	if( Actor->IsA(APawn::StaticClass()) )
		((APawn*)Actor)->FootRegion = ((APawn*)Actor)->HeadRegion = FPointRegion( GetLevelInfo() );

	// Owner and instigator.
	Actor->SetOwner( Owner );
	Actor->Instigator = Instigator;

	// Tell it, unless it knows from before.
	if( !Actor->bHasBegunPlay )
	{
		Actor->LocalizeGeneral();
		Actor->LocalizeSpecial();
		Actor->InitExecution();
		Actor->Spawned();
		Actor->eventSetInitialState();
		Actor->eventSpawned();
		Actor->eventPreBeginPlay();
		Actor->eventBeginPlay();
	}
	if( Actor->bDeleteMe )
	{
		debugf( NAME_Warning, TEXT("SpawnActor failed because actor '%s' was immediately marked for deletion"), Class->GetName() );
		return NULL;
	}
	SetActorZone( Actor, iActor==0, 1 );
	if( !Actor->bHasBegunPlay )
		Actor->eventPostBeginPlay();
	if( !GIsEditor )
		Actor->bHasBegunPlay = 1;

	// It must not be inside another actor.
	if( !bNoCollisionFail )
	{
		if( CheckEncroachment( Actor, Actor->Location, Actor->Rotation, 0 ) )
		{
			debugf( NAME_Warning, TEXT("SpawnActor failed because %s actor encroached on another"), Actor->GetName() );
			DestroyActor( Actor );
			return NULL;
		}
	}

	// What it stands on.
	if( !Actor->Base && Actor->bCollideWorld
		 && (Actor->IsA(ADecoration::StaticClass()) || Actor->IsA(AInventory::StaticClass()) || Actor->IsA(APawn::StaticClass()))
		 && ((Actor->Physics == PHYS_None) || (Actor->Physics == PHYS_Rotating)) )
		Actor->FindBase();

	// Let this tick reach it.
	if( InTick )
		NewlySpawned = new(GEngineMem)FActorLink( Actor, NewlySpawned );
	return Actor;
	unguardf(( TEXT("(%s)"), Class->GetName() ));
}

ABrush* ULevel::SpawnBrush()
{
	guard(ULevel::SpawnBrush);
	ABrush* Result = (ABrush*)SpawnActor( ABrush::StaticClass() );
	check(Result);
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Destroying.
-----------------------------------------------------------------------------*/

// Takes an actor out of the level; as a ghost it only leaves the list. Until
// CleanupDestroyed, others still refer to it. Any of the notifications may
// destroy it first. Returns whether it is gone.
UBOOL ULevel::DestroyActor( AActor* ThisActor, UBOOL bNetForce, UBOOL bGhost )
{
	guard(ULevel::DestroyActor);
	check(ThisActor);
	check(ThisActor->IsValid());

	// Some can't be destroyed during play.
	guard(DestroyRules);
	if( !GIsEditor )
	{
		if( !bGhost && (ThisActor->bStatic || ThisActor->bNoDelete) )
			return 0;
		if( ThisActor->bDeleteMe )
			return 1;
		if( ThisActor->Role!=ROLE_Authority && !bNetForce && !ThisActor->bNetTemporary )
			return 0;

		// A remote player's connection is closed instead.
		APlayerPawn* P = Cast<APlayerPawn>( ThisActor );
		if( P )
		{
			UNetConnection* C = Cast<UNetConnection>( P->Player );
			if( C && C->Channels[0] && C->State!=USOCK_Closed )
			{
				C->Channels[0]->Close();
				return 0;
			}
		}
	}
	unguard;

	// Undo.
	INT iActor = GetActorIndex( ThisActor );
	guard(ModifyActor);
	Actors.ModifyItem( iActor );
	ThisActor->Modify();
	unguard;

	// Its state ends.
	guard(EndState);
	if( ThisActor->GetStateFrame() && ThisActor->GetStateFrame()->StateNode && ThisActor->IsProbing(NAME_EndState) )
	{
		ThisActor->eventEndState();
		if( ThisActor->bDeleteMe )
			return 1;
	}
	unguard;

	// It leaves its base, and what it is the base of.
	guard(Debase);
	if( ThisActor->Base )
	{
		ThisActor->SetBase( NULL );
		if( ThisActor->bDeleteMe )
			return 1;
	}
	if( ThisActor->StandingCount > 0 )
		for( INT i=0; i<Actors.Num(); i++ )
			if( Actors(i) && Actors(i)->Base == ThisActor )
				Actors(i)->SetBase( NULL );
	unguard;

	// It no longer collides.
	guard(Unhash);
	if( Hash )
	{
		if( ThisActor->bCollideActors )
			Hash->RemoveActor( ThisActor );
		Hash->CheckActorNotReferenced( ThisActor );
	}
	unguard;

	// Tell it. A pawn should have taken itself off the pawn list.
	if( !bGhost )
	{
		guard(ProcessDestroyed);
		ThisActor->eventDestroyed();
		if( ThisActor->IsA(APawn::StaticClass()) )
		{
			for( APawn** Link=&GetLevelInfo()->PawnList; *Link; Link=&(*Link)->nextPawn )
			{
				if( ThisActor == *Link )
				{
					debugf( TEXT("ERROR: Pawn '%s' was destroyed without being removed from pawn list"), ThisActor->GetName() );
					*Link = (*Link)->nextPawn;
					break;
				}
			}
		}
		if( ThisActor->bDeleteMe )
			return 1;
		unguard;
	}

	// What it owned or touched.
	guard(CleanupStandardRefs);
	for( INT iActor=0; iActor<Actors.Num(); iActor++ )
	{
		AActor* Other = Actors(iActor);
		if( Other )
		{
			if( Other->Owner==ThisActor )
			{
				Other->SetOwner( NULL );
				if( ThisActor->bDeleteMe )
					return 1;
			}
			else
			{
				for( INT j=0; j<ARRAY_COUNT(Other->Touching); j++ )
				{
					if( Other->Touching[j]==ThisActor )
					{
						ThisActor->EndTouch( Other, 1 );
						if( ThisActor->bDeleteMe )
							return 1;
					}
				}
			}
		}
	}
	unguard;

	// Its owner.
	guard(Disown);
	if( ThisActor->Owner )
	{
		ThisActor->Owner->eventLostChild( ThisActor );
		if( ThisActor->bDeleteMe )
			return 1;
	}
	unguard;

	// Its sounds and lines.
	guard(ShutupSound);
	if( Engine->Audio )
		Engine->Audio->NoteDestroy( ThisActor );
	unguard;
	guard(ShutupDialogue);
	Dialog.NoteActorDestroyed( ThisActor );
	unguard;

	// That's all for a ghost.
	if( bGhost )
	{
		Actors(iActor) = NULL;
		return 1;
	}

	// Clients, and the demo being recorded.
	if( NetDriver )
		NetDriver->NotifyActorDestroyed( ThisActor );
	if( DemoRecDriver && !DemoRecDriver->ServerConnection )
		DemoRecDriver->NotifyActorDestroyed( ThisActor );

	// Off the list.
	guard(Unlist);
	check(Actors(iActor)==ThisActor);
	Actors(iActor) = NULL;
	ThisActor->bDeleteMe = 1;
	unguard;

	// Its meshes.
	guard(Delete MultiMesh);
	if( ThisActor->MultiMesh )
	{
		UCTVE_DllObject* Object = ThisActor->MultiMesh;
		ThisActor->MultiMesh = NULL;
		while( Object )
		{
			UCTVE_DllObject* Old = Object;
			Object = Object->Next;
			delete Old;
		}
	}
	unguard;
	guard(Destroy Attached Objects);
	if( ThisActor->C3DOurMeshState )
	{
		for( INT i=0; i<ThisActor->C3DOurMeshState->Attachments.Num; i++ )
		{
			C3DMESHSTATE* Other = ThisActor->C3DOurMeshState->Attachments[i].Other;
			AActor* Attached = ((UC3DMESHSTATE*)Other)->Attached;
			((UC3DMESHSTATE*)Other)->Attached = NULL;
			if( Attached && (!Attached->Owner || Attached->Owner==ThisActor) )
				DestroyActor( Attached );
		}
	}
	unguard;
	guard(Delete C3DMeshState);
	if( ThisActor->C3DOurMeshState )
	{
		delete ThisActor->C3DOurMeshState;
		ThisActor->C3DOurMeshState = NULL;
	}
	unguard;

	// Its traces.
	if( bTraceLines )
		for( INT i=0; i<TracedLines.Num(); i++ )
			if( TracedLines(i).Actor==ThisActor )
				TracedLines.Remove( i );
	ThisActor->ConditionalDestroy();

	// Its memory, now or in CleanupDestroyed.
	guard(Cleanup);
	if( !GIsEditor )
	{
		ThisActor->Deleted = FirstDeleted;
		FirstDeleted       = ThisActor;
	}
	else
	{
		CleanupDestroyed( 1 );
	}
	unguard;
	return 1;
	unguardf(( TEXT("(%s)"), ThisActor->GetFullName() ));
}

void ULevel::CompactActors()
{
	guard(ULevel::CompactActors);
	INT c = iFirstDynamicActor;
	for( INT i=iFirstDynamicActor; i<Actors.Num(); i++ )
	{
		if( Actors(i) )
		{
			if( !Actors(i)->bDeleteMe )
				Actors(c++) = Actors(i);
			else
				debugf( TEXT("Undeleted %s"), Actors(i)->GetFullName() );
		}
	}
	if( c != Actors.Num() )
		Actors.Remove( c, Actors.Num()-c );
	unguard;
}

// Deletes the destroyed actors, once there are many of them.
void ULevel::CleanupDestroyed( UBOOL bForce )
{
	guard(ULevel::CleanupDestroyed);
	if( !GIsEditor && !bForce )
		CompactActors();
	if( !FirstDeleted )
		return;

	guard(CheckDeleted);
	INT c=0;
	for( AActor* A=FirstDeleted; A; A=A->Deleted )
		c++;
	if( c<128 && !bForce )
		return;
	unguard;

	// Forget about them.
	guard(CleanupRefs);
	for( INT iActor=0; iActor<Actors.Num(); iActor++ )
	{
		AActor* Actor = Actors(iActor);
		if( Actor )
			Actor->GetClass()->CleanupDestroyed( (BYTE*)Actor );
	}
	unguard;

	// The editor leaves the rest to the garbage collector.
	if( GIsEditor )
		return;
	guard(FinishDestroyedActors);
	while( FirstDeleted!=NULL )
	{
		check(FirstDeleted->bDeleteMe);
		AActor* ActorToKill = FirstDeleted;
		FirstDeleted        = FirstDeleted->Deleted;
		check(ActorToKill->bDeleteMe);
		delete ActorToKill;
	}
	unguard;

	unguard;
}

/*-----------------------------------------------------------------------------
	Players.
-----------------------------------------------------------------------------*/

// Gives an editor viewport a camera: the one with its tag, or a new one.
void ULevel::SpawnViewActor( UViewport* Viewport )
{
	guard(ULevel::SpawnViewActor);
	check(Engine->Client);
	check(Viewport->Actor==NULL);

	guard(FindExisting);
	for( INT iActor=0; iActor<Actors.Num(); iActor++ )
	{
		ACamera* TestActor = Cast<ACamera>( Actors(iActor) );
		if( TestActor && !TestActor->Player && (Viewport->GetFName()==TestActor->Tag) )
		{
			Viewport->Actor = TestActor;
			break;
		}
	}
	unguard;

	guard(SpawnNew);
	if( !Viewport->Actor )
	{
		Viewport->Actor = (ACamera*)SpawnActor( ACamera::StaticClass(), NAME_None, NULL, NULL, FVector(-500,-300,+300), FRotator(0,0,0), NULL, 1 );
		check(Viewport->Actor);
		Viewport->Actor->Tag = Viewport->GetFName();
	}
	unguard;

	guard(SetProperties);
	Viewport->Actor->SetFlags( RF_NotForClient | RF_NotForServer );
	Viewport->Actor->ClearFlags( RF_Transactional );
	Viewport->Actor->Player		= Viewport;
	Viewport->Actor->ShowFlags	= SHOW_Frame | SHOW_MovingBrushes | SHOW_Actors | SHOW_Brush | SHOW_CTVEPlay;
	Viewport->Actor->RendMap    = REN_DynLight;
	Viewport->Actor->bAdmin     = 1;
	unguard;

	SetActorZone( Viewport->Actor, 0, 1 );
	unguard;
}

//
// An actor that travels with a player, and its saved properties.
//
struct FAcceptInfo
{
	AActor*			Actor;
	FString			Name;
	TArray<FString> Parms;
	FAcceptInfo( AActor* InActor, const TCHAR* InName )
	: Actor( InActor ), Name( InName ), Parms()
	{}
};

// Spawns the actor a player plays, with what it brings along.
APlayerPawn* ULevel::SpawnPlayActor( UPlayer* Player, ENetRole RemoteRole, const FURL& URL, FString& Error )
{
	guard(ULevel::SpawnPlayActor);
	Error=TEXT("");

	// A remote player's classes must be in its package map.
	UPackageMap*    PackageMap = NULL;
	UNetConnection* Conn       = Cast<UNetConnection>( Player );
	if( Conn )
		PackageMap = Conn->PackageMap;

	// The player's class: the player start's, the URL's or Sisko.
	UClass* PlayerClass=NULL;
	const TCHAR* Str = URL.GetOption( TEXT("CLASS="), NULL );
	INT i;
	for( i=0; i<Actors.Num(); i++ )
	{
		ACTVE_PlayerStart* Start = Cast<ACTVE_PlayerStart>( Actors(i) );
		if( Start && (Start->Player || Str) )
		{
			if( Start->bEnabled || (URL.Portal.Len()>0 && appStricmp(*URL.Portal,*Start->Tag)==0) )
			{
				if( Start->Player )
					PlayerClass = StaticLoadClass( APlayerPawn::StaticClass(), NULL, Start->Player->GetPathName(), NULL, LOAD_NoWarn, PackageMap );
				else
					PlayerClass = StaticLoadClass( APlayerPawn::StaticClass(), NULL, Str, NULL, LOAD_NoWarn, PackageMap );
				if( URL.Portal.Len()==0 || appStricmp(*URL.Portal,*Start->Tag)==0 )
					break;
			}
		}
	}
	debugf( TEXT("Found PS: %s"), PlayerClass ? PlayerClass->GetName() : TEXT("NULL") );
	if( !PlayerClass && Str )
		PlayerClass = StaticLoadClass( APlayerPawn::StaticClass(), NULL, Str, NULL, LOAD_NoWarn, PackageMap );
	if( !PlayerClass )
		PlayerClass = StaticLoadClass( APlayerPawn::StaticClass(), NULL, TEXT("PLYR.DS9_Sisko"), NULL, LOAD_NoWarn, PackageMap );
	if( !PlayerClass )
		appErrorf( TEXT("%s"), LocalizeError("LoadPlayerClass") );

	// The URL's options.
	TCHAR Options[1024]=TEXT("");
	for( i=0; i<URL.Op.Num(); i++ )
	{
		appStrcat( Options, TEXT("?") );
		appStrcat( Options, *URL.Op(i) );
	}

	// Log in. A player that was spawned for it gets its inventory.
	INT SavedActorCount = Actors.Num();
	APlayerPawn* Actor = GetLevelInfo()->Game->eventLogin( *URL.Portal, Options, Error, PlayerClass );
	if( !Actor )
	{
		debugf( NAME_Warning, TEXT("Login failed: %s"), *Error );
		return NULL;
	}
	UBOOL AcceptInventory = (SavedActorCount!=Actors.Num());

	// Take control of the actor.
	Actor->SetPlayer( Player );
	Actor->Role       = ROLE_Authority;
	Actor->RemoteRole = RemoteRole;
	Actor->ShowFlags  = SHOW_Backdrop | SHOW_Actors | SHOW_PlayerCtrl | SHOW_RealTime | SHOW_CTVEPlay;
	Actor->RendMap	  = REN_DynLight;
	if( ParseParam(appCmdLine(),TEXT("alladmin")) || !NetDriver )
		Actor->bAdmin = 1;
	Actor->eventTravelPreAccept();

	// What the player had, by name; a lone player needs no name.
	Str = NULL;
	if( AcceptInventory )
	{
		const TCHAR* PlayerName = URL.GetOption( TEXT("NAME="), *FURL::DefaultName );
		if( PlayerName )
		{
			TMap<FString,FString>& Info = TravelInfo;
			FString* FoundItems = Info.Find( PlayerName );
			if( FoundItems )
				Str = **FoundItems;
		}
		if( !Str && GetLevelInfo()->NetMode==NM_Standalone )
		{
			TMap<FString,FString>::TIterator It(TravelInfo);
			if( It )
				Str = *It.Value();
		}
	}

	// Spawn the actors, and keep their properties.
	TCHAR ClassName[256], ActorName[256];
	TArray<FAcceptInfo> Accepted;
	while( Str && Parse(Str,TEXT("CLASS="),ClassName,ARRAY_COUNT(ClassName)) && Parse(Str,TEXT("NAME="),ActorName,ARRAY_COUNT(ActorName)) )
	{
		debugf( TEXT("Incoming travelling actor of class %s"), ClassName );
		FAcceptInfo* Accept=NULL;
		AActor* Spawned=NULL;
		UClass* Class=StaticLoadClass( AActor::StaticClass(), NULL, ClassName, NULL, LOAD_NoWarn|LOAD_AllowDll, PackageMap );
		if( !Class )
		{
			debugf( NAME_Log, TEXT("SpawnPlayActor: Cannot accept travelling class '%s'"), ClassName );
		}
		else if( Class->IsChildOf(APlayerPawn::StaticClass()) )
		{
			Accept = new(Accepted)FAcceptInfo(Actor,ActorName);
		}
		else if( (Spawned=SpawnActor( Class, NAME_None, Actor, NULL, Actor->Location, Actor->Rotation, NULL, 1 ))==NULL )
		{
			debugf( NAME_Log, TEXT("SpawnPlayActor: Failed to spawn travelling class '%s'"), ClassName );
		}
		else
		{
			debugf( NAME_Log, TEXT("SpawnPlayActor: Spawned travelling actor") );
			Accept = new(Accepted)FAcceptInfo(Spawned,ActorName);
		}

		TCHAR Buffer[256];
		ParseLine(&Str,Buffer,ARRAY_COUNT(Buffer),1);
		ParseLine(&Str,Buffer,ARRAY_COUNT(Buffer),1);
		while( ParseLine(&Str,Buffer,ARRAY_COUNT(Buffer),1) && appStrcmp(Buffer,TEXT("}"))!=0 )
			if( Accept )
				new(Accept->Parms)FString(Buffer);
	}

	// Set the properties, "Name=Value" or "Name[Element]=Value".
	for( i=0; i<Accepted.Num(); i++ )
	{
		for( INT j=0; j<Accepted(i).Parms.Num(); j++ )
		{
			const TCHAR* Ptr = *Accepted(i).Parms(j);
			while( *Ptr==' ' )
				Ptr++;
			TCHAR VarName[256], *VarEnd=VarName;
			while( appIsAlnum(*Ptr) || *Ptr=='_' )
				*VarEnd++ = *Ptr++;
			*VarEnd=0;
			INT Element=0;
			if( *Ptr=='[' )
			{
				Element=appAtoi(++Ptr);
				while( appIsDigit(*Ptr) )
					Ptr++;
				if( *Ptr++!=']' )
					continue;
			}
			if( *Ptr++!='=' )
				continue;
			for( TFieldIterator<UProperty> It(Accepted(i).Actor->GetClass()); It; ++It )
			{
				if
				(	(It->PropertyFlags & CPF_Travel)
				&&	appStricmp( It->GetName(), VarName )==0
				&&	Element<It->ArrayDim )
				{
					// Actors are named as they were saved.
					BYTE* Data = (BYTE*)Accepted(i).Actor + It->Offset + Element*It->ElementSize;
					UObjectProperty* Ref = Cast<UObjectProperty>( *It );
					if( Ref && Ref->PropertyClass->IsChildOf(AActor::StaticClass()) )
					{
						for( INT k=0; k<Accepted.Num(); k++ )
						{
							if( Accepted(k).Name==Ptr )
							{
								*(UObject**)Data = Accepted(k).Actor;
								break;
							}
						}
					}
					else It->ImportText( Ptr, Data, 0 );
				}
			}
		}
	}

	// Tell them, last to first, as each puts itself in front of the inventory.
	for( i=Accepted.Num()-1; i>=0; i-- )
		Accepted(i).Actor->eventTravelPreAccept();
	GetLevelInfo()->Game->eventAcceptInventory( Actor );
	for( i=Accepted.Num()-1; i>=0; i-- )
		Accepted(i).Actor->eventTravelPostAccept();
	Actor->eventTravelPostAccept();
	GetLevelInfo()->Game->eventPostLogin( Actor );

	return Actor;
	unguard;
}

/*-----------------------------------------------------------------------------
	Placing actors.
-----------------------------------------------------------------------------*/

// Moves Adjusted away from what is between it and TraceDest. Returns whether
// it then is free.
UBOOL ULevel::AdjustSpot( FVector& Adjusted, FVector TraceDest, FLOAT TraceLen, FVector Extent, UBOOL bActors, FCheckResult& Hit )
{
	SingleLineCheck( Hit, NULL, TraceDest, Adjusted, TRACE_VisBlocking );
	if( Hit.Time < 1.0 )
	{
		Adjusted = Adjusted + Hit.Normal * (1.05 - Hit.Time) * TraceLen;
		return SinglePointCheck( Hit, Adjusted, Extent, 0, GetLevelInfo(), bActors );
	}
	return 0;
}

// Finds a place near Location that a box fits in.
UBOOL ULevel::FindSpot
(
	FVector		Extent,
	FVector&	Location,
	UBOOL		bCheckActors,
	UBOOL		bAssumeFit
)
{
	guard(ULevel::FindSpot);

	// The middle must be free, and perhaps all is.
	FCheckResult Hit(1.0);
	FVector Adjusted;
	if( SinglePointCheck( Hit, Location, FVector(0,0,0), 0, GetLevelInfo(), bCheckActors )==1 )
	{
		if( Extent==FVector(0,0,0) )
			return 1;
		if( (!GIsEditor || bAssumeFit) && SinglePointCheck( Hit, Location, Extent, 0, GetLevelInfo(), bCheckActors )==1 )
			return 1;

		// Move away from what is above and below, and at the sides.
		Adjusted = Location;
		INT i;
		for( i=-1; i<2; i+=2 )
		{
			if
			(	AdjustSpot( Adjusted, Adjusted + FVector(0,0,i*(Extent.Z+2.0)), Extent.Z, Extent, bCheckActors, Hit )
			||	AdjustSpot( Adjusted, Adjusted + FVector(i*(Extent.X+2.0),0,0), Extent.X, Extent, bCheckActors, Hit )
			||	AdjustSpot( Adjusted, Adjusted + FVector(0,i*(Extent.Y+2.0),0), Extent.Y, Extent, bCheckActors, Hit ) )
			{
				Location = Adjusted;
				return 1;
			}
		}

		// From what is in the corners.
		FLOAT TraceLen = appSqrt(Extent.X*Extent.X + Extent.Y*Extent.Y + Extent.Z*Extent.Z) + 2.0;
		for( i=-1; i<2; i+=2 )
		{
			for( INT j=-1; j<2; j+=2 )
			{
				for( INT k=-1; k<2; k+=2 )
				{
					if( AdjustSpot( Adjusted, Adjusted + FVector(i*Extent.X,j*Extent.Y,k*Extent.Z), TraceLen, Extent, bCheckActors, Hit ) )
						goto Found;
				}
			}
		}
		if( (Adjusted-Location).SizeSquared() < 1.5*Extent.SizeSquared() )
		{
			if( SinglePointCheck( Hit, Adjusted, Extent, 0, GetLevelInfo(), bCheckActors )==1 )
			{
Found:
				Location = Adjusted;
				return 1;
			}
		}

		// Go up, and down again.
		Adjusted = Location;
		for( i=0; i<3; i++ )
		{
			Adjusted.Z += 20;
			if( SinglePointCheck( Hit, Adjusted, Extent, 0, GetLevelInfo(), bCheckActors )==1 )
			{
				SingleLineCheck( Hit, NULL, Location, Adjusted, TRACE_VisBlocking, Extent );
				if( Hit.Time < 1.0 )
				{
					Location.Z = Adjusted.Z + (Location.Z - Adjusted.Z) * Hit.Time;
					return 1;
				}
			}
		}
	}
	return 0;
	unguard;
}

// Whether a pawn may not go to a place, because of the cylinder it is told to
// keep to.
static UBOOL CheckMovementConstraint( APawn* Pawn, FVector NewLocation )
{
	FVector Center = Pawn->MovementConstraintActor->Location;
	FLOAT Radius = Pawn->MovementConstraintActor->CollisionRadius;
	FLOAT Height = Pawn->MovementConstraintActor->CollisionHeight;
	if( Center.Z+Height>NewLocation.Z && NewLocation.Z>Center.Z-Height && (NewLocation-Center).Size()<Radius )
	{
		if( Pawn->bOutsideConstraint )
		{
			if( Pawn->eventCanIEnterMovementConstraint() )
				Pawn->bOutsideConstraint = 0;
			else
				return 1;
		}
	}
	else if( !Pawn->bOutsideConstraint )
	{
		if( Pawn->eventCanIExitMovementConstraint() )
			Pawn->bOutsideConstraint = 1;
		else
			return 1;
	}
	return 0;
}

// Puts an actor somewhere else, wherever it is now. Returns whether it fits.
UBOOL ULevel::FarMoveActor( AActor* Actor, FVector DestLocation, UBOOL Test, UBOOL bNoCheck )
{
	guard(ULevel::FarMoveActor);
	check(Actor!=NULL);
	if( (Actor->bStatic || !Actor->bMovable) && !GIsEditor )
		return 0;
	if( !Test && Actor->bIsPawn )
	{
		APawn* Pawn = Cast<APawn>( Actor );
		if( Pawn && Pawn->MovementConstraintActor && CheckMovementConstraint( Pawn, DestLocation ) )
			return 1;
	}
	FTime StartTime = appSeconds();
	if( Actor->bCollideActors && Hash )
		Hash->RemoveActor( Actor );

	FVector NewLocation = DestLocation;
	INT Result = 1;
	if( !bNoCheck && (Actor->bCollideWorld || (Actor->bCollideWhenPlacing && (GetLevelInfo()->NetMode != NM_Client))) )
		Result = FindSpot( Actor->GetCylinderExtent(), NewLocation, 0, 0 );
	FTime EndTime = appSeconds();

	if( Result && !Test && !bNoCheck )
		Result = !CheckEncroachment( Actor, NewLocation, Actor->Rotation, 1 );
	if( Result )
	{
		if( !Test )
		{
			// What stood on it doesn't come along.
			if( Actor->StandingCount > 0 )
				for( INT i=0; i<Actors.Num(); i++ )
					if( Actors(i) && Actors(i)->Base == Actor )
						Actors(i)->SetBase( NULL );
			Actor->bJustTeleported = 1;
		}
		Actor->Location = NewLocation;
		Actor->OldLocation = NewLocation;
	}

	// The zone comes after the hash, as it may move the actor again.
	if( Actor->bCollideActors && Hash )
		Hash->AddActor( Actor );
	if( Result )
		SetActorZone( Actor, Test );
	return Result;
	unguard;
}

UBOOL ULevel::DropToFloor( AActor* Actor )
{
	guard(ULevel::DropToFloor);
	check(Actor!=NULL);
	FCheckResult Hit(1.0);
	MoveActor( Actor, FVector(0,0,-1000), Actor->Rotation, Hit );
	return Hit.Time < 1.0;
	unguard;
}

// Moves an actor as far as it gets, with what is based on it, and tells those
// it bumps into, touches or leaves. Returns whether it moved.
UBOOL ULevel::MoveActor
(
	AActor*			Actor,
	FVector			Delta,
	FRotator		NewRotation,
	FCheckResult&	Hit,
	UBOOL			bTest,
	UBOOL			bIgnorePawns,
	UBOOL			bIgnoreBases,
	UBOOL			bNoFail
)
{
	guard(ULevel::MoveActor);
	check(Actor!=NULL);
	if( (Actor->bStatic || !Actor->bMovable) && !GIsEditor )
		return 0;

	// Only turning is easy.
	if( Delta.IsNearlyZero() )
	{
		if( NewRotation==Actor->Rotation )
		{
			return 1;
		}
		else if( !Actor->StandingCount && !Actor->IsMovingBrush() )
		{
			Actor->Rotation  = NewRotation;
			return 1;
		}
	}
	if( !bTest && Actor->bIsPawn )
	{
		APawn* Pawn = Cast<APawn>( Actor );
		if( Pawn && Pawn->MovementConstraintActor && CheckMovementConstraint( Pawn, Actor->Location + Delta ) )
			return 1;
	}

	// Look a little further than it goes.
	Hit = FCheckResult(1.0);
	NumMoves++;
	clock(MoveCycles);
	FMemMark Mark(GMem);
	FLOAT DeltaSize;
	FVector DeltaDir;
	if( Delta.IsNearlyZero() )
	{
		DeltaSize = 0;
		DeltaDir = Delta;
	}
	else
	{
		DeltaSize = Delta.Size();
		DeltaDir = Delta/DeltaSize;
	}
	FLOAT TestAdjust	   = 2.0;
	FVector TestDelta      = Delta + TestAdjust * DeltaDir;
	INT     MaybeTouched   = 0;
	FCheckResult* FirstHit = NULL;

	// What is in the way.
	if( (Actor->bCollideActors || Actor->bCollideWorld) && !Actor->IsMovingBrush() && Delta!=FVector(0,0,0) )
	{
		FirstHit = MultiLineCheck
		(
			GMem,
			Actor->Location + TestDelta,
			Actor->Location,
			Actor->GetCylinderExtent(),
			(Actor->bCollideActors && !Actor->IsMovingBrush()) ? 1 : 0,
			(Actor->bCollideWorld  && !Actor->IsMovingBrush()) ? GetLevelInfo() : NULL,
			0
		);
		if( Actor->bCollideWorld || Actor->bBlockActors || Actor->bBlockPlayers )
		{
			for( FCheckResult* Test=FirstHit; Test; Test=Test->GetNext() )
			{
				if
				(	(!bIgnorePawns || Test->Actor->bStatic || (!Test->Actor->IsA(APawn::StaticClass()) && !Test->Actor->IsA(ADecoration::StaticClass())))
				&&	(!bIgnoreBases || !Actor->IsBasedOn(Test->Actor))
				&&	(!Test->Actor->IsBasedOn(Actor)               ) )
				{
					MaybeTouched = 1;
					if( Actor->IsBlockedBy(Test->Actor) )
					{
						Hit = *Test;
						break;
					}
				}
			}
		}
	}

	// How far it gets.
	FVector FinalDelta = Delta;
	if( Hit.Time < 1.0 && !bNoFail )
	{
		FLOAT FinalDeltaSize = (DeltaSize + TestAdjust) * Hit.Time;
		if( FinalDeltaSize <= TestAdjust )
		{
			FinalDelta = FVector(0,0,0);
			Hit.Time = 0.0;
		}
		else
		{
			FVector AdjustDelta = TestAdjust * DeltaDir;
			FinalDelta = TestDelta * Hit.Time - AdjustDelta;
			Hit.Time   = (FinalDeltaSize - TestAdjust) / DeltaSize;
		}
	}

	// What stands on it comes along.
	if( Actor->StandingCount && !bTest )
	{
		for( INT i=0; i<Actors.Num(); i++ )
		{
			AActor* Other = Actors(i);
			if( Other && Other->Base==Actor )
			{
				FVector   RotMotion( 0, 0, 0 );
				FRotator DeltaRot ( 0, NewRotation.Yaw - Actor->Rotation.Yaw, 0 );
				if( NewRotation != Actor->Rotation )
				{
					FRotator ReducedRotation = FRotator( 0, ReduceAngle(NewRotation.Yaw) - ReduceAngle(Actor->Rotation.Yaw), 0 );
					FVector   Pointer         = Actor->Location - Other->Location;
					RotMotion                 = Pointer - Pointer.TransformVectorBy( GMath.UnitCoords * ReducedRotation );
				}
				FCheckResult Hit(1.0);
				MoveActor( Other, FinalDelta + RotMotion, Other->Rotation + DeltaRot, Hit, 0, 0, 1 );
				if( Other->IsA(APawn::StaticClass()) )
					((APawn*)Other)->ViewRotation += DeltaRot;
			}
		}
	}

	// It may not want to.
	if( !bTest && !bNoFail && !Actor->IsA(APawn::StaticClass()) && CheckEncroachment( Actor, Actor->Location + FinalDelta, NewRotation, 0 ) )
	{
		Mark.Pop();
		unclock(MoveCycles);
		return 0;
	}

	// Move.
	if( Actor->bCollideActors && Hash )
		Hash->RemoveActor( Actor );
	Actor->Location += FinalDelta;
	Actor->Rotation  = NewRotation;
	if( Actor->bCollideActors && Hash )
		Hash->AddActor( Actor );

	if( !bTest )
	{
		// The actor bumped into.
		if( Hit.Actor && Hit.Actor!=GetLevelInfo() && !Actor->IsBasedOn(Hit.Actor) )
		{
			Hit.Actor->eventBump2( Actor, Hit.Location, -1 * Hit.Normal );
			Actor->eventBump2( Hit.Actor, Hit.Location, Hit.Normal );
			Hit.Actor->eventBump( Actor );
			Actor->eventBump( Hit.Actor );
		}

		// Those touched on the way there.
		if( MaybeTouched || !Actor->bBlockActors || !Actor->bBlockPlayers )
			for( FCheckResult* Test=FirstHit; Test && Test->Time<Hit.Time; Test=Test->GetNext() )
				if
				(	(!Test->Actor->IsBasedOn(Actor))
				&&	(!bIgnoreBases || !Actor->IsBasedOn(Test->Actor))
				&&	(!Actor->IsBlockedBy(Test->Actor))
				&&	(Actor->IsOverlapping(Test->Actor)) )
					Actor->BeginTouch( Test->Actor );

		// Those it left.
		for( INT i=0; i<ARRAY_COUNT(Actor->Touching); i++ )
			if( Actor->Touching[i] && !Actor->IsOverlapping(Actor->Touching[i]) )
				Actor->EndTouch( Actor->Touching[i], 0 );
	}

	SetActorZone( Actor, bTest );
	Mark.Pop();
	unclock(MoveCycles);
	return Hit.Time>0.0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Encroachment.
-----------------------------------------------------------------------------*/

// Whether an actor must not move somewhere because of who is there. A mover
// first tries to push them away.
UBOOL ULevel::CheckEncroachment
(
	AActor*		Actor,
	FVector		TestLocation,
	FRotator	TestRotation,
	UBOOL		bTouchNotify
)
{
	guard(ULevel::CheckEncroachment);
	check(Actor);
	if( !Actor->bCollideActors && !Actor->bBlockActors && !Actor->bBlockPlayers && !Actor->IsMovingBrush() )
		return 0;

	// Ask the actor about everyone it would encroach on.
	FMemMark Mark(GMem);
	FCheckResult* FirstHit = Hash ? Hash->ActorEncroachmentCheck( GMem, Actor, TestLocation, TestRotation, 0 ) : NULL;
	FCheckResult* Test;
	for( Test=FirstHit; Test!=NULL; Test=Test->GetNext() )
	{
		INT noProcess = 0;
		if
		(	Test->Actor!=Actor
		&&	Test->Actor!=GetLevelInfo()
		&&	Actor->IsBlockedBy( Test->Actor ) )
		{
			if( Actor->IsMovingBrush() && !Test->Actor->IsMovingBrush() )
			{
				// Push it the way the mover goes, and see whether that helped.
				FVector MoveDir = TestLocation - Actor->Location;
				Test->Actor->moveSmooth( MoveDir );
				FCheckResult* RecheckHit = Hash->ActorEncroachmentCheck( GMem, Actor, TestLocation, TestRotation, 0 );
				noProcess = 1;
				for( FCheckResult* Recheck = RecheckHit; Recheck!=NULL; Recheck=Recheck->GetNext() )
				{
					if( Recheck->Actor == Test->Actor )
					{
						noProcess = 0;
						break;
					}
				}
				if( !noProcess )
				{
					// It didn't, so push it back.
					FVector RealLocation = Actor->Location;
					Actor->Location = TestLocation;
					Test->Actor->moveSmooth( -1 * MoveDir );
					Actor->Location = RealLocation;
				}
			}
			if( !noProcess && Actor->eventEncroachingOn(Test->Actor) )
			{
				Mark.Pop();
				return 1;
			}
		}
	}

	// Those it left.
	if( bTouchNotify )
	{
		for( INT i=0; i<ARRAY_COUNT(Actor->Touching); i++ )
			if( Actor->Touching[i] && !Actor->IsOverlapping(Actor->Touching[i]) )
				Actor->EndTouch( Actor->Touching[i], 0 );
	}

	// Those it encroaches on or touches.
	for( Test = FirstHit; Test; Test=Test->GetNext() )
	{
		if
		(	Test->Actor!=Actor
		&&	Test->Actor!=GetLevelInfo() )
		{
			if( Actor->IsBlockedBy(Test->Actor) )
				Test->Actor->eventEncroachedBy(Actor);
			else if( bTouchNotify )
				Actor->BeginTouch( Test->Actor );
		}
	}
	Mark.Pop();
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Point checks.
-----------------------------------------------------------------------------*/

// Finds the nearest hit. Returns 1 if there is none.
UBOOL ULevel::SinglePointCheck
(
	FCheckResult&	Hit,
	FVector			Location,
	FVector			Extent,
	DWORD			ExtraNodeFlags,
	ALevelInfo*		Level,
	UBOOL			bActors
)
{
	guard(ULevel::SinglePointCheck);
	FMemMark Mark(GMem);
	FCheckResult* Hits = MultiPointCheck( GMem, Location, Extent, ExtraNodeFlags, Level, bActors );
	if( !Hits )
	{
		Mark.Pop();
		return 1;
	}
	Hit = *Hits;
	for( Hits = Hits->GetNext(); Hits!=NULL; Hits = Hits->GetNext() )
		if( (Hits->Location-Location).SizeSquared() < (Hit.Location-Location).SizeSquared() )
			Hit = *Hits;
	Mark.Pop();
	return 0;
	unguard;
}

FCheckResult* ULevel::MultiPointCheck( FMemStack& Mem, FVector Location, FVector Extent, DWORD ExtraNodeFlags, ALevelInfo* Level, UBOOL bActors )
{
	guard(ULevel::MultiPointCheck);
	FCheckResult* Result=NULL;
	if( bActors && Hash )
		Result = Hash->ActorPointCheck( Mem, Location, Extent, ExtraNodeFlags );
	if( Level )
	{
		FCheckResult TestHit(1.0);
		if( Level->GetLevel()->Model->PointCheck( TestHit, NULL, Location, Extent, 0 )==0 )
		{
			TestHit.GetNext() = Result;
			Result            = new(GMem)FCheckResult(TestHit);
			Result->Actor     = Level;
		}
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Line checks.
-----------------------------------------------------------------------------*/

// Finds the first hit of the kinds the flags ask for. Returns 1 if there is
// none.
UBOOL ULevel::SingleLineCheck
(
	FCheckResult&	Hit,
	AActor*			SourceActor,
	const FVector&	End,
	const FVector&	Start,
	DWORD           TraceFlags,
	FVector			Extent,
	BYTE			ExtraNodeFlags
)
{
	guard(ULevel::Trace);

	// Remember it, to draw it.
	if( bTraceLines && SourceActor && !Cast<ACTVE_Camera>(SourceActor) )
	{
		INT i;
		for( i=0; i<TracedLines.Num(); i++ )
			if( TracedLines(i).Actor==SourceActor && TracedLines(i).Start==Start && TracedLines(i).End==End )
				break;
		if( i==TracedLines.Num() )
		{
			FTracedLine Line;
			Line.Time  = TimeSeconds;
			Line.Actor = SourceActor;
			Line.Start = Start;
			Line.End   = End;
			TracedLines.AddItem( Line );
		}
		else TracedLines(i).Time = TimeSeconds;
	}

	// All hits.
	FMemMark Mark(GMem);
	FCheckResult* FirstHit = MultiLineCheck
	(
		GMem,
		End,
		Start,
		Extent,
		(TraceFlags & TRACE_AllColliding) ? 1 : 0,
		(TraceFlags & TRACE_Level       ) ? GetLevelInfo() : NULL,
		ExtraNodeFlags
	);

	// The first that counts.
	FCheckResult* Check;
	for( Check=FirstHit; Check!=NULL; Check=Check->GetNext() )
	{
		if( !SourceActor || !SourceActor->IsOwnedBy( Check->Actor ) )
		{
			if( Check->Actor->IsA(ALevelInfo::StaticClass()) )
			{
				if( TraceFlags & TRACE_Level )
					break;
			}
			else if( Check->Actor->IsA(APawn::StaticClass()) )
			{
				if( TraceFlags & TRACE_Pawns )
					break;
			}
			else if( Check->Actor->IsA(AMover::StaticClass()) )
			{
				if( TraceFlags & TRACE_Movers )
					break;
			}
			else if( Check->Actor->IsA(AZoneInfo::StaticClass()) )
			{
				if( TraceFlags & TRACE_ZoneChanges )
					break;
			}
			else if( TraceFlags & TRACE_Others )
			{
				if( TraceFlags & TRACE_OnlyProjActor )
				{
					if( Check->Actor->bProjTarget || Check->Actor->bBlockActors || Check->Actor->bBlockPlayers )
						break;
				}
				else break;
			}
		}
	}
	if( Check )
	{
		Hit = *Check;
	}
	else
	{
		Hit.Time = 1.0;
		Hit.Actor = NULL;
	}
	Mark.Pop();
	return Check==NULL;
	unguard;
}

// Finds all hits, in order.
FCheckResult* ULevel::MultiLineCheck
(
	FMemStack&		Mem,
	FVector			End,
	FVector			Start,
	FVector			Extent,
	UBOOL			bCheckActors,
	ALevelInfo*		LevelInfo,
	BYTE			ExtraNodeFlags
)
{
	guard(ULevel::MultiLineCheck);
	INT NumHits=0;
	FCheckResult Hits[64];

	// The level; what is behind it doesn't matter.
	FLOAT Dilation = 1.f;
	INT bOnlyCheckForMovers = 0;
	INT bHitWorld = 0;
	guard(CheckWithLevel);
	if( LevelInfo && LevelInfo->GetLevel()->Model->LineCheck( Hits[NumHits], NULL, End, Start, Extent, ExtraNodeFlags )==0 )
	{
		bHitWorld = 1;
		Hits[NumHits].Actor = LevelInfo;
		FLOAT Dist = (Hits[NumHits].Location - Start).Size();
		Dilation = ::Min( 1.f, Hits[NumHits].Time * (Dist + 5)/(Dist+0.0001f) );
		End = Start + (End - Start) * Dilation;
		if( (Hits[NumHits].Time < 0.01) && (Dist < 30) )
			bOnlyCheckForMovers = 1;
		NumHits++;
	}
	unguard;

	// The actors.
	guard(CheckWithActors);
	if( bCheckActors && Hash )
	{
		for( FCheckResult* Link=Hash->ActorLineCheck( Mem, End, Start, Extent, ExtraNodeFlags ); Link && NumHits<ARRAY_COUNT(Hits); Link=Link->GetNext() )
		{
			if( !bOnlyCheckForMovers || Link->Actor->IsA(AMover::StaticClass()) )
			{
				// A mover that is flush with the level comes before it.
				if
				(	bHitWorld
				&&	Link->Actor->IsA(AMover::StaticClass())
				&&	(Link->Normal == Hits[0].Normal)
				&&	((Link->Location - Hits[0].Location).SizeSquared() < 4) )
				{
					FVector TraceDir = End - Start;
					FLOAT TraceDist = TraceDir.Size() + 0.0001f;
					TraceDir = TraceDir/TraceDist;
					Link->Location = Hits[0].Location - 2 * TraceDir;
					Link->Time = (Link->Location - Start).Size() / TraceDist;
				}
				Link->Time *= Dilation;
				Hits[NumHits++] = *Link;
			}
		}
	}
	unguard;

	// Sort and link them.
	FCheckResult* Result = NULL;
	if( NumHits )
	{
		appQsort( Hits, NumHits, sizeof(Hits[0]), (QSORT_COMPARE)CompareHits );
		Result = new(Mem,NumHits)FCheckResult;
		for( INT i=0; i<NumHits; i++ )
		{
			Result[i]      = Hits[i];
			Result[i].Next = (i+1<NumHits) ? &Result[i+1] : NULL;
		}
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Zones.
-----------------------------------------------------------------------------*/

// Finds the zones an actor is in, and tells it and them if it changed zone.
void ULevel::SetActorZone( AActor* Actor, UBOOL bTest, UBOOL bForceRefresh )
{
	guard(ULevel::SetActorZone);
	check(Actor);
	if( Actor->bDeleteMe )
		return;

	// The level info is everywhere.
	if( Actor == GetLevelInfo() )
	{
		Actor->Region = FPointRegion( GetLevelInfo() );
		return;
	}
	APawn* Pawn = Actor->IsA(APawn::StaticClass()) ? (APawn*)Actor : NULL;

	// Forget where it was.
	if( bForceRefresh )
	{
		Actor->Region = FPointRegion( GetLevelInfo() );
		if( Pawn )
			Pawn->FootRegion = Pawn->HeadRegion = FPointRegion( GetLevelInfo() );
	}

	// The zone its middle is in.
	FPointRegion NewRegion = Model->PointRegion( Actors.Num() ? GetLevelInfo() : (ALevelInfo*)Actor, Actor->Location );
	if( NewRegion.Zone!=Actor->Region.Zone )
	{
		if( !bTest )
		{
			Actor->Region.Zone->eventActorLeaving( Actor );
			Actor->eventZoneChange( NewRegion.Zone );
		}
		Actor->Region = NewRegion;
		if( !bTest )
		{
			Actor->Region.Zone->eventActorEntered( Actor );
		}
	}
	else Actor->Region = NewRegion;

	if( Pawn )
	{
		// A player's chest, another pawn's head.
		ACTVE_PlayerPawn* Player = Actor->IsA(ACTVE_PlayerPawn::StaticClass()) ? (ACTVE_PlayerPawn*)Actor : NULL;
		if( Player )
		{
			FVector ChestLocation = Player->GetChestLocation( Player->Location );
			FPointRegion NewChestRegion = Model->PointRegion( GetLevelInfo(), ChestLocation );
			if( NewChestRegion.Zone!=Player->ChestRegion.Zone && !bTest )
				Player->eventChestZoneChange( NewChestRegion.Zone );
			Player->ChestRegion = NewChestRegion;
		}
		else
		{
			FPointRegion NewHeadRegion = Model->PointRegion( GetLevelInfo(), Pawn->Location + FVector(0,0,Pawn->EyeHeight) );
			if( NewHeadRegion.Zone!=Pawn->HeadRegion.Zone && !bTest )
				Pawn->eventHeadZoneChange( NewHeadRegion.Zone );
			Pawn->HeadRegion = NewHeadRegion;
		}

		// The feet.
		FPointRegion NewFootRegion = Model->PointRegion( GetLevelInfo(), Pawn->Location - FVector(0,0,Pawn->CollisionHeight) );
		if( NewFootRegion.Zone!=Pawn->FootRegion.Zone && !bTest )
			Pawn->eventFootZoneChange( NewFootRegion.Zone );
		Pawn->FootRegion = NewFootRegion;

		// Let the other players know.
		if( (GetLevelInfo()->NetMode != NM_Client) && Pawn->PlayerReplicationInfo )
			Pawn->PlayerReplicationInfo->PlayerZone = Pawn->Region.Zone;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
