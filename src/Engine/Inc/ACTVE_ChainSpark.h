/*=============================================================================
	ACTVE_ChainSpark.h: Class functions residing in the ACTVE_ChainSpark class.
=============================================================================*/

	// Constructors.
	ACTVE_ChainSpark() {}

	// ACTVE_ChainSpark interface.
	FVector BezierPos( FLOAT Alpha );
	void DetermineAlter();
	void Update();
	bool DoJumps();
	void HandleJumping( FLOAT DeltaTime );
	class UCTVE_MultiMesh* Generate();

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
