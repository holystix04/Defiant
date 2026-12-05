/*=============================================================================
	CTVEUnPath.cpp: Builds the network of paths.
=============================================================================*/

#include "EnginePrivate.h"

// The sizes paths are built for.
#define MINCOMMONRADIUS (Level->GetLevelInfo()->SmallestRadius > 0.f ? Level->GetLevelInfo()->SmallestRadius : Level->GetLevelInfo()->NormalRadius)
#define HUMANRADIUS     Level->GetLevelInfo()->NormalRadius
#define HUMANHEIGHT     Level->GetLevelInfo()->NormalHeight

/*-----------------------------------------------------------------------------
	Path nodes.
-----------------------------------------------------------------------------*/

int FPathBuilder::removePaths( ULevel* ownerLevel )
{
	guard(FPathBuilder::removePaths);
	Level = ownerLevel;
	INT removed = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(APathNode::StaticClass()) )
		{
			removed++;
			Level->DestroyActor( Actor );
		}
	}
	return removed;
	unguard;
}

int FPathBuilder::showPaths( ULevel* ownerLevel )
{
	guard(FPathBuilder::showPaths);
	Level = ownerLevel;
	INT shown = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(APathNode::StaticClass()) )
		{
			shown++;
			Actor->DrawType = DT_Sprite;
		}
	}
	return shown;
	unguard;
}

int FPathBuilder::hidePaths( ULevel* ownerLevel )
{
	guard(FPathBuilder::hidePaths);
	Level = ownerLevel;
	INT shown = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(APathNode::StaticClass()) )
		{
			shown++;
			Actor->DrawType = DT_None;
		}
	}
	return shown;
	unguard;
}

/*-----------------------------------------------------------------------------
	The network.
-----------------------------------------------------------------------------*/

// Clears all navigation points, and destroys the markers.
void FPathBuilder::undefinePaths( ULevel* ownerLevel )
{
	guard(FPathBuilder::undefinePaths);
	Level = ownerLevel;
	debugf( NAME_DevPath, TEXT("Remove %d old reachspecs"), Level->ReachSpecs.Num() );
	Level->ReachSpecs.Empty();
	Level->GetLevelInfo()->NavigationPointList = NULL;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(ANavigationPoint::StaticClass()) )
		{
			if( Actor->IsA(AWarpZoneMarker::StaticClass()) || Actor->IsA(ATriggerMarker::StaticClass())
				|| Actor->IsA(AInventorySpot::StaticClass()) || Actor->IsA(AButtonMarker::StaticClass()) )
			{
				if( Actor->IsA(AInventorySpot::StaticClass()) && ((AInventorySpot*)Actor)->markedItem )
					((AInventorySpot*)Actor)->markedItem->myMarker = NULL;
				Level->DestroyActor( Actor );
			}
			else
			{
				((ANavigationPoint*)Actor)->nextNavigationPoint = NULL;
				((ANavigationPoint*)Actor)->nextOrdered = NULL;
				((ANavigationPoint*)Actor)->prevOrdered = NULL;
				((ANavigationPoint*)Actor)->startPath = NULL;
				((ANavigationPoint*)Actor)->previousPath = NULL;
				for( INT i=0; i<16; i++ )
				{
					((ANavigationPoint*)Actor)->Paths[i] = -1;
					((ANavigationPoint*)Actor)->upstreamPaths[i] = -1;
					((ANavigationPoint*)Actor)->PrunedPaths[i] = -1;
					((ANavigationPoint*)Actor)->VisNoReachPaths[i] = NULL;
				}
			}
		}
	}
	unguard;
}

// Marks the warp zones, then finds the ways between all navigation points.
void FPathBuilder::definePaths( ULevel* ownerLevel )
{
	guard(FPathBuilder::definePaths);
	Level = ownerLevel;
	getScout();
	Level->GetLevelInfo()->NavigationPointList = NULL;

	debugf( NAME_DevPath, TEXT("Add WarpZone and Inventory markers") );
	INT i;
	for( i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor )
		{
			if( Actor->IsA(AWarpZoneInfo::StaticClass()) )
			{
				if( !findScoutStart(Actor->Location) || (Scout->Region.Zone != Actor->Region.Zone) )
				{
					// Try a thinner one.
					Scout->SetCollisionSize( 20, Scout->CollisionHeight );
					if( !findScoutStart(Actor->Location) || (Scout->Region.Zone != Actor->Region.Zone) )
						Level->FarMoveActor( Scout, Actor->Location, 1, 1 );
					Scout->SetCollisionSize( MINCOMMONRADIUS, Scout->CollisionHeight );
				}
				UClass* pathClass = FindObjectChecked<UClass>( ANY_PACKAGE, TEXT("WarpZoneMarker") );
				AWarpZoneMarker* newMarker = (AWarpZoneMarker*)Level->SpawnActor( pathClass, NAME_None, NULL, NULL, Scout->Location );
				newMarker->markedWarpZone = (AWarpZoneInfo*)Actor;
			}
		}
	}

	debugf( NAME_DevPath, TEXT("Add reachspecs") );
	for( i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(ANavigationPoint::StaticClass()) )
		{
			((ANavigationPoint*)Actor)->nextNavigationPoint = Level->GetLevelInfo()->NavigationPointList;
			Level->GetLevelInfo()->NavigationPointList = (ANavigationPoint*)Actor;
			addReachSpecs( Actor );
			debugf( NAME_DevPath, TEXT("Added reachspecs to %s"), Actor->GetName() );
		}
	}
	debugf( NAME_DevPath, TEXT("Added %d reachspecs"), Level->ReachSpecs.Num() );

	debugf( NAME_DevPath, TEXT("Prune reachspecs") );
	ANavigationPoint* Nav = Level->GetLevelInfo()->NavigationPointList;
	INT numPruned = 0;
	while( Nav )
	{
		numPruned += Prune( Nav );
		Nav = Nav->nextNavigationPoint;
	}
	debugf( NAME_DevPath, TEXT("Pruned %d reachspecs"), numPruned );

	Nav = Level->GetLevelInfo()->NavigationPointList;
	while( Nav )
	{
		addVisNoReach( Nav );
		Nav = Nav->nextNavigationPoint;
	}
	Level->DestroyActor( Scout );
	debugf( NAME_DevPath, TEXT("All done") );
	unguard;
}

// Removes the direct way between two nodes where the one over this node is
// about as good.
int FPathBuilder::Prune( AActor* Node )
{
	guard(FPathBuilder::Prune);
	INT pruned = 0;
	ANavigationPoint* NavNode = (ANavigationPoint*)Node;
	INT n, j;
	FReachSpec alternatePath, straightPath, part1, part2;
	INT i=0;
	while( (i<16) && (NavNode->upstreamPaths[i] != -1) )
	{
		part1 = Level->ReachSpecs( NavNode->upstreamPaths[i] );
		n=0;
		while( (n<16) && (NavNode->Paths[n] != -1) )
		{
			part2 = Level->ReachSpecs( NavNode->Paths[n] );
			INT straightPathIndex = specFor( part1.Start, part2.End );
			if( straightPathIndex != -1 )
			{
				straightPath = Level->ReachSpecs( straightPathIndex );
				alternatePath = part1 + part2;
				if( ((FLOAT)straightPath.distance * 1.2 >= (FLOAT)alternatePath.distance)
					&& ((alternatePath <= straightPath) || straightPath.BotOnlyPath( Level )
						|| alternatePath.MonsterPath( Level )) )
				{
					pruned++;
					j=0;
					ANavigationPoint* StartNode = (ANavigationPoint*)(straightPath.Start);
					ANavigationPoint* EndNode = (ANavigationPoint*)(straightPath.End);

					// From the start's paths...
					while( (j<15) && (StartNode->Paths[j] != straightPathIndex) )
						j++;
					if( StartNode->Paths[j] == straightPathIndex )
					{
						while( (j<15) && (StartNode->Paths[j] != -1) )
						{
							StartNode->Paths[j] = StartNode->Paths[j+1];
							j++;
						}
						StartNode->Paths[15] = -1;
					}

					// ...to its pruned ones...
					j=0;
					while( (j<15) && (StartNode->PrunedPaths[j] != -1) )
						j++;
					StartNode->PrunedPaths[j] = straightPathIndex;
					Level->ReachSpecs( straightPathIndex ).bPruned = 1;

					// ...and from those that lead to the end.
					j=0;
					while( (j<15) && (EndNode->upstreamPaths[j] != straightPathIndex) )
						j++;
					if( EndNode->upstreamPaths[j] == straightPathIndex )
					{
						while( (j<15) && (EndNode->upstreamPaths[j] != -1) )
						{
							EndNode->upstreamPaths[j] = EndNode->upstreamPaths[j+1];
							j++;
						}
						EndNode->upstreamPaths[15] = -1;
					}
				}
			}
			n++;
		}
		i++;
	}
	return pruned;
	unguard;
}

// The index of the direct way between two nodes.
int FPathBuilder::specFor( AActor* Start, AActor* End )
{
	guard(FPathBuilder::specFor);
	FReachSpec pathSpec;
	ANavigationPoint* StartNode = (ANavigationPoint*)Start;
	INT i=0;
	while( (i<16) && (StartNode->Paths[i] != -1) )
	{
		pathSpec = Level->ReachSpecs( StartNode->Paths[i] );
		if( pathSpec.End == End )
			return StartNode->Paths[i];
		i++;
	}
	return -1;
	unguard;
}

// Makes room in a node's array, which is ordered from far to near. A full one
// loses its farthest.
int FPathBuilder::insertReachSpec( int* SpecArray, FReachSpec& Spec )
{
	guard(FPathBuilder::insertReachSpec);
	INT n = 0;
	while( (n < 16) && (SpecArray[n] != -1) && (Level->ReachSpecs( SpecArray[n] ).distance > Spec.distance) )
		n++;
	INT pos = n;
	if( SpecArray[15] == -1 )
	{
		if( SpecArray[n] != -1 )
		{
			INT current = SpecArray[n];
			while( n < 15 )
			{
				INT next = SpecArray[n+1];
				SpecArray[n+1] = current;
				current = next;
				if( next == -1 )
					n = 15;
				n++;
			}
		}
	}
	else if( n == 0 )
	{
		return -1;
	}
	else
	{
		n--;
		pos = n;
		INT current = SpecArray[n];
		while( n > 0 )
		{
			INT next = SpecArray[n-1];
			SpecArray[n-1] = current;
			current = next;
			n--;
		}
	}
	return pos;
	unguard;
}

// Lists the nodes that can be seen from a node, but are a detour away.
void FPathBuilder::addVisNoReach( AActor* start )
{
	guard(FPathBuilder::addVisNoReach);
	ANavigationPoint* node = (ANavigationPoint*)start;
	if( node->IsA(ALiftCenter::StaticClass()) )
		return;

	Scout->SetCollisionSize( HUMANRADIUS, HUMANHEIGHT );
	Level->FarMoveActor( Scout, node->Location, 1 );
	Scout->MoveTarget = node;
	Scout->bCanDoSpecial = 1;
	AActor* newPath;
	INT i = 0;
	for( ANavigationPoint* Path=Level->GetLevelInfo()->NavigationPointList; Path!=NULL; Path=Path->nextNavigationPoint )
	{
		FLOAT distSq = (node->Location - Path->Location).SizeSquared();
		if( !Path->IsA(ALiftCenter::StaticClass()) && (Path != node)
			&& (distSq < 4000000) && (i < 16) )
		{
			FCheckResult Hit(1.f);
			Level->SingleLineCheck( Hit, Scout, Path->Location, node->Location, TRACE_VisBlocking );
			if( !Hit.Actor )
			{
				FLOAT pathDist;
				if( Scout->findPathToward( Path, 0, newPath, 1 ) )
					pathDist = ((ANavigationPoint*)newPath)->visitedWeight;
				else
				{
					pathDist = 200000000;
					debugf( TEXT("NO PATH from %s to %s"), node->GetName(), Path->GetName() );
				}
				if( (pathDist != 10000000)
					&& (pathDist * pathDist > 4 * distSq) )
				{
					node->VisNoReachPaths[i] = Path;
					i++;
				}
			}
		}
	}
	unguard;
}

// Adds the ways from a node to all others.
void FPathBuilder::addReachSpecs( AActor* start )
{
	guard(FPathBuilder::addReachspecs);
	FReachSpec newSpec;
	ANavigationPoint* node = (ANavigationPoint*)start;

	if( node->IsA(ALiftCenter::StaticClass()) )
	{
		// A lift is linked to its exits, both ways.
		FName myLiftTag = ((ALiftCenter*)node)->LiftTag;
		for( INT i=0; i<Level->Actors.Num(); i++ )
		{
			AActor* Actor = Level->Actors(i);
			if( Actor && Actor->IsA(ALiftExit::StaticClass()) && (((ALiftExit*)Actor)->LiftTag == myLiftTag) )
			{
				newSpec.Init();
				newSpec.CollisionRadius = 60;
				newSpec.CollisionHeight = 60;
				newSpec.reachFlags = APawn::R_SPECIAL;
				newSpec.Start = node;
				newSpec.End = Actor;
				newSpec.distance = 500;
				INT pos = insertReachSpec( node->Paths, newSpec );
				if( pos != -1 )
				{
					INT iSpec = Level->ReachSpecs.AddItem( newSpec );
					node->Paths[pos] = iSpec;
					pos = insertReachSpec( ((ANavigationPoint*)Actor)->upstreamPaths, newSpec );
					if( pos != -1 )
						((ANavigationPoint*)Actor)->upstreamPaths[pos] = iSpec;
				}

				newSpec.Init();
				newSpec.CollisionRadius = 60;
				newSpec.CollisionHeight = 60;
				newSpec.reachFlags = APawn::R_SPECIAL;
				newSpec.Start = Actor;
				newSpec.End = node;
				newSpec.distance = 500;
				pos = insertReachSpec( ((ANavigationPoint*)Actor)->Paths, newSpec );
				if( pos != -1 )
				{
					INT iSpec = Level->ReachSpecs.AddItem( newSpec );
					((ANavigationPoint*)Actor)->Paths[pos] = iSpec;
					pos = insertReachSpec( node->upstreamPaths, newSpec );
					if( pos != -1 )
						node->upstreamPaths[pos] = iSpec;
				}
			}
		}
		return;
	}

	if( node->IsA(ATeleporter::StaticClass()) || node->IsA(AWarpZoneMarker::StaticClass()) )
	{
		// To the other end.
		for( INT i=0; i<Level->Actors.Num(); i++ )
		{
			INT bFoundMatch = 0;
			AActor* Actor = Level->Actors(i);
			if( node->IsA(ATeleporter::StaticClass()) )
			{
				if( Actor && Actor->IsA(ATeleporter::StaticClass()) && (Actor != node) )
					bFoundMatch = (((ATeleporter*)node)->URL==*Actor->Tag);
			}
			else if( Actor && Actor->IsA(AWarpZoneMarker::StaticClass()) && (Actor != node) )
				bFoundMatch = (((AWarpZoneMarker*)node)->markedWarpZone->OtherSideURL==*((AWarpZoneMarker*)Actor)->markedWarpZone->ThisTag);
			if( bFoundMatch )
			{
				newSpec.Init();
				newSpec.CollisionRadius = 150;
				newSpec.CollisionHeight = 150;
				newSpec.reachFlags = APawn::R_SPECIAL;
				newSpec.Start = node;
				newSpec.End = Actor;
				newSpec.distance = 100;
				INT pos = insertReachSpec( node->Paths, newSpec );
				if( pos != -1 )
				{
					INT iSpec = Level->ReachSpecs.AddItem( newSpec );
					node->Paths[pos] = iSpec;
					pos = insertReachSpec( ((ANavigationPoint*)Actor)->upstreamPaths, newSpec );
					if( pos != -1 )
						((ANavigationPoint*)Actor)->upstreamPaths[pos] = iSpec;
				}
				break;
			}
		}
	}

	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(ANavigationPoint::StaticClass()) && !Actor->IsA(ALiftCenter::StaticClass())
			&& (Actor != node) && ((node->Location - Actor->Location).SizeSquared() < 1000000)
			&& (!node->bOneWayPath || (((Actor->Location - node->Location) | node->Rotation.Vector()) > 0)) )
		{
			if( (Actor->Location - node->Location).SizeSquared() < 1000 )
				debugf( TEXT("WARNING: %s and %s may be too close!"), Actor->GetName(), node->GetName() );
			newSpec.Init();
			if( newSpec.defineFor( node, Actor, Scout ) )
			{
				INT pos = insertReachSpec( node->Paths, newSpec );
				if( pos != -1 )
				{
					INT iSpec = Level->ReachSpecs.AddItem( newSpec );
					node->Paths[pos] = iSpec;
					pos = insertReachSpec( ((ANavigationPoint*)Actor)->upstreamPaths, newSpec );
					if( pos != -1 )
						((ANavigationPoint*)Actor)->upstreamPaths[pos] = iSpec;
				}
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The scout.
-----------------------------------------------------------------------------*/

// Finds the level's scout, or makes one.
void FPathBuilder::getScout()
{
	guard(FPathBuilder::getScout);
	Scout = NULL;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && Actor->IsA(AScout::StaticClass()) )
			Scout = (APawn*)Actor;
	}
	if( !Scout )
	{
		UClass* scoutClass = FindObjectChecked<UClass>( ANY_PACKAGE, TEXT("Scout") );
		Scout = (APawn*)Level->SpawnActor( scoutClass );
	}
	Scout->SetCollision( 1, 1, 1 );
	Scout->bCollideWorld = 1;
	Level->SetActorZone( Scout, 1, 1 );
	unguard;
}

// Puts the scout on the floor below a point.
int FPathBuilder::findScoutStart( FVector start )
{
	guard(FPathBuilder::findScoutStart);
	if( Level->FarMoveActor( Scout, start ) )
	{
		FCheckResult Hit(1.f);
		FVector Down = FVector(0,0,-50);
		Hit.Normal.Z = 0;
		INT iters = 0;
		while( Hit.Normal.Z < 0.7 )
		{
			Level->MoveActor( Scout, Down, Scout->Rotation, Hit, 1, 1 );
			if( (Hit.Time < 1.0) && (Hit.Normal.Z < 0.7) )
			{
				// Slide down a wall, and one after that.
				FVector OldHitNormal = Hit.Normal;
				FVector Delta = (Down - Hit.Normal * (Down | Hit.Normal)) * (1.0 - Hit.Time);
				if( (Delta | Down) >= 0 )
				{
					Level->MoveActor( Scout, Delta, Scout->Rotation, Hit, 1, 1 );
					if( (Hit.Time < 1.0) && (Hit.Normal.Z < 0.7) )
					{
						FVector DesiredDir = Down.SafeNormal();
						Scout->TwoWallAdjust( DesiredDir, Delta, Hit.Normal, OldHitNormal, Hit.Time );
						Level->MoveActor( Scout, Delta, Scout->Rotation, Hit, 1, 1 );
					}
				}
			}
			iters++;
			if( iters >= 50 )
			{
				debugf( NAME_DevPath, TEXT("No valid start found") );
				return 0;
			}
		}
		return 1;
	}
	debugf( NAME_DevPath, TEXT("Scout didn't fit") );
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
