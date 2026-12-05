/*=============================================================================
	UnRoute.cpp: Finding routes along the path network.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	FSortedPathList.
-----------------------------------------------------------------------------*/

#define MAXSORTED 32

//
// The navigation points near some place, nearest first.
//
class FSortedPathList
{
public:
	AActor*	Path[MAXSORTED];
	INT		Dist[MAXSORTED];
	INT		numPoints;
	INT		checkPos;

	void addPath( AActor* node, INT dist );
	void removePath( int p );
	int findEndPoint( APawn* Searcher, INT& startanchor );
	int checkAnchorPath( APawn* Searcher, FVector Dest );
	void expandAnchor( APawn* Searcher );
	void findAltEndPoint( APawn* Searcher, AActor*& bestPath );
	void FindVisiblePaths( APawn* Searcher, FVector Dest, FSortedPathList* DestPoints, INT bClearPaths, INT& startanchor, INT& endanchor );
};

/*-----------------------------------------------------------------------------
	Clearing.
-----------------------------------------------------------------------------*/

// Forgets what the last search left on a navigation point.
void APawn::clearPath( ANavigationPoint* node )
{
	node->visitedWeight = 10000000;
	node->nextOrdered   = NULL;
	node->prevOrdered   = NULL;
	node->bEndPoint     = 0;
	if( node->bSpecialCost )
		node->cost = node->eventSpecialCost(this);
	else
		node->cost = node->ExtraCost;
}

void APawn::clearPaths()
{
	guard(APawn::clearPaths);
	ANavigationPoint* Nav = GetLevel()->GetLevelInfo()->NavigationPointList;
	while( Nav )
	{
		clearPath( Nav );
		Nav = Nav->nextNavigationPoint;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	FSortedPathList implementation.
-----------------------------------------------------------------------------*/

// Collects the navigation points near the searcher and (unless there is an
// end anchor) near the destination. A searcher that stands on the navigation
// point it was going to has that as its start anchor.
void FSortedPathList::FindVisiblePaths( APawn* Searcher, FVector Dest, FSortedPathList* DestPoints, INT bClearPaths, INT& startanchor, INT& endanchor )
{
	guard(FSortedPathList::FindVisiblePaths);

	if
	(	Searcher->MoveTarget
	&&	Searcher->MoveTarget->IsA(ANavigationPoint::StaticClass())
	&&	(Abs(Searcher->MoveTarget->Location.Z - Searcher->Location.Z) < 50) )
	{
		FVector TargDir = Searcher->MoveTarget->Location - Searcher->Location;
		TargDir.Z = 0;
		FLOAT MaxDist = Searcher->CollisionRadius * Searcher->CollisionRadius;
		if( Searcher->MoveTarget->IsA(AInventorySpot::StaticClass()) )
			MaxDist *= 2;
		if( (TargDir | TargDir) < MaxDist )
		{
			startanchor = 1;
			Path[0] = Searcher->MoveTarget;
			Dist[0] = 0;
			numPoints = 1;
		}
	}

	FCheckResult Hit(1.f);
	ANavigationPoint* Nav = Searcher->GetLevel()->GetLevelInfo()->NavigationPointList;
	int dist;
	while( Nav )
	{
		if( bClearPaths )
			Searcher->clearPath( Nav );
		if( !startanchor )
		{
			dist = (INT)((Searcher->Location - Nav->Location).SizeSquared());
			if( dist < 640000 )
				addPath( Nav, dist );
		}
		if( !endanchor )
		{
			dist = (INT)((Dest - Nav->Location).SizeSquared());
			if( dist < 640000 )
				DestPoints->addPath( Nav, dist );
		}
		Nav = Nav->nextNavigationPoint;
	}
	unguard;
}

// Drops points from the front until the first one can be reached. It becomes
// the start anchor if the searcher is already there, an end point otherwise.
int FSortedPathList::findEndPoint( APawn* Searcher, INT& startanchor )
{
	guard(FSortedPathList::findEndPoint);
	FVector ViewPoint = Searcher->Location;
	ViewPoint.Z += Searcher->BaseEyeHeight;
	ULevel* MyLevel = Searcher->GetLevel();
	FCheckResult Hit(1.f);
	while( numPoints > 0 )
	{
		MyLevel->SingleLineCheck( Hit, Searcher, Path[0]->Location, ViewPoint, TRACE_VisBlocking );
		if( Hit.Time == 1.0 && Searcher->pointReachable(Path[0]->Location, 1) )
		{
			Dist[0] = (INT)(appSqrt(Dist[0]));
			if
			(	(Dist[0] < ::Max(48, (INT)(Searcher->CollisionRadius)))
			&&	(Abs(Path[0]->Location.Z - Searcher->Location.Z) < 50) )
			{
				startanchor = 1;
			}
			else
			{
				((ANavigationPoint*)Path[0])->bEndPoint = 1;
				((ANavigationPoint*)Path[0])->bestPathWeight = Dist[0];
			}
			return 1;
		}
		else removePath(0);
	}
	return 0;
	unguard;
}

// Whether the destination can be reached directly from the anchor. Leaves
// the searcher at the anchor if it can't.
int FSortedPathList::checkAnchorPath( APawn* Searcher, FVector Dest )
{
	guard(FSortedPathList::checkAnchorPath);
	ULevel* MyLevel = Searcher->GetLevel();
	FCheckResult Hit(1.f);
	FVector RealLocation = Searcher->Location;
	if( (Dest - Path[0]->Location).SizeSquared() < 640000 )
	{
		MyLevel->SingleLineCheck( Hit, Searcher, Dest, Path[0]->Location, TRACE_VisBlocking );
		if( Hit.Time == 1.0 && MyLevel->FarMoveActor(Searcher, Path[0]->Location, 1) )
		{
			if( Searcher->pointReachable(Dest) )
				return 1;
			MyLevel->FarMoveActor( Searcher, RealLocation, 1, 1 );
		}
	}
	numPoints = 1;
	return 0;
	unguard;
}

// Makes the points the anchor leads to end points.
void FSortedPathList::expandAnchor( APawn* Searcher )
{
	guard(FSortedPathList::expandAnchor);
	ULevel* MyLevel = Searcher->GetLevel();
	ANavigationPoint* anchor = (ANavigationPoint*)Path[0];
	anchor->cost = 1000000; // So that no path goes through it.
	INT j = 0;
	FReachSpec* spec;
	FCheckResult Hit;
	INT moveFlags = Searcher->calcMoveFlags();
	INT iRadius = (INT)(Searcher->CollisionRadius);
	INT iHeight = (INT)(Searcher->CollisionHeight);
	while( j<16 )
	{
		if( anchor->Paths[j] == -1 )
			j = 16;
		else
		{
			spec = &MyLevel->ReachSpecs(anchor->Paths[j]);
			if( spec->supports(iRadius, iHeight, moveFlags) )
			{
				MyLevel->SingleLineCheck( Hit, Searcher, spec->End->Location, spec->Start->Location, TRACE_VisBlocking );
				if
				(	!Hit.Actor
				||	!Hit.Actor->IsA(AMover::StaticClass())
				||	(Searcher->bCanOpenDoors && (Searcher->bIsPlayer || !((AMover*)Hit.Actor)->bPlayerOnly)) )
				{
					((ANavigationPoint*)spec->End)->bEndPoint = 1;
					((ANavigationPoint*)spec->End)->bestPathWeight = spec->distance;
				}
			}
			j++;
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	APawn path finding.
-----------------------------------------------------------------------------*/

// Whether some path, kept or pruned, goes from the anchor to Dest.
int APawn::CanMoveTo( AActor* Anchor, AActor* Dest )
{
	guard(APawn::CanMoveTo);
	ULevel* MyLevel = GetLevel();
	ANavigationPoint* Start = (ANavigationPoint*)Anchor;
	INT j = 0;
	FReachSpec* spec;
	FCheckResult Hit;
	while( j<16 )
	{
		if( Start->Paths[j] == -1 )
			j = 16;
		else
		{
			spec = &MyLevel->ReachSpecs(Start->Paths[j]);
			if( spec->End==Dest && spec->supports((INT)(CollisionRadius), (INT)(CollisionHeight), calcMoveFlags()) )
			{
				MyLevel->SingleLineCheck( Hit, this, Dest->Location, Start->Location, TRACE_VisBlocking );
				if
				(	!Hit.Actor
				||	!Hit.Actor->IsA(AMover::StaticClass())
				||	(bCanOpenDoors && (bIsPlayer || !((AMover*)Hit.Actor)->bPlayerOnly)) )
					return 1;
			}
			j++;
		}
	}
	j = 0;
	while( j<16 )
	{
		if( Start->PrunedPaths[j] == -1 )
			j = 16;
		else
		{
			spec = &MyLevel->ReachSpecs(Start->PrunedPaths[j]);
			if( spec->End==Dest && spec->supports((INT)(CollisionRadius), (INT)(CollisionHeight), calcMoveFlags()) )
			{
				MyLevel->SingleLineCheck( Hit, this, Dest->Location, Start->Location, TRACE_VisBlocking );
				if
				(	!Hit.Actor
				||	!Hit.Actor->IsA(AMover::StaticClass())
				||	(bCanOpenDoors && (bIsPlayer || !((AMover*)Hit.Actor)->bPlayerOnly)) )
					return 1;
			}
			j++;
		}
	}
	return 0;
	unguard;
}

// Picks another reachable point to start at if it's hardly a detour, or if
// the best path starts out in the opposite direction.
void FSortedPathList::findAltEndPoint( APawn* Searcher, AActor*& bestPath )
{
	guard(FSortedPathList::findAltEndPoint);
	int bestDist = ((ANavigationPoint*)Path[0])->visitedWeight + Dist[0];
	FSortedPathList AltEndPoints;
	AltEndPoints.numPoints = 0;
	int j;
	for( j=1; j<numPoints; j++ )
	{
		int newDist = (INT)(appSqrt(Dist[j]));
		newDist += ((ANavigationPoint*)Path[j])->visitedWeight;
		if
		(	(newDist < bestDist)
		&&	(Abs(Path[j]->Location.Z - Searcher->Location.Z) < 120)
		&&	(	((Path[j]->Location - Searcher->Location) | (bestPath->Location - Searcher->Location)) < 0
			||	newDist < ::Max((INT)(0.85 * bestDist), bestDist - 150)) )
			AltEndPoints.addPath( Path[j], newDist );
	}
	FVector ViewPoint = Searcher->Location;
	ViewPoint.Z += Searcher->BaseEyeHeight;
	ULevel* MyLevel = Searcher->GetLevel();
	FCheckResult Hit(1.f);
	for( j=0; j<AltEndPoints.numPoints; j++ )
	{
		MyLevel->SingleLineCheck( Hit, Searcher, AltEndPoints.Path[j]->Location, ViewPoint, TRACE_VisBlocking );
		if( Hit.Time == 1.0 && Searcher->pointReachable(AltEndPoints.Path[j]->Location, 1) )
		{
			bestPath = AltEndPoints.Path[j];
			return;
		}
	}
	unguard;
}

// Where to go first to get to an actor.
int APawn::findPathToward( AActor* goal, INT bSinglePath, AActor*& bestPath, INT bClearPaths )
{
	guard(APawn::findPathToward);
	bestPath = NULL;
	if( !goal )
		return 0;
	if( !GetLevel()->GetLevelInfo()->NavigationPointList || !GetLevel()->ReachSpecs.Num() )
		return 0;

	// Head for where a falling pawn will land.
	if( Physics!=PHYS_Flying && goal->IsA(APawn::StaticClass()) && goal->Physics==PHYS_Falling )
	{
		FVector Dest = goal->Location;
		((APawn*)goal)->jumpLanding( goal->Velocity, Dest );
		return findPathTo( Dest, bSinglePath, bestPath, bClearPaths );
	}

	FVector RealLocation = Location;
	FSortedPathList EndPoints;
	FSortedPathList DestPoints;
	EndPoints.numPoints = 0;
	DestPoints.numPoints = 0;
	INT startanchor = 0;
	INT endanchor = 0;
	if( goal->IsA(ANavigationPoint::StaticClass()) )
	{
		endanchor = 1;
		DestPoints.Path[0] = goal;
		DestPoints.Dist[0] = 0;
		DestPoints.numPoints = 1;
	}

	EndPoints.FindVisiblePaths( this, goal->Location, &DestPoints, bClearPaths, startanchor, endanchor );
	if( (EndPoints.numPoints == 0) || (DestPoints.numPoints == 0) )
		return 0;
	if( !startanchor && !EndPoints.findEndPoint(this, startanchor) )
	{
		GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
		return 0;
	}
	if( startanchor )
	{
		if( (goal->IsA(ANavigationPoint::StaticClass()) && CanMoveTo(EndPoints.Path[0], goal)) || EndPoints.checkAnchorPath(this, goal->Location) )
		{
			if( goal->IsA(ANavigationPoint::StaticClass()) )
				bestPath = goal;
			else
				bestPath = EndPoints.Path[0];
			GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
			return 1;
		}
		else EndPoints.expandAnchor( this );
	}

	// Find an end anchor the goal can be reached from.
	if( !endanchor )
	{
		FCheckResult Hit(1.f);
		INT j = 0;
		while( j<DestPoints.numPoints )
		{
			GetLevel()->SingleLineCheck( Hit, this, goal->Location, DestPoints.Path[j]->Location, TRACE_VisBlocking );
			if( Hit.Time == 1.0 && GetLevel()->FarMoveActor(this, DestPoints.Path[j]->Location, 1) )
			{
				if( actorReachable(goal, 1) )
				{
					endanchor = 1;
					DestPoints.Path[0] = DestPoints.Path[j];
					DestPoints.Dist[0] = (INT)(appSqrt(DestPoints.Dist[j]));
					j = DestPoints.numPoints;
				}
			}
			j++;
		}
	}
	if( !endanchor && bHunting )
		endanchor = 1;

	if( endanchor )
	{
		AActor* newPath = NULL;
		int moveFlags = calcMoveFlags();
		((ANavigationPoint*)DestPoints.Path[0])->visitedWeight = DestPoints.Dist[0];
		if( breadthPathFrom(DestPoints.Path[0], newPath, bSinglePath, moveFlags) )
		{
			bestPath = newPath;
			GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
			if( !startanchor && !bSinglePath )
				EndPoints.findAltEndPoint( this, bestPath );
			SetRouteCache( (ANavigationPoint*)bestPath );
			return 1;
		}
	}
	GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
	return 0;
	unguard;
}

// The inventory item most worth getting, weighing how much the bot wants it
// against how far it is. Returns its weight and where to go first.
FLOAT APawn::findPathTowardBestInventory( AActor*& bestPath, INT bClearPaths, FLOAT MinWeight, INT bPredictRespawns )
{
	guard(APawn::findPathTowardBestInventory);
	bestPath = NULL;
	if( !GetLevel()->GetLevelInfo()->NavigationPointList || !GetLevel()->ReachSpecs.Num() )
		return 0;

	FVector RealLocation = Location;
	FSortedPathList EndPoints;
	FSortedPathList DestPoints;
	EndPoints.numPoints = 0;
	DestPoints.numPoints = 0;
	INT startanchor = 0;
	INT endanchor = 1;
	EndPoints.FindVisiblePaths( this, FVector(0,0,0), &DestPoints, bClearPaths, startanchor, endanchor );
	if( EndPoints.numPoints == 0 )
		return 0;
	if( !startanchor && !EndPoints.findEndPoint(this, startanchor) )
	{
		GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
		return 0;
	}

	// Get onto the network first.
	if( !startanchor )
	{
		bestPath = EndPoints.Path[0];
		GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
		return 0.00005f;
	}
	EndPoints.expandAnchor( this );

	AActor* newPath = NULL;
	int moveFlags = calcMoveFlags();
	((ANavigationPoint*)EndPoints.Path[0])->visitedWeight = ::Max(10, EndPoints.Dist[0]);
	FLOAT bestInventoryWeight = breadthPathToInventory( EndPoints.Path[0], newPath, moveFlags, MinWeight, bPredictRespawns );
	if( bestInventoryWeight > MinWeight )
	{
		bestPath = newPath;
		SetRouteCache( (ANavigationPoint*)bestPath );
		GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
		return bestInventoryWeight;
	}
	GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
	return 0;
	unguard;
}

// Where to go first to get to a place.
int APawn::findPathTo( FVector Dest, INT bSinglePath, AActor*& bestPath, INT bClearPaths )
{
	guard(APawn::findPathTo);
	bestPath = NULL;
	if( !GetLevel()->GetLevelInfo()->NavigationPointList || !GetLevel()->ReachSpecs.Num() )
		return 0;

	FVector RealLocation = Location;
	FSortedPathList EndPoints;
	FSortedPathList DestPoints;
	EndPoints.numPoints = 0;
	DestPoints.numPoints = 0;
	INT startanchor = 0;
	INT endanchor = 0;
	EndPoints.FindVisiblePaths( this, Dest, &DestPoints, bClearPaths, startanchor, endanchor );
	if( (EndPoints.numPoints == 0) || (DestPoints.numPoints == 0) )
		return 0;
	if( !startanchor && !EndPoints.findEndPoint(this, startanchor) )
	{
		GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
		return 0;
	}
	if( startanchor )
	{
		if( EndPoints.checkAnchorPath(this, Dest) )
		{
			bestPath = EndPoints.Path[0];
			GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
			return 1;
		}
		else EndPoints.expandAnchor( this );
	}

	// Find an end anchor the destination can be reached from.
	if( !endanchor )
	{
		FCheckResult Hit(1.f);
		INT j = 0;
		while( j<DestPoints.numPoints )
		{
			GetLevel()->SingleLineCheck( Hit, this, Dest, DestPoints.Path[j]->Location, TRACE_VisBlocking );
			if
			(	Hit.Time == 1.0
			&&	GetLevel()->FarMoveActor(this, DestPoints.Path[j]->Location, 1)
			&&	pointReachable(Dest, 1) )
			{
				endanchor = 1;
				DestPoints.Path[0] = DestPoints.Path[j];
				DestPoints.Dist[0] = (INT)(appSqrt(DestPoints.Dist[j]));
				j = DestPoints.numPoints;
			}
			j++;
		}
	}

	if( endanchor )
	{
		AActor* newPath = NULL;
		int moveFlags = calcMoveFlags();
		((ANavigationPoint*)DestPoints.Path[0])->visitedWeight = DestPoints.Dist[0];
		if( breadthPathFrom(DestPoints.Path[0], newPath, bSinglePath, moveFlags) )
		{
			bestPath = newPath;
			GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
			if( !startanchor && !bSinglePath )
				EndPoints.findAltEndPoint( this, bestPath );
			SetRouteCache( (ANavigationPoint*)bestPath );
			return 1;
		}
	}
	GetLevel()->FarMoveActor( this, RealLocation, 1, 1 );
	return 0;
	unguard;
}

// A random navigation point that can be reached from here.
int APawn::findRandomDest( AActor*& bestPath )
{
	guard(APawn::findRandomDest);
	int result = 0;
	ULevel* MyLevel = GetLevel();
	if( !MyLevel->GetLevelInfo()->NavigationPointList || !GetLevel()->ReachSpecs.Num() )
		return 0;
	FSortedPathList EndPoints;
	EndPoints.numPoints = 0;
	FCheckResult Hit(1.f);
	FVector ViewPoint = Location;
	ViewPoint.Z += BaseEyeHeight;

	// Start from the nearest few.
	AActor* Actor = GetLevel()->GetLevelInfo()->NavigationPointList;
	while( Actor )
	{
		if( (Location - Actor->Location).SizeSquared() < 250000 )
		{
			MyLevel->SingleLineCheck( Hit, this, Actor->Location, ViewPoint, TRACE_VisBlocking );
			if( Hit.Time == 1.0 )
			{
				FVector dir = Actor->Location - Location;
				INT dist = (INT)(dir.Size());
				EndPoints.addPath( Actor, dist );
				if( EndPoints.numPoints == 4 )
					break;
			}
		}
		Actor = ((ANavigationPoint*)Actor)->nextNavigationPoint;
	}

	// Mark all that can be reached from those.
	int numReached = 0;
	int moveFlags = calcMoveFlags();
	for( INT i=0; i<EndPoints.numPoints; i++ )
	{
		if( !((ANavigationPoint*)EndPoints.Path[i])->bEndPoint )
			if( actorReachable(EndPoints.Path[i], 1) )
				numReached = numReached + TraverseFrom( EndPoints.Path[i], moveFlags );
	}
	if( numReached == 0 )
		return 0;

	// Pick one of them.
	Actor = GetLevel()->GetLevelInfo()->NavigationPointList;
	bestPath = NULL;
	while( Actor )
	{
		if( ((ANavigationPoint*)Actor)->bEndPoint )
		{
			result = 1;
			bestPath = Actor;
			if( appFrand() * (FLOAT)numReached <= 1.0 )
				break;
			numReached -= 1;
		}
		Actor = ((ANavigationPoint*)Actor)->nextNavigationPoint;
	}
	return result;
	unguard;
}

// Marks all navigation points that can be reached from this one, and returns
// how many weren't marked yet.
int APawn::TraverseFrom( AActor* start, int moveFlags )
{
	guard(APawn::TraverseFrom);
	int numMarked = 1; // This one.
	ANavigationPoint* node = (ANavigationPoint*)start;
	int iRadius = (INT)(CollisionRadius);
	int iHeight = (INT)(CollisionHeight);
	node->bEndPoint = 1;
	FReachSpec* spec;
	ULevel* MyLevel = GetLevel();
	int i = 0;
	while( i<16 )
	{
		if( node->Paths[i] == -1 )
			i = 16;
		else
		{
			spec = &MyLevel->ReachSpecs(node->Paths[i]);
			ANavigationPoint* nextNode = spec->End->IsA(ANavigationPoint::StaticClass()) ? (ANavigationPoint*)spec->End : NULL;
			if( nextNode && !nextNode->bEndPoint && (!nextNode->bPlayerOnly || bIsPlayer) )
				if( spec->supports(iRadius, iHeight, moveFlags) )
					numMarked = numMarked + TraverseFrom( nextNode, moveFlags );
			i++;
		}
	}
	return numMarked;
	unguard;
}

// Searches the network backwards from start, nearest first, until it comes
// to an end point.
int APawn::breadthPathFrom( AActor* start, AActor*& bestPath, int bSinglePath, int moveFlags )
{
	guard(APawn::breadthPathFrom);
	ANavigationPoint* currentnode = (ANavigationPoint*)start;
	ANavigationPoint* nextnode;
	ANavigationPoint* BinTree = currentnode; // About the middle of the list.
	int iRadius = (INT)(CollisionRadius);
	int iHeight = (INT)(CollisionHeight);
	int p = 0;
	int n = 0;
	int realSplit = 1;
	FReachSpec* spec;
	while( currentnode )
	{
		if( currentnode->bEndPoint )
		{
			((ANavigationPoint*)start)->previousPath = NULL;
			bestPath = currentnode;
			return 1;
		}
		if( (!currentnode->bPlayerOnly || bIsPlayer) || (currentnode == start) )
		{
			int i = 0;
			while( i<16 )
			{
				if( currentnode->upstreamPaths[i] == -1 )
					i = 16;
				else
				{
					spec = &GetLevel()->ReachSpecs(currentnode->upstreamPaths[i]);
					if( spec->supports(iRadius, iHeight, moveFlags) )
					{
						ANavigationPoint* startnode = (ANavigationPoint*)spec->Start;
						int nextweight = spec->distance + startnode->cost;
						int newVisit = nextweight + currentnode->visitedWeight + startnode->bEndPoint * startnode->bestPathWeight;
						if( startnode->visitedWeight > newVisit )
						{
							// Take it out of the list.
							if( startnode->prevOrdered )
							{
								startnode->prevOrdered->nextOrdered = startnode->nextOrdered;
								if( startnode->nextOrdered )
									startnode->nextOrdered->prevOrdered = startnode->prevOrdered;
								if( BinTree == startnode )
								{
									if( startnode->prevOrdered->visitedWeight > newVisit )
										BinTree = startnode->prevOrdered;
								}
								else if( (startnode->visitedWeight > BinTree->visitedWeight) && (newVisit < BinTree->visitedWeight) )
									realSplit--;
							}
							else if( newVisit > BinTree->visitedWeight )
								realSplit++;
							else
								realSplit--;
							startnode->previousPath = currentnode;
							startnode->visitedWeight = newVisit;

							// Put it back where it belongs.
							if( BinTree->visitedWeight < startnode->visitedWeight )
								nextnode = BinTree;
							else
								nextnode = currentnode;
							int numList = 0;
							while( nextnode->nextOrdered && (nextnode->nextOrdered->visitedWeight < startnode->visitedWeight) )
							{
								numList++;
								if( numList > 500 )
								{
									debugf( TEXT("Breadth path list overflow from %s"), start->GetName() );
									return 0;
								}
								nextnode = nextnode->nextOrdered;
							}
							if( nextnode->nextOrdered != startnode )
							{
								if( nextnode->nextOrdered )
									nextnode->nextOrdered->prevOrdered = startnode;
								startnode->nextOrdered = nextnode->nextOrdered;
								nextnode->nextOrdered = startnode;
								startnode->prevOrdered = nextnode;
							}
						}
					}
					i++;
				}
			}
			realSplit++;
			int move = (INT)(0.5 * realSplit);
			while( p < move )
			{
				p++;
				if( BinTree->nextOrdered )
					BinTree = BinTree->nextOrdered;
			}
		}
		n++;
		if( bSinglePath && (n > 4) )
			return 0;
		if( n > 1000 )
		{
			debugf( NAME_DevPath, TEXT("1000 navigation nodes searched from %s!"), start->GetName() );
			return 0;
		}
		currentnode = currentnode->nextOrdered;
	}
	return 0;
	unguard;
}

// Inserts a point, keeping the list sorted by distance.
inline void FSortedPathList::addPath( AActor* node, INT dist )
{
	guard(FSortedPathList::addPath);
	int n = 0;
	if( numPoints > 8 )
	{
		if( dist > Dist[numPoints/2] )
		{
			n = numPoints/2;
			if( (numPoints > 16) && (dist > Dist[n + numPoints/4]) )
				n += numPoints/4;
		}
		else if( (numPoints > 16) && (dist > Dist[numPoints/4]) )
			n = numPoints/4;
	}
	while( (n < numPoints) && (dist > Dist[n]) )
		n++;
	if( n < MAXSORTED )
	{
		AActor* nextPath = Path[n];
		FLOAT nextDist = Dist[n];
		Path[n] = node;
		Dist[n] = dist;
		if( numPoints < MAXSORTED )
			numPoints++;
		n++;
		while( n < numPoints )
		{
			AActor* afterPath = Path[n];
			FLOAT afterDist = Dist[n];
			Path[n] = nextPath;
			Dist[n] = (INT)(nextDist);
			nextPath = afterPath;
			nextDist = afterDist;
			n++;
		}
	}
	unguard;
}

inline void FSortedPathList::removePath( int p )
{
	guard(FSortedPathList::removePath);
	for( int n=p; n<numPoints-1; n++ )
	{
		Path[n] = Path[n+1];
		Dist[n] = Dist[n+1];
	}
	numPoints--;
	unguard;
}

// Searches the network from start, nearest first, for the most wanted
// inventory item for its distance.
FLOAT APawn::breadthPathToInventory( AActor* start, AActor*& bestPath, int moveFlags, FLOAT bestInventoryWeight, INT bPredictRespawns )
{
	guard(APawn::breadthPathToInventory);
	ANavigationPoint* currentnode = (ANavigationPoint*)start;
	ANavigationPoint* nextnode;
	ANavigationPoint* BinTree = currentnode; // About the middle of the list.
	ANavigationPoint* BestDest = NULL;
	int iRadius = (INT)(CollisionRadius);
	int iHeight = (INT)(CollisionHeight);
	int p = 0;
	int n = 0;
	int realSplit = 1;
	FReachSpec* spec;
	while( currentnode )
	{
		if( currentnode->bEndPoint )
		{
			currentnode->startPath = currentnode;
			currentnode->previousPath = NULL;
		}
		if( currentnode->IsA(AInventorySpot::StaticClass()) )
		{
			AInventory* item = ((AInventorySpot*)currentnode)->markedItem;
			if
			(	item
			&&	(item->IsProbing(NAME_Touch) || (bPredictRespawns && (item->LatentFloat < 5.0)))
			&&	(item->MaxDesireability/currentnode->visitedWeight > bestInventoryWeight) )
			{
				FLOAT thisItemWeight = item->eventBotDesireability(this)/currentnode->visitedWeight;
				if( thisItemWeight > bestInventoryWeight )
				{
					bestInventoryWeight = thisItemWeight;
					bestPath = currentnode->startPath;
					BestDest = currentnode;
				}
			}
		}
		int i = 0;
		int nextweight = 0;
		while( i<16 )
		{
			ANavigationPoint* endnode = NULL;
			if( currentnode->Paths[i] == -1 )
				i = 16;
			else
			{
				spec = &GetLevel()->ReachSpecs(currentnode->Paths[i]);
				if( spec->supports(iRadius, iHeight, moveFlags) )
				{
					endnode = (ANavigationPoint*)spec->End;
					nextweight = spec->distance;
				}
				i++;
			}
			if( endnode )
			{
				nextweight += endnode->cost;
				int newVisit = nextweight + currentnode->visitedWeight;
				if( endnode->visitedWeight > newVisit )
				{
					endnode->startPath = currentnode->startPath;
					endnode->previousPath = currentnode;

					// Take it out of the list.
					if( endnode->prevOrdered )
					{
						endnode->prevOrdered->nextOrdered = endnode->nextOrdered;
						if( endnode->nextOrdered )
							endnode->nextOrdered->prevOrdered = endnode->prevOrdered;
						if( BinTree == endnode )
						{
							if( endnode->prevOrdered->visitedWeight > newVisit )
								BinTree = endnode->prevOrdered;
						}
						else if( (endnode->visitedWeight > BinTree->visitedWeight) && (newVisit < BinTree->visitedWeight) )
							realSplit--;
					}
					else if( newVisit > BinTree->visitedWeight )
						realSplit++;
					else
						realSplit--;
					endnode->visitedWeight = newVisit;

					// Put it back where it belongs.
					if( BinTree->visitedWeight < endnode->visitedWeight )
						nextnode = BinTree;
					else
						nextnode = currentnode;
					int numList = 0;
					while( nextnode->nextOrdered && (nextnode->nextOrdered->visitedWeight < endnode->visitedWeight) )
					{
						numList++;
						if( numList > 500 )
							return 0;
						nextnode = nextnode->nextOrdered;
					}
					if( nextnode->nextOrdered != endnode )
					{
						if( nextnode->nextOrdered )
							nextnode->nextOrdered->prevOrdered = endnode;
						endnode->nextOrdered = nextnode->nextOrdered;
						nextnode->nextOrdered = endnode;
						endnode->prevOrdered = nextnode;
					}
				}
			}
		}
		realSplit++;
		int move = (INT)(0.5 * realSplit);
		while( p < move )
		{
			p++;
			if( BinTree->nextOrdered )
				BinTree = BinTree->nextOrdered;
		}
		n++;
		if( n > 250 )
		{
			if( bestInventoryWeight > 0 )
			{
				ReverseRouteFor( BestDest );
				return bestInventoryWeight;
			}
			else n = 200;
		}
		currentnode = currentnode->nextOrdered;
	}
	ReverseRouteFor( BestDest );
	return bestInventoryWeight;
	unguard;
}

// Remembers the next 16 navigation points of a route.
void APawn::SetRouteCache( ANavigationPoint* BestPath )
{
	guard(APawn::SetRouteCache);
	for( int i=0; i<16; i++ )
	{
		RouteCache[i] = BestPath;
		if( BestPath )
			BestPath = BestPath->previousPath;
	}
	unguard;
}

// Turns a route's links around.
void APawn::ReverseRouteFor( ANavigationPoint* BestDest )
{
	guard(APawn::ReverseRouteFor);
	if( !BestDest )
		return;
	ANavigationPoint* RoutePath = BestDest;
	ANavigationPoint* NextRoutePath = NULL;
	ANavigationPoint* LastRoutePath = NULL;
	while( RoutePath->previousPath )
	{
		LastRoutePath = RoutePath->previousPath;
		RoutePath->previousPath = NextRoutePath;
		NextRoutePath = RoutePath;
		RoutePath = LastRoutePath;
	}
	RoutePath->previousPath = NextRoutePath;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
