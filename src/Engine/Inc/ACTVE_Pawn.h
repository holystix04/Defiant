/*=============================================================================
	ACTVE_Pawn.h: Class functions residing in the ACTVE_Pawn class.
=============================================================================*/

	// Constructors.
	ACTVE_Pawn() {}

	// AActor interface.
	void performPhysics( FLOAT DeltaSeconds );

	// APawn interface.
	void physWalking( FLOAT deltaTime, INT Iterations );

	// Natives.
	DECLARE_FUNCTION(execPollMoveTo2)

private:
	void stepUp( FVector GravDir, FVector DesiredDir, FVector Delta, FCheckResult& Hit );
	void processHitWall( FVector HitNormal, AActor* HitActor );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
