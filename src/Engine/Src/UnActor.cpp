/*=============================================================================
	UnActor.cpp: Actors: replication and the basics.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"


/*-----------------------------------------------------------------------------
	Classes.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(AActor);
IMPLEMENT_CLASS(ALight);
IMPLEMENT_CLASS(AWeapon);
IMPLEMENT_CLASS(ALevelInfo);
IMPLEMENT_CLASS(AGameInfo);
IMPLEMENT_CLASS(ACamera);
IMPLEMENT_CLASS(AZoneInfo);
IMPLEMENT_CLASS(ASkyZoneInfo);
IMPLEMENT_CLASS(APathNode);
IMPLEMENT_CLASS(ANavigationPoint);
IMPLEMENT_CLASS(AScout);
IMPLEMENT_CLASS(AInterpolationPoint);
IMPLEMENT_CLASS(ACTVE_InterpolationPoint);
IMPLEMENT_CLASS(ADecoration);
IMPLEMENT_CLASS(AProjectile);
IMPLEMENT_CLASS(AWarpZoneInfo);
IMPLEMENT_CLASS(ATeleporter);
IMPLEMENT_CLASS(APlayerStart);
IMPLEMENT_CLASS(AKeypoint);
IMPLEMENT_CLASS(AInventory);
IMPLEMENT_CLASS(AInventorySpot);
IMPLEMENT_CLASS(ATriggers);
IMPLEMENT_CLASS(ATrigger);
IMPLEMENT_CLASS(ATriggerMarker);
IMPLEMENT_CLASS(AButtonMarker);
IMPLEMENT_CLASS(AWarpZoneMarker);
IMPLEMENT_CLASS(AHUD);
IMPLEMENT_CLASS(AMenu);
IMPLEMENT_CLASS(ASavedMove);
IMPLEMENT_CLASS(ACarcass);
IMPLEMENT_CLASS(ALiftCenter);
IMPLEMENT_CLASS(ALiftExit);
IMPLEMENT_CLASS(AInfo);
IMPLEMENT_CLASS(AReplicationInfo);
IMPLEMENT_CLASS(APlayerReplicationInfo);
IMPLEMENT_CLASS(AInternetInfo);
IMPLEMENT_CLASS(AStatLog);
IMPLEMENT_CLASS(AStatLogFile);
IMPLEMENT_CLASS(ATimeDemo);

// Script's ints that C++ keeps a pointer in (config/Engine/module.toml).
IMPLEMENT_SCRIPT_SLOT(StatLog,Context,sizeof(void*),alignof(void*))
IMPLEMENT_SCRIPT_SLOT(StatLogFile,LogAr,sizeof(void*),alignof(void*))
IMPLEMENT_SCRIPT_SLOT(TimeDemo,FileAr,sizeof(void*),alignof(void*))
IMPLEMENT_CLASS(AGameReplicationInfo);
IMPLEMENT_CLASS(ULevelSummary);
IMPLEMENT_CLASS(Alocationid);
IMPLEMENT_CLASS(ADecal);

/*-----------------------------------------------------------------------------
	Replication.
-----------------------------------------------------------------------------*/

// Whether a property differs from what the other side has. Floats are
// compared as bits; an object that can't be sent counts as none.
UBOOL NEQ( BYTE A, BYTE B, UPackageMap* Map )
{
	return A!=B;
}
UBOOL NEQ( INT A, INT B, UPackageMap* Map )
{
	return A!=B;
}
UBOOL NEQ( BITFIELD A, BITFIELD B, UPackageMap* Map )
{
	return A!=B;
}
UBOOL NEQ( FLOAT& A, FLOAT& B, UPackageMap* Map )
{
	return *(INT*)&A!=*(INT*)&B;
}
UBOOL NEQ( FVector& A, FVector& B, UPackageMap* Map )
{
	return ((INT*)&A)[0]!=((INT*)&B)[0] || ((INT*)&A)[1]!=((INT*)&B)[1] || ((INT*)&A)[2]!=((INT*)&B)[2];
}
UBOOL NEQ( FRotator& A, FRotator& B, UPackageMap* Map )
{
	return A.Pitch!=B.Pitch || A.Yaw!=B.Yaw || A.Roll!=B.Roll;
}
UBOOL NEQ( UObject* A, UObject* B, UPackageMap* Map )
{
	return (Map->CanSerializeObject(A) ? A : NULL)!=B;
}
UBOOL NEQ( FName& A, FName B, UPackageMap* Map )
{
	return *(INT*)&A!=*(INT*)&B;
}
UBOOL NEQ( FColor& A, FColor& B, UPackageMap* Map )
{
	return *(INT*)&A!=*(INT*)&B;
}
UBOOL NEQ( FPlane& A, FPlane& B, UPackageMap* Map )
{
	return ((INT*)&A)[0]!=((INT*)&B)[0] || ((INT*)&A)[1]!=((INT*)&B)[1] || ((INT*)&A)[2]!=((INT*)&B)[2] || ((INT*)&A)[3]!=((INT*)&B)[3];
}
UBOOL NEQ( FString A, FString B, UPackageMap* Map )
{
	return A!=B;
}

// Adds a property of class c to the list if it differs.
#define DOREP(c,v) \
	if( NEQ( v, ((A##c*)Recent)->v, Map ) ) \
	{ \
		static UProperty* sp##v = FindObjectChecked<UProperty>( A##c::StaticClass(), TEXT(#v) ); \
		*Ptr++ = sp##v->RepIndex; \
	}

// Adds the elements of an array property that differ.
#define DOREPARRAY(c,v) \
	static UProperty* sp##v = FindObjectChecked<UProperty>( A##c::StaticClass(), TEXT(#v) ); \
	for( INT i=0; i<ARRAY_COUNT(v); i++ ) \
		if( NEQ( v[i], ((A##c*)Recent)->v[i], Map ) ) \
			*Ptr++ = sp##v->RepIndex+i;

// The properties to send, as the scripts' replication blocks have it.
INT* AActor::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(AActor::GetOptimizedRepList);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			DOREP(Actor,Owner);
			DOREP(Actor,Role);
			DOREP(Actor,RemoteRole);
			DOREP(Actor,bCollideActors);
			DOREP(Actor,bCollideWorld);
			DOREP(Actor,LightType);
			DOREP(Actor,bHidden);
			DOREP(Actor,bOnlyOwnerSee);
			DOREP(Actor,Texture);
			DOREP(Actor,DrawScale);
			DOREP(Actor,PrePivot);
			DOREP(Actor,DrawType);
			DOREP(Actor,AmbientGlow);
			DOREP(Actor,Fatness);
			DOREP(Actor,ScaleGlow);
			DOREP(Actor,bUnlit);
			DOREP(Actor,Style);
			if( bNetOwner )
			{
				DOREP(Actor,bNetOwner);
				DOREP(Actor,Inventory);
			}
			if( bReplicateInstigator && RemoteRole>=ROLE_SimulatedProxy )
			{
				DOREP(Actor,Instigator);
			}
			if( !bNetOwner || !bClientAnim )
			{
				DOREP(Actor,AmbientSound);
			}
			if( AmbientSound!=NULL && (!bNetOwner || !bClientAnim) )
			{
				DOREP(Actor,SoundRadius);
				DOREP(Actor,SoundVolume);
				DOREP(Actor,SoundPitch);
			}
			if( bCollideActors || bCollideWorld )
			{
				DOREP(Actor,bBlockActors);
				DOREP(Actor,bBlockPlayers);
				DOREP(Actor,CollisionRadius);
				DOREP(Actor,CollisionHeight);
			}
			if( !bCarriedItem && (bNetInitial || bSimulatedPawn || RemoteRole<ROLE_SimulatedProxy) )
			{
				DOREP(Actor,Location);
			}
			if( !bCarriedItem && (DrawType==DT_Mesh || DrawType==DT_Brush) && (bNetInitial || bSimulatedPawn || RemoteRole<ROLE_SimulatedProxy) )
			{
				DOREP(Actor,Rotation);
			}
			if( DrawType==DT_Mesh )
			{
				DOREP(Actor,Mesh);
				DOREP(Actor,bMeshEnviroMap);
				DOREP(Actor,Skin);
				DOREPARRAY(Actor,MultiSkins);
				if( ((RemoteRole<=ROLE_SimulatedProxy) && (!bNetOwner || !bClientAnim)) || bDemoRecording )
				{
					DOREP(Actor,AnimSequence);
					DOREP(Actor,SimAnim);
					DOREP(Actor,AnimMinRate);
					DOREP(Actor,bAnimNotify);
				}
			}
			else if( DrawType==DT_Sprite )
			{
				if( !bHidden && (!bOnlyOwnerSee || bNetOwner) )
				{
					DOREP(Actor,Sprite);
				}
			}
			if( DrawType==DT_Brush )
			{
				DOREP(Actor,Brush);
			}
			if( LightType!=LT_None )
			{
				DOREP(Actor,LightEffect);
				DOREP(Actor,LightBrightness);
				DOREP(Actor,LightHue);
				DOREP(Actor,LightSaturation);
				DOREP(Actor,LightRadius);
				DOREP(Actor,LightPeriod);
				DOREP(Actor,LightPhase);
				DOREP(Actor,VolumeBrightness);
				DOREP(Actor,VolumeRadius);
				DOREP(Actor,bSpecialLit);
			}
			if( RemoteRole==ROLE_SimulatedProxy )
			{
				DOREP(Actor,Base);
				if( bNetInitial )
				{
					if( !bSimulatedPawn )
					{
						DOREP(Actor,Physics);
						DOREP(Actor,Acceleration);
						DOREP(Actor,bBounce);
					}
					if( Physics==PHYS_Rotating )
					{
						DOREP(Actor,bFixedRotationDir);
						DOREP(Actor,bRotateToDesired);
						DOREP(Actor,RotationRate);
						DOREP(Actor,DesiredRotation);
					}
				}
			}
			else if( bSimFall )
			{
				DOREP(Actor,Physics);
				DOREP(Actor,Acceleration);
				DOREP(Actor,bBounce);
			}
			if( bSimFall || bIsMover || (RemoteRole==ROLE_SimulatedProxy && (bNetInitial || bSimulatedPawn)) )
			{
				DOREP(Actor,Velocity);
			}
		}
	}
	return Ptr;
	unguard;
}

INT* APawn::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(APawn::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			DOREP(Pawn,Weapon);
			DOREP(Pawn,PlayerReplicationInfo);
			DOREP(Pawn,Health);
			DOREP(Pawn,bCanFly);
			if( bNetOwner )
			{
				DOREP(Pawn,bIsPlayer);
				DOREP(Pawn,carriedDecoration);
				DOREP(Pawn,SelectedItem);
				DOREP(Pawn,GroundSpeed);
				DOREP(Pawn,WaterSpeed);
				DOREP(Pawn,AirSpeed);
				DOREP(Pawn,AccelRate);
				DOREP(Pawn,JumpZ);
				DOREP(Pawn,AirControl);
				DOREP(Pawn,bBehindView);
				DOREP(Pawn,MoveTarget);
			}
		}
		if( (bNetOwner && bIsPlayer && bNetInitial && Role==ROLE_Authority) || bDemoRecording )
		{
			DOREP(Pawn,ViewRotation);
		}
		if( bDemoRecording )
		{
			DOREP(Pawn,EyeHeight);
		}
	}
	return Ptr;
	unguard;
}

INT* APlayerPawn::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(APlayerPawn::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			if( bNetOwner )
			{
				DOREP(PlayerPawn,ViewTarget);
				DOREP(PlayerPawn,ScoringType);
				DOREP(PlayerPawn,HUDType);
				DOREP(PlayerPawn,GameReplicationInfo);
				DOREP(PlayerPawn,bFixedCamera);
				DOREP(PlayerPawn,bNeverAutoSwitch);
				DOREP(PlayerPawn,TargetViewRotation);
				DOREP(PlayerPawn,TargetEyeHeight);
				DOREP(PlayerPawn,TargetWeaponViewOffset);
			}
			if( bDemoRecording )
			{
				DOREP(PlayerPawn,DemoViewPitch);
				DOREP(PlayerPawn,DemoViewYaw);
			}
		}
		else
		{
			DOREP(PlayerPawn,Password);
			DOREP(PlayerPawn,bReadyToPlay);
		}
	}
	return Ptr;
	unguard;
}

INT* AMover::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(AMover::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			DOREP(Mover,SimOldPos);
			DOREP(Mover,SimOldRotPitch);
			DOREP(Mover,SimOldRotYaw);
			DOREP(Mover,SimOldRotRoll);
			DOREP(Mover,SimInterpolate);
			DOREP(Mover,RealPosition);
			DOREP(Mover,RealRotation);
		}
	}
	return Ptr;
	unguard;
}

INT* AZoneInfo::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(AZoneInfo::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			DOREP(ZoneInfo,ZoneGravity);
			DOREP(ZoneInfo,ZoneVelocity);
			DOREP(ZoneInfo,AmbientBrightness);
			DOREP(ZoneInfo,AmbientHue);
			DOREP(ZoneInfo,AmbientSaturation);
			DOREP(ZoneInfo,TexUPanSpeed);
			DOREP(ZoneInfo,TexVPanSpeed);
			DOREP(ZoneInfo,bReverbZone);
			DOREP(ZoneInfo,FogColor);
		}
	}
	return Ptr;
	unguard;
}

INT* APlayerReplicationInfo::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(APlayerReplicationInfo::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			DOREP(PlayerReplicationInfo,PlayerName);
			DOREP(PlayerReplicationInfo,OldName);
			DOREP(PlayerReplicationInfo,PlayerID);
			DOREP(PlayerReplicationInfo,TeamName);
			DOREP(PlayerReplicationInfo,Team);
			DOREP(PlayerReplicationInfo,TeamID);
			DOREP(PlayerReplicationInfo,Score);
			DOREP(PlayerReplicationInfo,Deaths);
			DOREP(PlayerReplicationInfo,Spree);
			DOREP(PlayerReplicationInfo,VoiceType);
			DOREP(PlayerReplicationInfo,HasFlag);
			DOREP(PlayerReplicationInfo,Ping);
			DOREP(PlayerReplicationInfo,PacketLoss);
			DOREP(PlayerReplicationInfo,bIsFemale);
			DOREP(PlayerReplicationInfo,bIsABot);
			DOREP(PlayerReplicationInfo,bFeigningDeath);
			DOREP(PlayerReplicationInfo,bIsSpectator);
			DOREP(PlayerReplicationInfo,bWaitingPlayer);
			DOREP(PlayerReplicationInfo,bAdmin);
			DOREP(PlayerReplicationInfo,TalkTexture);
			DOREP(PlayerReplicationInfo,PlayerZone);
			DOREP(PlayerReplicationInfo,PlayerLocation);
			DOREP(PlayerReplicationInfo,SuicideType);
			DOREP(PlayerReplicationInfo,Rank);
			DOREP(PlayerReplicationInfo,Lead);
			DOREP(PlayerReplicationInfo,Time);
			DOREP(PlayerReplicationInfo,FPH);
		}
	}
	return Ptr;
	unguard;
}

INT* AGameReplicationInfo::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(AGameReplicationInfo::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			DOREP(GameReplicationInfo,GameName);
			DOREP(GameReplicationInfo,bTeamGame);
			DOREP(GameReplicationInfo,NumPlayers);
			DOREP(GameReplicationInfo,SumFrags);
			DOREP(GameReplicationInfo,ServerName);
			DOREP(GameReplicationInfo,ShortName);
			DOREP(GameReplicationInfo,AdminName);
			DOREP(GameReplicationInfo,AdminEmail);
			DOREP(GameReplicationInfo,XRegion);
			DOREP(GameReplicationInfo,ShowMOTD);
			DOREP(GameReplicationInfo,MOTDLine1);
			DOREP(GameReplicationInfo,MOTDLine2);
			DOREP(GameReplicationInfo,MOTDLine3);
			DOREP(GameReplicationInfo,MOTDLine4);
			DOREP(GameReplicationInfo,RemainingMinute);
			DOREP(GameReplicationInfo,bStopCountDown);
			DOREP(GameReplicationInfo,GameEndedComments);
			if( bNetInitial )
			{
				DOREP(GameReplicationInfo,RemainingTime);
				DOREP(GameReplicationInfo,ElapsedTime);
			}
		}
	}
	return Ptr;
	unguard;
}

INT* AInventory::GetOptimizedRepList( BYTE* Recent, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map )
{
	guard(AInventory::GetOptimizedRepList);
	Ptr = Super::GetOptimizedRepList(Recent,Retire,Ptr,Map);
	if( StaticClass()->ClassFlags & CLASS_NativeReplication )
	{
		if( Role==ROLE_Authority )
		{
			if( bNetOwner )
			{
				DOREP(Inventory,bIsAnArmor);
				DOREP(Inventory,Charge);
				DOREP(Inventory,bActivatable);
				DOREP(Inventory,bActive);
				DOREP(Inventory,PlayerViewOffset);
				DOREP(Inventory,PlayerViewMesh);
				DOREP(Inventory,PlayerViewScale);
			}
			DOREP(Inventory,FlashCount);
			DOREP(Inventory,bSteadyFlash3rd);
			DOREP(Inventory,ThirdPersonMesh);
			DOREP(Inventory,ThirdPersonScale);
		}
	}
	return Ptr;
	unguard;
}

/*-----------------------------------------------------------------------------
	Receiving properties.
-----------------------------------------------------------------------------*/

// The actor's state from before.
static FVector   SavedLocation;
static FRotator  SavedRotation;
static AActor*   SavedBase;
static DWORD     SavedCollision;
static FLOAT	 SavedRadius;
static FLOAT     SavedHeight;
static FPlane    SavedSimAnim;
static FVector	 SavedSimInterpolate;

UTexture* AActor::GetSkin( INT Index )
{
	if( Index < ARRAY_COUNT(MultiSkins) )
		return MultiSkins[Index];
	return NULL;
}

FLOAT AActor::GetNetPriority( AActor* Sent, FLOAT Time, FLOAT Lag )
{
	guardSlow(AActor::GetNetPriority);
	return NetPriority * Time;
	unguardSlow;
}

void AActor::PreNetReceive()
{
	guard(AActor::PreNetReceive);
	SavedLocation   = Location;
	SavedRotation   = Rotation;
	SavedBase       = Base;
	SavedCollision  = bCollideActors;
	SavedRadius		= CollisionRadius;
	SavedHeight     = CollisionHeight;
	SavedSimAnim    = SimAnim;
	if( IsA(AMover::StaticClass()) )
		SavedSimInterpolate = ((AMover*)this)->SimInterpolate;
	if( bCollideActors )
		GetLevel()->Hash->RemoveActor( this );
	unguard;
}

// Applies what was received the way the engine changes such things.
void AActor::PostNetReceive()
{
	guard(AActor::PostNetReceive);
	Exchange ( Location,        SavedLocation  );
	Exchange ( Rotation,        SavedRotation  );
	Exchange ( Base,            SavedBase      );
	ExchangeB( bCollideActors,  SavedCollision );
	Exchange ( CollisionRadius, SavedRadius    );
	Exchange ( CollisionHeight, SavedHeight    );
	if( bCollideActors )
		GetLevel()->Hash->AddActor( this );

	// Movers: the interpolation the server runs.
	if( IsA(AMover::StaticClass()) )
	{
		AMover* Mover = Cast<AMover>( this );
		if( SavedSimInterpolate != Mover->SimInterpolate )
		{
			Mover->OldPos = Mover->SimOldPos;
			Mover->OldRot.Yaw = Mover->SimOldRotYaw;
			Mover->OldRot.Pitch = Mover->SimOldRotPitch;
			Mover->OldRot.Roll = Mover->SimOldRotRoll;
			Mover->PhysAlpha = Mover->SimInterpolate.X * 0.01;
			Mover->PhysRate = Mover->SimInterpolate.Y * 0.01;
			INT KeyNums = (INT)Mover->SimInterpolate.Z;
			Mover->KeyNum = KeyNums & 255;
			Mover->PrevKeyNum = KeyNums >> 8;
			Mover->setPhysics( PHYS_MovingBrush );
			Mover->bInterpolating = 1;
		}
	}

	// The view in a demo.
	if( IsA(APlayerPawn::StaticClass()) && GetLevel()->DemoRecDriver && GetLevel()->DemoRecDriver->ServerConnection )
	{
		APlayerPawn* PlayerPawn = Cast<APlayerPawn>( this );
		PlayerPawn->ViewRotation.Pitch = PlayerPawn->DemoViewPitch;
		PlayerPawn->ViewRotation.Yaw = PlayerPawn->DemoViewYaw;
	}

	// The animation; a looping one has a negative last frame.
	if( SimAnim != SavedSimAnim )
	{
		AnimFrame = SimAnim.X * 0.0001;
		AnimRate  = SimAnim.Y * 0.0002;
		TweenRate = SimAnim.Z * 0.001;
		AnimLast  = SimAnim.W * 0.0001;
		if( AnimLast < 0 )
		{
			AnimLast *= -1;
			bAnimLoop = 1;
			if( IsA(APawn::StaticClass()) && AnimMinRate<0.5 )
				AnimMinRate = 0.5;
		}
		else bAnimLoop = 0;
	}

	// The location; other players only go a part of the way.
	if( Location!=SavedLocation )
	{
		if( IsA(APawn::StaticClass()) && (Role == ROLE_SimulatedProxy)
			&& !Velocity.IsNearlyZero() && ((Location - SavedLocation).SizeSquared() < 10000) )
		{
			FLOAT StartError = (Location - SavedLocation).SizeSquared();
			if( StartError > 1600 )
			{
				moveSmooth( 0.35f * (SavedLocation - Location) );
				if( (Location - SavedLocation).SizeSquared() > 0.75 * StartError )
					GetLevel()->FarMoveActor( this, Location + 0.5 * (SavedLocation - Location), 0, 1 );
			}
			else
				GetLevel()->FarMoveActor( this, Location + 0.15f * (SavedLocation - Location), 0, 1 );
		}
		else
			GetLevel()->FarMoveActor( this, SavedLocation, 0, 1 );
	}
	if( Rotation!=SavedRotation )
	{
		FCheckResult Hit;
		GetLevel()->MoveActor( this, FVector(0,0,0), SavedRotation, Hit, 0, 0, 0, 1 );
	}

	// Collision and base.
	if( CollisionRadius!=SavedRadius || CollisionHeight!=SavedHeight )
	{
		SetCollisionSize( SavedRadius, SavedHeight );
	}
	if( bCollideActors!=SavedCollision )
	{
		SetCollision( SavedCollision, bBlockActors, bBlockPlayers );
	}
	if( Base!=SavedBase )
	{
		eventBump( SavedBase );
		if( SavedBase )
			SavedBase->eventBump( this );
		SetBase( SavedBase );
	}
	bJustTeleported = 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	APlayerPawn.
-----------------------------------------------------------------------------*/

void APlayerPawn::SetPlayer( UPlayer* InPlayer )
{
	guard(APlayerPawn::SetPlayer);
	check(InPlayer!=NULL);

	// Let go of the actor it had.
	if( InPlayer->Actor )
	{
		InPlayer->Actor->Player = NULL;
		InPlayer->Actor = NULL;
	}
	Player = InPlayer;
	InPlayer->Actor = this;
	debugf( TEXT("Player before possession: %s"), GetName() );
	eventPossess();
	debugf( NAME_Log, TEXT("Possessed PlayerPawn: %s"), GetFullName() );
	unguard;
}

// What the game's own renderer would be asked; players see everything.
bool APlayerPawn::ClearScreen()
{
	return false;
}
bool APlayerPawn::RecomputeLighting()
{
	return false;
}
bool APlayerPawn::CanSee( const AActor* Actor )
{
	return false;
}
INT APlayerPawn::GetViewZone( INT iViewZone, const UModel* Model )
{
	return iViewZone;
}
bool APlayerPawn::IsZoneVisible( INT iZone )
{
	return true;
}
bool APlayerPawn::IsSurfVisible( const FBspNode* Node, INT iZone, const FBspSurf* Poly )
{
	return true;
}
bool APlayerPawn::IsActorVisible( const AActor* Actor )
{
	return true;
}

/*-----------------------------------------------------------------------------
	AZoneInfo.
-----------------------------------------------------------------------------*/

void AZoneInfo::PostEditChange()
{
	guard(AZoneInfo::PostEditChange);
	Super::PostEditChange();
	if( GIsEditor )
		GCache.Flush();
	unguard;
}

/*-----------------------------------------------------------------------------
	AActor.
-----------------------------------------------------------------------------*/

void AActor::Destroy()
{
	guard(AActor::Destroy);
	if( RenderInterface )
	{
		RenderInterface->RemoveFromRoot();
		RenderInterface->ConditionalDestroy();
		RenderInterface = NULL;
	}
	UObject::Destroy();
	unguard;
}

void AActor::PostLoad()
{
	guard(AActor::PostLoad);
	Super::PostLoad();
	if( GetClass()->ClassFlags & CLASS_Localized )
	{
		LoadLocalized();
		LocalizeGeneral();
		LocalizeSpecial();
	}
	if( Brush )
		Brush->SetFlags( RF_Transactional );
	if( Brush && Brush->Polys )
		Brush->Polys->SetFlags( RF_Transactional );
	unguard;
}

void AActor::ProcessEvent( UFunction* Function, void* Parms, void* Result )
{
	guardSlow(AActor::ProcessEvent);
	if( Level->bBegunPlay )
		Super::ProcessEvent( Function, Parms, Result );
	unguardSlow;
}

void AActor::PostEditChange()
{
	guard(AActor::PostEditChange);
	Super::PostEditChange();
	if( GIsEditor )
		bLightChanged = 1;
	unguard;
}

void AActor::SetCollision( UBOOL NewCollideActors, UBOOL NewBlockActors, UBOOL NewBlockPlayers )
{
	guard(AActor::SetCollision);
	if( bCollideActors && GetLevel()->Hash )
		GetLevel()->Hash->RemoveActor( this );
	bCollideActors = NewCollideActors;
	bBlockActors   = NewBlockActors;
	bBlockPlayers  = NewBlockPlayers;
	if( bCollideActors && GetLevel()->Hash )
		GetLevel()->Hash->AddActor( this );
	unguard;
}

void AActor::SetCollisionSize( FLOAT NewRadius, FLOAT NewHeight )
{
	guard(AActor::SetCollisionSize);
	if( bCollideActors && GetLevel()->Hash )
		GetLevel()->Hash->RemoveActor( this );
	CollisionRadius = NewRadius;
	CollisionHeight = NewHeight;
	if( bCollideActors && GetLevel()->Hash )
		GetLevel()->Hash->AddActor( this );
	unguard;
}

// Whether the cylinders of two actors overlap; not for brushes and the level.
UBOOL AActor::IsOverlapping( const AActor* Other ) const
{
	guardSlow(AActor::IsOverlapping);
	if( !IsBrush() && !Other->IsBrush() && Other!=Level )
	{
		return
			Square(Location.X      - Other->Location.X)
		+	Square(Location.Y      - Other->Location.Y)
		<	Square(CollisionRadius + Other->CollisionRadius)
		&&	Square(Location.Z      - Other->Location.Z)
		<	Square(CollisionHeight + Other->CollisionHeight);
	}
	else
	{
		return 0;
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Touching.
-----------------------------------------------------------------------------*/

// Lets Actor touch Other. A full list drops an actor that doesn't move, or
// for a pawn one that is none, or for a player one that isn't one. Returns
// whether they touch.
inline UBOOL TouchTo( AActor* Actor, AActor* Other )
{
	guard(TouchTo);
	check(Actor);
	check(Other);
	check(Actor!=Other);

	INT Available=-1;
	INT i;
	for( i=0; i<ARRAY_COUNT(Actor->Touching); i++ )
	{
		if( Actor->Touching[i] == NULL )
		{
			Available = i;
		}
		else if( Actor->Touching[i] == Other )
		{
			return 1;
		}
	}
	if( Available == -1 )
	{
		for( i=0; i<ARRAY_COUNT(Actor->Touching); i++ )
		{
			check(Actor->Touching[i]->IsValid());
			if( Actor->Touching[i]->Physics == PHYS_None )
			{
				Actor->EndTouch( Actor->Touching[i], 0 );
				Available = i;
			}
		}
		if( (Available == -1) && Other->IsA(APawn::StaticClass()) )
		{
			for( i=0; i<ARRAY_COUNT(Actor->Touching); i++ )
			{
				if( !Actor->Touching[i]->IsA(APawn::StaticClass()) )
				{
					Actor->EndTouch( Actor->Touching[i], 0 );
					Available = i;
					break;
				}
			}
			if( (Available == -1) && ((APawn*)Other)->bIsPlayer )
			{
				for( i=0; i<ARRAY_COUNT(Actor->Touching); i++ )
				{
					if( !Actor->Touching[i]->IsA(APawn::StaticClass()) || !((APawn*)Actor->Touching[i])->bIsPlayer )
					{
						Actor->EndTouch( Actor->Touching[i], 0 );
						Available = i;
						break;
					}
				}
			}
		}
	}
	if( Available >= 0 )
	{
		// Touching may end it at once.
		Actor->Touching[Available] = Other;
		Actor->eventTouch( Other );
		if( Actor->Touching[Available] != Other )
			return 0;
	}
	return 1;
	unguard;
}

void AActor::BeginTouch( AActor* Other )
{
	guard(AActor::BeginTouch);
	if( TouchTo( this, Other ) )
		TouchTo( Other, this );
	unguard;
}

void AActor::EndTouch( AActor* Other, UBOOL NoNotifySelf )
{
	guard(AActor::EndTouch);
	check(Other!=this);
	INT i;
	for( i=0; i<ARRAY_COUNT(Touching); i++ )
	{
		if( Touching[i] == Other )
		{
			Touching[i] = NULL;
			if( !NoNotifySelf )
				eventUnTouch( Other );
			break;
		}
	}
	for( i=0; i<ARRAY_COUNT(Other->Touching); i++ )
	{
		if( Other->Touching[i] == this )
		{
			Other->Touching[i] = NULL;
			Other->eventUnTouch( this );
			break;
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Relations.
-----------------------------------------------------------------------------*/

void AActor::Serialize( FArchive& Ar )
{
	guard(AActor::Serialize);
	Super::Serialize( Ar );
	unguard;
}

void AActor::SetOwner( AActor* NewOwner )
{
	guard(AActor::SetOwner);
	if( Owner != NULL )
		Owner->eventLostChild( this );
	Owner = NewOwner;
	if( Owner != NULL )
		Owner->eventGainedChild( this );
	unguard;
}

void AActor::SetBase( AActor* NewBase, int bNotifyActor )
{
	guard(AActor::SetBase);

	// Nothing can be based on itself.
	for( AActor* Loop=NewBase; Loop!=NULL; Loop=Loop->Base )
		if( Loop == this )
			return;
	if( NewBase != Base )
	{
		if( Base && Base!=Level )
		{
			Base->StandingCount--;
			Base->eventDetach( this );
		}
		Base = NewBase;
		if( Base && Base!=Level )
		{
			Base->StandingCount++;
			Base->eventAttach( this );
		}
		if( bNotifyActor )
			eventBaseChange();
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
