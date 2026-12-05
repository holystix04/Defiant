/*=============================================================================
	AActor.h.
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

	// Constructors.
	AActor() {}
	void Destroy();

	// UObject interface.
	virtual INT* GetOptimizedRepList( BYTE* InDefault, FPropertyRetirement* Retire, INT* Ptr, UPackageMap* Map );
	void ProcessEvent( UFunction* Function, void* Parms, void* Result=NULL );
	void ProcessState( FLOAT DeltaSeconds );
	UBOOL ProcessRemoteFunction( UFunction* Function, void* Parms, FFrame* Stack );
	void ProcessDemoRecFunction( UFunction* Function, void* Parms, FFrame* Stack );
	void Serialize( FArchive& Ar );
	void InitExecution();
	void PostEditChange();
	void PostLoad();

	// AActor interface.
	class ULevel* GetLevel() const;
	class APlayerPawn* GetPlayerPawn() const;
	UBOOL IsPlayer() const;
	UBOOL IsOwnedBy( const AActor *TestOwner ) const;
	FLOAT WorldSoundRadius() const {return 25.0 * ((INT)SoundRadius+1);}
	FLOAT WorldVolumetricRadius() const {return 25.0 * ((INT)VolumeRadius+1);}
	UBOOL IsBlockedBy( const AActor* Other ) const;
	UBOOL IsInZone( const AZoneInfo* Other ) const;
	UBOOL IsBasedOn( const AActor *Other ) const;
	virtual FLOAT GetNetPriority( AActor* Sent, FLOAT Time, FLOAT Lag );
	virtual FLOAT WorldLightRadius() const {return 25.0 * ((INT)LightRadius+1);}
	virtual UBOOL Tick( FLOAT DeltaTime, enum ELevelTick TickType );
	virtual void PostEditMove() {}
	virtual void PreRaytrace() {}
	virtual void PostRaytrace() {}
	virtual void Spawned() {}
	virtual void PreNetReceive();
	virtual void PostNetReceive();
	virtual UTexture* GetSkin( INT Index );
	virtual FCoords ToLocal() const
	{
		return GMath.UnitCoords / Rotation / Location;
	}
	virtual FCoords ToWorld() const
	{
		return GMath.UnitCoords * Location * Rotation;
	}
	FLOAT LifeFraction()
	{
		return Clamp( 1.0 - LifeSpan / GetClass()->GetDefaultActor()->LifeSpan, 0.0, 1.0 );
	}
	FVector GetCylinderExtent() const {return FVector(CollisionRadius,CollisionRadius,CollisionHeight);}
	AActor* GetTopOwner();
	UBOOL IsPendingKill() {return bDeleteMe;}
	void IncrementWarnings() {NumWarnings++;}
	void IncrementLogs() {NumLogs++;}
	UBOOL ShutDown();

	// AActor collision functions.
	UPrimitive* GetPrimitive() const;
	UBOOL IsOverlapping( const AActor *Other ) const;

	// AActor general functions.
	void BeginTouch(AActor *Other);
	void EndTouch(AActor *Other, UBOOL NoNotifySelf);
	void SetOwner( AActor *Owner );
	UBOOL IsBrush()       const;
	UBOOL IsStaticBrush() const;
	UBOOL IsMovingBrush() const;
	UBOOL IsAnimating() const
	{
		return
			(AnimSequence!=NAME_None)
		&&	(AnimFrame>=0 ? AnimRate!=0.0 : TweenRate!=0.0);
	}
	void SetCollision( UBOOL NewCollideActors, UBOOL NewBlockActors, UBOOL NewBlockPlayers);
	void SetCollisionSize( FLOAT NewRadius, FLOAT NewHeight );
	void SetBase(AActor *NewBase, int bNotifyActor=1);
	FRotator GetViewRotation();

	// AActor audio.
	void CheckHearSound(APawn* Hearer, INT Id, USound* Sound, FVector Parameters, FLOAT RadiusSquared);

	// Physics functions.
	void setPhysics(BYTE NewPhysics, AActor *NewFloor = NULL);
	void FindBase();
	virtual void performPhysics(FLOAT DeltaSeconds);
	void physProjectile(FLOAT deltaTime, INT Iterations);
	void processHitWall(FVector HitNormal, AActor *HitActor);
	void processLanded(FVector HitNormal, AActor *HitActor, FLOAT remainingTime, INT Iterations);
	void physFalling(FLOAT deltaTime, INT Iterations);
	void physRolling(FLOAT deltaTime, INT Iterations);
	void physicsRotation(FLOAT deltaTime);
	int fixedTurn(int current, int desired, int deltaRate); 
	inline void TwoWallAdjust(FVector &DesiredDir, FVector &Delta, FVector &HitNormal, FVector &OldHitNormal, FLOAT HitTime)
	{
		guard(AActor::TwoWallAdjust);

		if ((OldHitNormal | HitNormal) <= 0) //90 or less corner, so use cross product for dir
		{
			FVector NewDir = (HitNormal ^ OldHitNormal);
			NewDir = NewDir.SafeNormal();
			Delta = (Delta | NewDir) * (1.0 - HitTime) * NewDir;
			if ((DesiredDir | Delta) < 0)
				Delta = -1 * Delta;
		}
		else //adjust to new wall
		{
			Delta = (Delta - HitNormal * (Delta | HitNormal)) * (1.0 - HitTime); 
			if ((Delta | DesiredDir) <= 0)
				Delta = FVector(0,0,0);
		}
		unguard;
	}
	void physPathing(FLOAT DeltaTime);
	void physMovingBrush(FLOAT DeltaTime);
	void physTrailer(FLOAT DeltaTime);
	void CTVE_physPathing(FLOAT DeltaTime);

	// The Collective's effect physics (CTVEUnPhysic.cpp).
	void physNewtonian(FLOAT deltaTime);
	void physExhaustJet(FLOAT deltaTime);
	void physPlasmaThrower(FLOAT deltaTime);
	void physDisintigrationPhaser(FLOAT deltaTime);
	void physFire_Gas(FLOAT deltaTime);
	void physPlasmaJet(FLOAT deltaTime);
	void physEXP_Ring(FLOAT deltaTime);
	void physEXP_Smoke(FLOAT deltaTime);
	void physEXP_Column(FLOAT deltaTime);
	void physEXP_Cinder(FLOAT deltaTime);
	void physEXP_Particle(FLOAT deltaTime);
	void physEXP_Core(FLOAT deltaTime);
	void physEXP_Trail(FLOAT deltaTime);
	void physDisintigration(FLOAT deltaTime);
	void physEMPulseRifleQuad(FLOAT deltaTime);
	void physEMPulseRifle(FLOAT deltaTime);
	void physSwarmObject(FLOAT deltaTime);
	void physSmoke(FLOAT deltaTime);
	void physLava(FLOAT deltaTime);
	void physParticle(FLOAT deltaTime);
	void physFishInTank(FLOAT deltaTime);
	void physGasCloudM4(FLOAT deltaTime);
	void physBeamFadeTailCatchup(FLOAT deltaTime);
	void physBeamFadeTailStationary(FLOAT deltaTime);
	void physWaterRing(FLOAT deltaTime);
	void physHotSpark(FLOAT deltaTime);
	void physSteamJet(FLOAT deltaTime);
	void physSpiralJet(FLOAT deltaTime);
	void physCTVE_Sparks(FLOAT deltaTime);
	void physFanParticle(FLOAT deltaTime);
	void physSpark(FLOAT deltaTime);
	void physPipePath(FLOAT deltaTime);
	void physBubble(FLOAT deltaTime);
	void physWeather(FLOAT deltaTime);
	void physRotatingPitch(FLOAT deltaTime);
	void physRotatingYaw(FLOAT deltaTime);
	int moveSmooth(FVector Delta);

	// AI functions.
	void CheckNoiseHearing(FLOAT Loudness);
	int TestCanSeeMe(APlayerPawn *Viewer);

	// The Collective's additions.
	void C3DGetActorAnimState();
	const TCHAR* StripExtension( const TCHAR* Filename );
	void LocalizeSpecial();
	void LocalizeGeneral();
	FLOAT InterpolateToAngle( FLOAT Current, FLOAT Desired, FLOAT Rate );

	// Natives.
	DECLARE_FUNCTION(execPollSleep)
	DECLARE_FUNCTION(execPollFinishAnim)
	DECLARE_FUNCTION(execPollFinishInterpolation)
	DECLARE_FUNCTION(execPollC3DFinishAnim)

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
