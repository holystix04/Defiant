/*=============================================================================
	ACTVE_Weather.h: Class functions residing in the ACTVE_Weather class.
=============================================================================*/

	// Constructors.
	ACTVE_Weather() {}

	// ACTVE_Weather interface.
	class UCTVE_MultiMesh* Generate();
	FVector RandomWeatherZone();
	void CheckBlocks();
	bool BlockSheltersPlayer( INT Index );
	bool VerifyMMBlock( class UCTVE_MultiMesh* MM, INT Index );
	bool VerifyMMRadius( class UCTVE_MultiMesh* MM, INT Index );
	void InvertMMBlock( class UCTVE_MultiMesh* MM, INT Index );
	void InvertMMRadius( class UCTVE_MultiMesh* MM, INT Index );
	void VerifyMM( class UCTVE_MultiMesh* MM );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
