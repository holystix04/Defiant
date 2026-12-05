/*=============================================================================
	ACTVE_Spline.h: Class functions residing in the ACTVE_Spline class.
=============================================================================*/

	// Constructors.
	ACTVE_Spline() {}

	// ACTVE_Spline interface.
	FVector HermiteInterpolation( FLOAT Alpha, FVector& P0, FVector& P1, FVector& T0, FVector& T1 );
	FVector ComputeHermiteTangent( FVector& P0, FVector& P1, FVector& P2 );
	FLOAT ComputeLength();
	FRotator ComputeRotation( FLOAT Alpha, FVector& Direction );
	void Draw( class UViewport* Viewport, struct FSceneNode* Frame );
	void EditorUpdate( class UViewport* Viewport, struct FSceneNode* Frame );
	void Compute( class UViewport* Viewport, struct FSceneNode* Frame );
	bool GetData( FLOAT Distance, ACTVE_Spline** Spline, FLOAT& Alpha, FVector& Location, FRotator& Rotation );
	void InterpolateViewport( class UViewport* Viewport, struct FSceneNode* Frame );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
