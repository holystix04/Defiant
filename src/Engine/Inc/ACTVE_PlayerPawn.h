/*=============================================================================
	ACTVE_PlayerPawn.h: Class functions residing in the ACTVE_PlayerPawn class.
=============================================================================*/

	// Constructors.
	ACTVE_PlayerPawn() {}

	// AActor interface.
	void performPhysics( FLOAT DeltaSeconds );
	void physFalling( FLOAT deltaTime, INT Iterations );

	// APawn interface.
	void physicsRotation( FLOAT deltaTime, FVector OldVelocity );
	void physWalking( FLOAT deltaTime, INT Iterations );
	void physSwimming( FLOAT deltaTime, INT Iterations );

	// ACTVE_PlayerPawn interface.
	void physClambering( FLOAT deltaTime, INT Iterations );
	void physClimbing( FLOAT deltaTime, INT Iterations );
	void physHanging( FLOAT deltaTime, INT Iterations );
	FVector GetChestLocation( FVector Offset );

private:
	FLOAT GetNodeHighPoint( INT iNode );
	void GetNodeXOffsets( FCheckResult& Hit, FLOAT& MinX, FLOAT& MaxX );
	void GetSurfaceInfo( FCheckResult& Hit, INT& iNode, INT& iSurf, enum ESurfaceHitType& HitType );
	bool ClipNodeToBox( INT iNode, FCoords& Coords, FVector& Location, FLOAT X, FLOAT Y, FLOAT Z );
	void TestHitIntegrity( FCheckResult& Hit, FVector& Dir, FLOAT Radius, FLOAT Height );
	FLOAT TestStepUp( FCheckResult& Hit, FLOAT Radius, FLOAT Height, FVector Start, FVector Dir, FVector Delta );
	bool TestForStrongLedgeFooting( FVector Location, FVector Dir );
	bool TestForHandHold( FVector Location, FVector Dir );
	bool TestForLedge( FCheckResult& Hit, FVector Dir, FLOAT& Height );
	void calcVelocity( FVector AccelDir, FLOAT deltaTime, FLOAT maxSpeed, FLOAT friction, INT bFluid, INT bBrake, INT bBuoyant );
	bool CheckClimbing( FCheckResult& Hit, FVector Dir, bool b1, bool b2, bool b3, bool b4 );
	bool TestForHangLedge( FVector Dir, FVector& Location );
	void processLanded( FVector HitNormal, AActor* HitActor, FLOAT remainingTime, INT Iterations );
	void startSwimming( FVector OldVelocity, FLOAT timeTick, FLOAT remainingTime, INT Iterations );
	void findWaterLine( FVector Start, FVector& End );
	bool Swim( FVector& Delta, FCheckResult& Hit );
	INT AdjustToWaterSurface( FVector Start, FVector End, FLOAT Height );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
