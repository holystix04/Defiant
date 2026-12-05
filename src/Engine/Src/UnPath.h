/*=============================================================================
	UnPath.h: the path network's builder.
=============================================================================*/

/*-----------------------------------------------------------------------------
	Constants.
-----------------------------------------------------------------------------*/

#define MAXREACHSPECS 3000 // at most, in a level

/*-----------------------------------------------------------------------------
	FPathBuilder.
-----------------------------------------------------------------------------*/

//
// Builds the reach specs that link a level's navigation points.
//
class ENGINE_API FPathBuilder
{
public:
	int removePaths( ULevel* ownerLevel );
	int showPaths( ULevel* ownerLevel );
	int hidePaths( ULevel* ownerLevel );
	void undefinePaths( ULevel* ownerLevel );
	void definePaths( ULevel* ownerLevel );

private:
	struct FPathMarker*	pathMarkers;
	ULevel*				Level;
	APawn*				Scout;
	INT					numMarkers;

	int Prune( AActor* Node );
	int specFor( AActor* Start, AActor* End );
	int insertReachSpec( int* SpecArray, FReachSpec& Spec );
	void addVisNoReach( AActor* start );
	void addReachSpecs( AActor* start );
	void getScout();
	int findScoutStart( FVector start );
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
