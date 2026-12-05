/*=============================================================================
	CTVEUnPawn.cpp: How The Collective's pawns reach places.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"

IMPLEMENT_CLASS(ACTVE_Pawn);
IMPLEMENT_CLASS(ACTVE_PlayerPawn);

// Latent actions (UnPawn.cpp has the others).
enum ECTVEAIFunctions
{
	AI_PollMoveTo       = 501,
	AI_PollMoveToward   = 503,
	AI_PollStrafeTo     = 505,
	AI_PollStrafeFacing = 507,
	AI_PollMoveTo2      = 582,
};

/*-----------------------------------------------------------------------------
	Script tracing.
-----------------------------------------------------------------------------*/

// When the native being run was called, if its object is being traced.
static DOUBLE GExecTime;

// Ends the parameters. Times the native from here.
#undef  P_FINISH
#define P_FINISH \
	Stack.Code++; \
	if( GetFlags() & RF_DebugScript ) \
		GExecTime = appSeconds();

// Logs a native and what it returns.
#define DEBUG_EXEC(func,ret) \
	if( GetFlags() & RF_DebugScript ) \
		debugs( 0, TEXT("** [%.2f][%d] EXEC : %s - %s - %s (%s)"), (appSeconds()-GExecTime)*1000.0, (INT)GTicks, GetName(), *GetStateName(), TEXT(#func), ret );

/*-----------------------------------------------------------------------------
	Reaching places.
-----------------------------------------------------------------------------*/

void APawn::execactorReachable( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execActorReachable);
	P_GET_ACTOR(actor);
	P_FINISH;

	if( !actor )
	{
		GetStateFrame()->Describe();
		*(DWORD*)Result = 0;
		return;
	}
	clock(GetLevel()->FindPathCycles);
	AActor* RealActor = NULL;
	DOUBLE StartTime = appSeconds();
	if( actor->IsA(AInventory::StaticClass()) && ((AInventory*)actor)->myMarker )
	{
		RealActor = actor;
		actor = ((AInventory*)actor)->myMarker;
	}

	// The network tells about navigation points, for those who stand at one.
	if( actor->IsA(ANavigationPoint::StaticClass()) && GetLevel()->ReachSpecs.Num()
		&& (CollisionRadius <= GetLevel()->GetLevelInfo()->LargestRadius)
		&& (CollisionHeight <= GetLevel()->GetLevelInfo()->LargestHeight) )
	{
		FLOAT MaxDistSq = ::Max( 48.f, CollisionRadius );
		FVector Dir;
		INT bOnPath = 0;
		MaxDistSq = MaxDistSq * MaxDistSq;
		if( MoveTarget && MoveTarget->IsA(ANavigationPoint::StaticClass())
			&& (Abs(MoveTarget->Location.Z - Location.Z) < ::Max(CollisionHeight, 50.f)) )
		{
			Dir.X = MoveTarget->Location.X - Location.X;
			Dir.Y = MoveTarget->Location.Y - Location.Y;
			Dir.Z = 0;
			if( (Dir | Dir) < MaxDistSq )
			{
				bOnPath = 1;
				if( (MoveTarget == actor) || CanMoveTo(MoveTarget, actor) )
				{
					*(DWORD*)Result = 1;
					unclock(GetLevel()->FindPathCycles);
					return;
				}
			}
		}
		ANavigationPoint* Nav = GetLevel()->GetLevelInfo()->NavigationPointList;
		while( Nav )
		{
			if( Abs(Nav->Location.Z - Location.Z) < ::Max(CollisionHeight, 50.f) )
			{
				Dir = Nav->Location - Location;
				Dir.Z = 0;
				if( (Dir | Dir) < MaxDistSq )
				{
					bOnPath = 1;
					if( (Nav == actor) || CanMoveTo(Nav, actor) )
					{
						*(DWORD*)Result = 1;
						unclock(GetLevel()->FindPathCycles);
						return;
					}
				}
			}
			Nav = Nav->nextNavigationPoint;
		}
		if( bOnPath && (Physics != PHYS_Flying) )
		{
			*(DWORD*)Result = 0;
			unclock(GetLevel()->FindPathCycles);
			return;
		}
	}
	if( RealActor )
		actor = RealActor;
	*(DWORD*)Result = actorReachable( actor );
	DOUBLE EndTime = appSeconds();
	unclock(GetLevel()->FindPathCycles);
	DEBUG_EXEC(execActorReachable,actor->GetName());
	unguardSlow;
}

INT APawn::actorReachable( AActor* Other, INT bKnowVisible )
{
	guard(AActor::actorReachable);
	if( !Other )
		return 0;
	DOUBLE StartTime = appSeconds();
	FVector Dir = Other->Location - Location;
	FLOAT distsq = Dir.SizeSquared();
	checkSlow(Other->Region.Zone!=NULL);
	if( !Other->IsA(APawn::StaticClass()) )
	{
		if( !GIsEditor )
		{
			// Only pawns may be far away.
			if( distsq > 640000.0 )
				return 0;
			if( Other->Region.Zone->bPainZone
				&& (Other->Region.Zone->DamageType != ReducedDamageType) )
				return 0;
		}
	}
	else if( ((APawn*)Other)->FootRegion.Zone->bPainZone
				&& (((APawn*)Other)->FootRegion.Zone->DamageType != ReducedDamageType) )
		return 0;
	if( Other->Region.Zone->bWaterZone && !bCanSwim )
		return 0;

	if( !bKnowVisible )
	{
		FCheckResult Hit(1.f);
		FVector ViewPoint = Location;
		ViewPoint.Z += BaseEyeHeight;
		GetLevel()->SingleLineCheck( Hit, this, Other->Location, ViewPoint, TRACE_VisBlocking );
		if( Hit.Time!=1.0 && Hit.Actor!=Other )
			return 0;
	}
	if( Other->IsA(APawn::StaticClass()) )
	{
		FLOAT Threshold = CollisionRadius + ::Min( 1.5f * CollisionRadius, MeleeRange ) + Other->CollisionRadius;
		FLOAT Thresholdsq = Threshold * Threshold;
		if( distsq <= Thresholdsq )
			return 1;
		else if( distsq > 640000.0 )
		{
			FLOAT dist = Dir.Size();
			Threshold = ::Max( dist - 800.f, Threshold );
		}
		FVector realLoc = Location;
		FVector aPoint = Other->Location;
		if( GetLevel()->FarMoveActor( this, Other->Location, 1 ) )
		{
			aPoint = Location;
			GetLevel()->FarMoveActor( this, realLoc, 1, 1 );
		}
		return Reachable( aPoint, Threshold, Other );
	}
	else
	{
		FLOAT Threshold = 15.f;
		if( Other->IsA(AInventory::StaticClass()) || Other->IsA(ATrigger::StaticClass()) )
			Threshold = CollisionRadius + Other->CollisionRadius - 2;
		FVector realLoc = Location;
		FVector aPoint = Other->Location;
		if( GetLevel()->FarMoveActor( this, Other->Location, 1 ) )
		{
			aPoint = Location;
			GetLevel()->FarMoveActor( this, realLoc, 1, 1 );
		}
		if( Other->bBlockActors || Other->IsA(AWarpZoneMarker::StaticClass()) )
			return Reachable( aPoint, Threshold, Other );
		else
			return Reachable( aPoint, Threshold, NULL );
	}
	return 0;
	unguard;
}

INT APawn::pointReachable( FVector aPoint, INT bKnowVisible )
{
	guard(AActor::pointReachable);
	FVector Dir2D = aPoint - Location;
	Dir2D.Z = 0.f;
	if( Dir2D.SizeSquared() > 640000.0 )
		return 0;

	FPointRegion NewRegion = GetLevel()->Model->PointRegion( Level, aPoint );
	if( !Region.Zone->bWaterZone && !bCanSwim && NewRegion.Zone->bWaterZone )
		return 0;
	if( !FootRegion.Zone->bPainZone && NewRegion.Zone->bPainZone
		&& (NewRegion.Zone->DamageType != ReducedDamageType) )
		return 0;

	if( !bKnowVisible )
	{
		FCheckResult Hit(1.f);
		FVector ViewPoint = Location;
		ViewPoint.Z += BaseEyeHeight;
		GetLevel()->SingleLineCheck( Hit, this, aPoint, ViewPoint, TRACE_VisBlocking );
		if( Hit.Time!=1.0 )
			return 0;
	}

	FVector realLoc = Location;
	if( GetLevel()->FarMoveActor( this, aPoint, 1 ) )
	{
		aPoint = Location;
		GetLevel()->FarMoveActor( this, realLoc, 1, 1 );
	}
	return Reachable( aPoint, 15.f, NULL );
	unguard;
}

INT APawn::Reachable( FVector aPoint, FLOAT Threshold, AActor* GoalActor )
{
	guard(AActor::Reachable);
	DOUBLE StartTime = appSeconds();
	if( Region.Zone->bWaterZone )
		return swimReachable( aPoint, Threshold, 0, GoalActor );
	else if( (Physics == PHYS_Walking) || (Physics == PHYS_Swimming) )
		return walkReachable( aPoint, Threshold, 0, GoalActor );
	else if( Physics == PHYS_Flying )
		return flyReachable( aPoint, Threshold, 0, GoalActor );
	else
		return 0;
	unguard;
}

INT APawn::walkReachable( FVector Dest, FLOAT Threshold, INT reachFlags, AActor* GoalActor )
{
	guard(ACTVE_Pawn::walkReachable);
	reachFlags = reachFlags | R_WALK;
	INT success = 0;
	FVector OriginalPos = Location;
	FVector realVel = Velocity;
	INT stillmoving = 1;
	FLOAT closeSquared = Threshold * Threshold;
	FLOAT Movesize = 16.f;
	FVector Direction;
	if( !GIsEditor )
		Movesize = ::Max( 128.f, CollisionRadius );

	// A point near the floor is meant to be at the pawn's height.
	FCheckResult Hit(1.f);
	FVector End = Dest - FVector(0,0,53);
	GetLevel()->SingleLineCheck( Hit, this, End, Dest, TRACE_VisBlocking );
	if( Hit.Time < 1.0 )
		Dest.Z = Dest.Z - Hit.Time * 50.f + CollisionHeight;

	INT ticks = 100;
	FLOAT MoveSizeSquared = Movesize * Movesize;
	FLOAT MaxZDiff = CollisionHeight;
	if( GoalActor )
		MaxZDiff = ::Max( CollisionHeight, GoalActor->CollisionHeight );
	while( stillmoving == 1 )
	{
		Direction = Dest - Location;
		FLOAT Zdiff = Direction.Z;
		Direction.Z = 0;
		FLOAT DistanceSquared = Direction.X*Direction.X + Direction.Y*Direction.Y + Direction.Z*Direction.Z;
		DOUBLE StartTime = appSeconds();
		if( (Zdiff > MaxZDiff) && (DistanceSquared < 0.8 * (Zdiff - MaxZDiff) * (Zdiff - MaxZDiff)) )
			stillmoving = 0; // Too steep.
		else
		{
			if( DistanceSquared > closeSquared )
			{
				if( DistanceSquared < MoveSizeSquared )
					stillmoving = walkMove( Direction, Hit, GoalActor, 8.f, 0 );
				else
				{
					Direction = Direction.SafeNormal();
					stillmoving = walkMove( Direction * Movesize, Hit, GoalActor, 4.1f, 0 );
				}
				DOUBLE EndTime = appSeconds();
				if( stillmoving != 1 )
				{
					if( stillmoving == 5 )
					{
						// Bumped into the goal.
						stillmoving = 0;
						success = 1;
					}
					else if( Region.ZoneNumber == 0 )
					{
						stillmoving = 0;
						success = 0;
					}
					else if( bCanFly )
					{
						stillmoving = 0;
						reachFlags = flyReachable( Dest, Threshold, reachFlags, GoalActor );
						success = reachFlags;
					}
					else if( bCanJump )
					{
						reachFlags = reachFlags | R_JUMP;
						if( stillmoving == -1 )
						{
							FVector Landing;
							Direction = Direction.SafeNormal();
							stillmoving = FindBestJump( Dest, GroundSpeed * Direction, Landing, 1 );
						}
						else if( stillmoving == 0 )
						{
							FVector Landing;
							Direction = Direction.SafeNormal();
							stillmoving = FindJumpUp( Dest, GroundSpeed * Direction, Landing, 1 );
						}
					}
					else if( (stillmoving == -1) && (Movesize > MaxStepHeight) )
					{
						// Smaller steps.
						stillmoving = 1;
						Movesize = MaxStepHeight;
					}
				}
				if( FootRegion.Zone->bPainZone
					&& (FootRegion.Zone->DamageType != ReducedDamageType) )
				{
					stillmoving = 0;
					success = 0;
				}
				if( Region.Zone->bWaterZone )
				{
					stillmoving = 0;
					if( bCanSwim && (!Region.Zone->bPainZone || (Region.Zone->DamageType == ReducedDamageType)) )
					{
						reachFlags = swimReachable( Dest, Threshold, reachFlags, GoalActor );
						success = reachFlags;
					}
				}
			}
			else
			{
				// Arrived, if on a slope perhaps above or below.
				stillmoving = 0;
				if( Abs(Zdiff) < MaxZDiff )
					success = 1;
				else if( (Hit.Normal.Z < 0.95) && (Hit.Normal.Z > 0.7) )
				{
					if( (Zdiff < 0)
						&& (Zdiff * -1 < CollisionHeight + CollisionRadius * appSqrt(1/(Hit.Normal.Z * Hit.Normal.Z) - 1)) )
						success = 1;
					else
					{
						FLOAT adjRad = 46;
						if( GoalActor )
							adjRad = GoalActor->CollisionRadius;
						if( (CollisionRadius < adjRad)
							&& (Zdiff < MaxZDiff + (adjRad + 15 - CollisionRadius) * appSqrt(1/(Hit.Normal.Z * Hit.Normal.Z) - 1)) )
							success = 1;
					}
				}
			}
			ticks--;
			if( ticks < 0 )
				stillmoving = 0;
		}
	}
	if( !success && GoalActor && GoalActor->IsA(AWarpZoneMarker::StaticClass()) )
		success = ( Region.Zone == ((AWarpZoneMarker*)GoalActor)->markedWarpZone );
	GetLevel()->FarMoveActor( this, OriginalPos, 1, 1 );
	Velocity = realVel;
	if( success )
		return reachFlags;
	else
		return 0;
	unguard;
}

// Returns 1 for a move, 0 for a wall, -1 for a ledge, and 5 for the goal.
INT APawn::walkMove( FVector Delta, FCheckResult& Hit, AActor* GoalActor, FLOAT threshold, INT bAdjust )
{
	guard(ACTVE_Pawn::walkMove);
	DOUBLE StartTime = appSeconds();
	FVector StartLocation = Location;
	Delta.Z = 0.f;
	FVector GravDir = FVector(0,0,-1);
	if( Region.Zone->ZoneGravity.Z > 0 )
		GravDir.Z = 1;
	FVector Down = GravDir * MaxStepHeight;
	FVector Up = -1 * Down;

	FLOAT MoveSquared = Delta.X*Delta.X + Delta.Y*Delta.Y; // Not used, as StartTime.
	GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
	INT bBumped = 0;
	if( GoalActor && (Hit.Actor == GoalActor) )
	{
		bBumped = 1;
	}
	else if( Hit.Time < 1.0 )
	{
		// Step up; navigation assists tell how far.
		if( GIsEditor )
		{
			for( INT i=0; i<GetLevel()->Actors.Num(); i++ )
			{
				AActor* Actor = GetLevel()->Actors(i);
				if( Actor && Actor->IsA(ACTVE_NavigationAssist::StaticClass()) )
					if( Cast<ACTVE_NavigationAssist>(Actor)->MaxStepHeightOverride > 0.0 && IsOverlapping(Actor) )
						Up = FVector( 0, 0, Cast<ACTVE_NavigationAssist>(Actor)->MaxStepHeightOverride );
			}
		}
		else
		{
			for( INT i=0; i<ARRAY_COUNT(Touching); i++ )
			{
				AActor* Actor = Touching[i];
				if( Actor && Actor->IsA(ACTVE_NavigationAssist::StaticClass()) )
					if( Cast<ACTVE_NavigationAssist>(Actor)->MaxStepHeightOverride > 0.0 )
						Up = FVector( 0, 0, Cast<ACTVE_NavigationAssist>(Actor)->MaxStepHeightOverride );
			}
		}
		Delta = Delta * (1.0 - Hit.Time);
		GetLevel()->MoveActor( this, Up, Rotation, Hit, 1, 1 );
		GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
		if( GoalActor && (Hit.Actor == GoalActor) )
			return 5;
		GetLevel()->MoveActor( this, Down, Rotation, Hit, 1, 1 );
		if( GoalActor && (Hit.Actor == GoalActor) )
			return 5;
		if( (Hit.Time < 1.0) && (Hit.Normal.Z < 0.7) )
		{
			GetLevel()->FarMoveActor( this, StartLocation, 1, 1 );
			return 0;
		}
	}

	// Down to the floor.
	FVector Loc = Location;
	Down = GravDir * (MaxStepHeight + 2.0);
	GetLevel()->MoveActor( this, Down, Rotation, Hit, 1, 1 );
	if( Hit.Time == 1.0 )
	{
		if( bAdjust )
			GetLevel()->FarMoveActor( this, StartLocation, 1, 1 );
		else
			GetLevel()->FarMoveActor( this, Loc, 1, 1 );
		return -1;
	}
	else if( Hit.Normal.Z < 0.7 )
	{
		GetLevel()->FarMoveActor( this, StartLocation, 1, 1 );
		return -1;
	}

	FVector RealMove = Location - StartLocation;
	if( RealMove.SizeSquared() < threshold * threshold )
	{
		if( bAdjust )
			GetLevel()->FarMoveActor( this, StartLocation, 1, 1 );
		return 0;
	}
	return bBumped ? 5 : 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Moving.
-----------------------------------------------------------------------------*/

// Latent: goes straight to a point, without turning there.
void APawn::execMoveTo2( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execMoveTo2);
	P_GET_VECTOR(dest);
	P_GET_FLOAT_OPTX(speed, 1.f);
	P_FINISH;

	FVector Move = dest - Location;
	MoveTarget = NULL;
	bReducedSpeed = 0;
	DesiredSpeed = ::Max( 0.f, Min(MaxDesiredSpeed, speed) );
	FLOAT MoveSize = Move.Size();
	setMoveTimer( MoveSize );
	GetStateFrame()->LatentAction = AI_PollMoveTo2;
	Destination = dest;
	Focus = dest;
	moveToward( Destination );
	DEBUG_EXEC(execMoveTo2,TEXT("0"));
	unguardSlow;
}

void ACTVE_Pawn::execPollMoveTo2( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ACTVE_Pawn::execPollMoveTo2);
	APawn* Pawn = (APawn*)Stack.Object;
	if( Pawn->moveToward( Pawn->Destination ) )
		Pawn->GetStateFrame()->LatentAction = 0;
	unguardSlow;
}
IMPLEMENT_FUNCTION( ACTVE_Pawn, AI_PollMoveTo2, execPollMoveTo2);

// Accelerates toward a point; tells whether the pawn is there.
INT APawn::moveToward( const FVector& Dest )
{
	guard(ACTVE_Pawn::moveToward);
	FVector Direction = Dest - Location;
	if( Physics == PHYS_Walking )
		Direction.Z = 0.f;
	else if( Physics == PHYS_Falling )
	{
		// In low gravity, pawns can steer.
		if( Region.Zone->ZoneGravity.Z > 0.9 * ((AZoneInfo*)Region.Zone->GetClass()->GetDefaultObject())->ZoneGravity.Z )
		{
			Direction.Z = 0;
			Acceleration = Direction.SafeNormal();
			Acceleration *= AccelRate;
			if( (Velocity.Z < 0) && (Location.Z + 100 < Dest.Z) )
				return 1;
		}
		return 0;
	}
	if( MoveTarget && MoveTarget->IsA(AInventory::StaticClass())
		 && (Abs(Location.Z - MoveTarget->Location.Z) < ::Max(CollisionHeight, 50.f))
		 && (Square(Location.X - MoveTarget->Location.X) + Square(Location.Y - MoveTarget->Location.Y) < Square(CollisionRadius)) )
		 MoveTarget->eventTouch( this );

	FLOAT Distance = Direction.Size();
	INT bGlider = ( !bCanStrafe && ((Physics == PHYS_Flying) || (Physics == PHYS_Swimming)) );
	if( (Direction.X * Direction.X + Direction.Y * Direction.Y < 256)
		&& (Abs(Direction.Z) < ::Max(48.f, CollisionHeight)) )
	{
		if( !bGlider )
			Acceleration = Direction = FVector(0,0,0);
		return 1;
	}
	else if( bGlider )
	{
		Direction = Rotation.Vector();
	}
	else if( Distance > 0.f )
	{
		Direction = Direction/Distance;
	}

	Acceleration = AccelRate * Direction;
	if( MoveTimer < 0.0 )
		return 1;
	if( MoveTarget && MoveTarget->IsA(APawn::StaticClass()) )
	{
		if( Distance < CollisionRadius + MoveTarget->CollisionRadius + 0.8 * MeleeRange )
			return 1;
		return 0;
	}

	FLOAT speed = Velocity.Size();
	if( !bGlider && (speed > 100) )
	{
		FVector VelDir = Velocity/speed;
		Acceleration -= 0.2 * (1 - (Direction | VelDir)) * speed * (VelDir - Direction);
	}
	if( Distance < 1.4 * AvgPhysicsTime * speed )
	{
		// Slow down, once.
		if( !bReducedSpeed )
		{
			DesiredSpeed = 0.5 * DesiredSpeed;
			bReducedSpeed = 1;
		}
		if( speed > 0 )
			DesiredSpeed = Min( DesiredSpeed, 200.f/speed );
		if( bGlider )
			return 1;
	}
	return 0;
	unguard;
}

// Stops a latent move.
void APawn::execClearLatentMovement( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execClearLatentMovement);
	P_FINISH;

	switch( GetStateFrame()->LatentAction )
	{
		case AI_PollMoveTo:
		case AI_PollMoveToward:
		case AI_PollStrafeTo:
		case AI_PollStrafeFacing:
		case AI_PollMoveTo2:
			debugf( TEXT("Clearing State Frame: %d"), GetStateFrame()->LatentAction );
			Acceleration = FVector(0,0,0);
			GetStateFrame()->LatentAction = 0;
			break;
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
