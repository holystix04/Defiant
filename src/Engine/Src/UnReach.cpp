/*=============================================================================
	UnReach.cpp: Reach specs, the paths between navigation points.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	FReachSpec.
-----------------------------------------------------------------------------*/

// What kind of path this is: 0 if it can't be walked, 1 to 3 for who is small
// enough to walk it (anyone small, normal or large), 4 if it takes a jump, 5
// if it takes swimming, 6 for doors and special paths.
int FReachSpec::MonsterPath( ULevel* Level )
{
	guard(FReachSpec::MonsterPath);
	if( reachFlags & APawn::R_JUMP )
		return 4;
	if( reachFlags & APawn::R_SWIM )
		return 5;
	if( reachFlags & (APawn::R_DOOR|APawn::R_SPECIAL) )
		return 6;
	if( reachFlags & APawn::R_WALK )
	{
		if( CollisionRadius >= Level->GetLevelInfo()->LargestRadius )
			return 3;
		if( CollisionRadius >= Level->GetLevelInfo()->NormalRadius )
			return 2;
		return 1;
	}
	return 0;
	unguard;
}

// Whether the path is too narrow for even the smallest monsters.
int FReachSpec::BotOnlyPath( ULevel* Level )
{
	guard(FReachSpec::BotOnlyPath);
	return CollisionRadius < Level->GetLevelInfo()->SmallestRadius;
	unguard;
}

// The path that follows both, without its ends.
FReachSpec FReachSpec::operator+( const FReachSpec& Spec ) const
{
	guardSlow(FReachSpec::operator+);
	FReachSpec Combined;
	Combined.CollisionRadius = Min(CollisionRadius, Spec.CollisionRadius);
	Combined.CollisionHeight = Min(CollisionHeight, Spec.CollisionHeight);
	Combined.reachFlags = (reachFlags | Spec.reachFlags);
	Combined.distance = distance + Spec.distance;
	return Combined;
	unguardSlow;
}

// Whether this path is no harder than another; distance doesn't matter.
int FReachSpec::operator<=( const FReachSpec& Spec )
{
	guardSlow(FReachSpec::operator<=);
	int result =
		(CollisionRadius >= Spec.CollisionRadius) &&
		(CollisionHeight >= Spec.CollisionHeight) &&
		((reachFlags | Spec.reachFlags) == Spec.reachFlags);
	return result;
	unguardSlow;
}

int FReachSpec::operator==( const FReachSpec& Spec )
{
	guardSlow(FReachSpec::operator==);
	int result =
		(distance == Spec.distance) &&
		(CollisionRadius == Spec.CollisionRadius) &&
		(CollisionHeight == Spec.CollisionHeight) &&
		(reachFlags == Spec.reachFlags);
	return result;
	unguardSlow;
}

// Finds out what a direct path between two actors takes, by sending a scout;
// returns 0 if there is none.
int FReachSpec::defineFor( AActor* begin, AActor* dest, APawn* Scout )
{
	guard(FReachSpec::defineFor);
	Start = begin;
	End = dest;
	Scout->Physics = PHYS_Walking;
	Scout->JumpZ = 320.f;
	Scout->bCanWalk = 1;
	Scout->bCanJump = Cast<ANavigationPoint>(begin)->bJumpPoint;
	Scout->bCanSwim = 1;
	Scout->bCanFly = 0;
	Scout->GroundSpeed = 320.f;
	Scout->MaxStepHeight = 25;
	return findBestReachable( Start->Location, End->Location, Scout );
	unguard;
}

// Tries the scout in the level's three sizes, the largest first.
int FReachSpec::findBestReachable( FVector& begin, FVector& Destination, APawn* Scout )
{
	guard(FReachSpec::findBestReachable);
	int success;
	Scout->SetCollisionSize( Scout->GetLevel()->GetLevelInfo()->LargestRadius, Scout->GetLevel()->GetLevelInfo()->LargestHeight );
	if( Scout->GetLevel()->FarMoveActor( Scout, begin ) && (success=Scout->pointReachable( Destination ))!=0 )
		goto Found;
	Scout->SetCollisionSize( Scout->GetLevel()->GetLevelInfo()->NormalRadius, Scout->GetLevel()->GetLevelInfo()->NormalHeight );
	if( Scout->GetLevel()->FarMoveActor( Scout, begin ) && (success=Scout->pointReachable( Destination ))!=0 )
		goto Found;
	if( Scout->GetLevel()->GetLevelInfo()->SmallestRadius > 0.f )
	{
		Scout->SetCollisionSize( Scout->GetLevel()->GetLevelInfo()->SmallestRadius, Scout->GetLevel()->GetLevelInfo()->SmallestHeight );
		if( Scout->GetLevel()->FarMoveActor( Scout, begin ) && (success=Scout->pointReachable( Destination ))!=0 )
		{
Found:
			reachFlags = success;
			CollisionRadius = (INT)Scout->CollisionRadius;
			CollisionHeight = (INT)Scout->CollisionHeight;
			FVector path = End->Location - Start->Location;
			distance = (INT)appSqrt(path.X*path.X+path.Y*path.Y+path.Z*path.Z);
			if( reachFlags & APawn::R_SWIM )
				distance *= 2;
			return 1;
		}
	}
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
