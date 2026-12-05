/*=============================================================================
	UnPhysic.cpp: Actor physics.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	Natives.
-----------------------------------------------------------------------------*/

// Logs a native's name, time and result for an actor whose script is debugged.
static FTime GExecTime;
#define START_EXEC() \
	if( GetFlags() & RF_DebugScript ) \
		GExecTime = appSeconds();
#define DEBUG_EXEC(func,ret) \
	if( GetFlags() & RF_DebugScript ) \
		debugs( 0, TEXT("** [%.2f][%d] EXEC : %s - %s - %s (%s)"), (appSeconds()-GExecTime)*1000.0, (INT)GTicks, GetName(), *GetStateName(), TEXT(#func), ret );

void AActor::execMoveSmooth( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execMoveSmooth);
	P_GET_VECTOR(Delta);
	P_FINISH;
	START_EXEC();

	bJustTeleported = 0;
	int didHit = moveSmooth( Delta );

	*(DWORD*)Result = didHit;
	DEBUG_EXEC(execMoveSmooth,didHit ? TEXT("1") : TEXT("0"));
	unguardSlow;
}

void AActor::execSetPhysics( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execSetPhysics);
	P_GET_BYTE(NewPhysics);
	P_FINISH;
	START_EXEC();

	setPhysics( NewPhysics );

	DEBUG_EXEC(execSetPhysics,*FString::Printf( TEXT("%s"),
		NewPhysics==PHYS_None     ? TEXT("PHYS_None")
	:	NewPhysics==PHYS_Walking  ? TEXT("PHYS_Walking")
	:	NewPhysics==PHYS_Falling  ? TEXT("PHYS_Falling")
	:	NewPhysics==PHYS_Swimming ? TEXT("PHYS_Swimming")
	:	TEXT("PHYS_????") ));
	unguardSlow;
}

void AActor::execAutonomousPhysics( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execAutonomousPhysics);
	P_GET_FLOAT(DeltaSeconds);
	P_FINISH;
	START_EXEC();

	// As coarse as what the network carries.
	Acceleration.X = 0.1 * (INT)(10.f * Acceleration.X);
	Acceleration.Y = 0.1 * (INT)(10.f * Acceleration.Y);
	Acceleration.Z = 0.1 * (INT)(10.f * Acceleration.Z);

	if( Physics!=PHYS_None )
		performPhysics( DeltaSeconds );
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Moving and bases.
-----------------------------------------------------------------------------*/

// Moves by a delta, sliding along up to two walls; returns whether the first
// part of the move succeeded.
int AActor::moveSmooth( FVector Delta )
{
	guard(AActor::moveSmooth);
	FCheckResult Hit(1.f);
	int didHit = GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	if( Hit.Time < 1.0 )
	{
		FVector Adjusted = (Delta - Hit.Normal * (Delta | Hit.Normal)) * (1.0 - Hit.Time);
		if( (Delta | Adjusted) >= 0 )
		{
			FVector OldHitNormal = Hit.Normal;
			FVector DesiredDir = Delta.SafeNormal();
			GetLevel()->MoveActor( this, Adjusted, Rotation, Hit );
			if( Hit.Time < 1.0 )
			{
				eventHitWall( Hit.Normal, Hit.Actor );
				TwoWallAdjust( DesiredDir, Adjusted, Hit.Normal, OldHitNormal, Hit.Time );
				GetLevel()->MoveActor( this, Adjusted, Rotation, Hit );
			}
		}
	}
	return didHit;
	unguard;
}

// Bases the actor on whatever is just below it.
void AActor::FindBase()
{
	guard(AActor::findBase);
	FCheckResult Hit(1.f);
	GetLevel()->SingleLineCheck( Hit, this, Location - FVector(0,0,8), Location, TRACE_ProjTargets, GetCylinderExtent() );
	if( Base != Hit.Actor )
		SetBase( Hit.Actor );
	unguard;
}

void AActor::setPhysics( BYTE NewPhysics, AActor* NewFloor )
{
	guard(AActor::setPhysics);
	if( Physics == NewPhysics )
		return;

	// How far the player falls decides the damage.
	if( NewPhysics==PHYS_Falling && IsA(ACTVE_PlayerPawn::StaticClass()) )
		Cast<ACTVE_PlayerPawn>(this)->FallHeight = Location.Z;

	Physics = NewPhysics;
	if( (Physics == PHYS_Walking) || (Physics == PHYS_None) || (Physics == PHYS_Rolling)
		|| (Physics == PHYS_Rotating) || (Physics == PHYS_Spider) )
	{
		if( NewFloor != NULL )
		{
			if( Base != NewFloor )
				SetBase( NewFloor );
		}
		else
			FindBase();
	}
	else if( Base != NULL )
		SetBase( NULL );

	if( (Physics == PHYS_None) || (Physics == PHYS_Rotating) )
	{
		Velocity = FVector(0,0,0);
		Acceleration = FVector(0,0,0);
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Rotation.
-----------------------------------------------------------------------------*/

// Turns an angle by a rate, towards the desired angle if the actor rotates to
// it, in the rate's direction if that is fixed, else the short way.
int AActor::fixedTurn( int current, int desired, int deltaRate )
{
	guard(AActor::fixedTurn);
	if( deltaRate == 0 )
		return (current & 65535);

	int result = current & 65535;
	current = result;
	desired = desired & 65535;

	if( bFixedRotationDir )
	{
		if( bRotateToDesired )
		{
			if( deltaRate > 0 )
			{
				if( current > desired )
					desired += 65536;
				result += Min(deltaRate, desired - current);
			}
			else
			{
				if( current < desired )
					current += 65536;
				result += Max(deltaRate, desired - current);
			}
		}
		else
			result += deltaRate;
	}
	else if( bRotateToDesired )
	{
		if( current > desired )
		{
			if( current - desired < 32768 )
				result -= Min((current - desired), Abs(deltaRate));
			else
				result += Min((desired + 65536 - current), Abs(deltaRate));
		}
		else
		{
			if( desired - current < 32768 )
				result += Min((desired - current), Abs(deltaRate));
			else
				result -= Min((current + 65536 - desired), Abs(deltaRate));
		}
	}

	return (result & 65535);
	unguard;
}

// Turns a pawn: yaw at its rate, pitch at once but bounded, and roll from how
// hard it accelerates sideways. Players do their own yaw and pitch.
void APawn::physicsRotation( FLOAT deltaTime, FVector OldVelocity )
{
	guard(APawn::physicsRotation);
	FRotator NewRotation = Rotation;
	if( !IsA(APlayerPawn::StaticClass()) )
	{
		INT deltaYaw = (INT)(RotationRate.Yaw * deltaTime);
		bRotateToDesired = 1;
		bFixedRotationDir = 0;
		if( DesiredRotation.Yaw != NewRotation.Yaw )
			NewRotation.Yaw = fixedTurn( NewRotation.Yaw, DesiredRotation.Yaw, deltaYaw );
		if( DesiredRotation.Pitch != NewRotation.Pitch )
		{
			NewRotation.Pitch = DesiredRotation.Pitch & 65535;
			if( NewRotation.Pitch < 32768 )
			{
				if( NewRotation.Pitch > RotationRate.Pitch )
					NewRotation.Pitch = RotationRate.Pitch;
			}
			else if( NewRotation.Pitch < 65536 - RotationRate.Pitch )
				NewRotation.Pitch = 65536 - RotationRate.Pitch;
		}
	}

	if( RotationRate.Roll > 0 )
	{
		if( (Physics == PHYS_Walking) && Velocity.SizeSquared() < 40000.f )
		{
			FLOAT SmoothRoll = Min(1.f, 8.f * deltaTime);
			if( NewRotation.Roll < 32768 )
				NewRotation.Roll = (INT)(NewRotation.Roll * (1 - SmoothRoll));
			else
				NewRotation.Roll = (INT)(NewRotation.Roll + (65536 - NewRotation.Roll) * SmoothRoll);
		}
		else
		{
			FVector RealAcceleration = (Velocity - OldVelocity)/deltaTime;
			if( RealAcceleration.SizeSquared() > 10000.f )
			{
				FLOAT MaxRoll = 28000.f;
				if( Physics == PHYS_Walking )
					MaxRoll = 4096.f;
				NewRotation.Roll = 0;
				RealAcceleration = RealAcceleration.TransformVectorBy( GMath.UnitCoords/NewRotation );
				if( RealAcceleration.Y > 0 )
					NewRotation.Roll = Min(RotationRate.Roll, (INT)(RealAcceleration.Y * MaxRoll/AccelRate));
				else
					NewRotation.Roll = Max(65536 - RotationRate.Roll, (INT)(65536.f + RealAcceleration.Y * MaxRoll/AccelRate));

				// Blend with the old roll, the short way.
				Rotation.Roll = Rotation.Roll & 65535;
				if( NewRotation.Roll > 32768 )
				{
					if( Rotation.Roll < 32768 )
						Rotation.Roll += 65536;
				}
				else if( Rotation.Roll > 32768 )
					Rotation.Roll -= 65536;
				FLOAT SmoothRoll = Min(1.f, 5.f * deltaTime);
				NewRotation.Roll = (INT)(NewRotation.Roll * SmoothRoll + Rotation.Roll * (1 - SmoothRoll));
			}
			else
			{
				FLOAT SmoothRoll = Min(1.f, 8.f * deltaTime);
				if( NewRotation.Roll < 32768 )
					NewRotation.Roll = (INT)(NewRotation.Roll * (1 - SmoothRoll));
				else
					NewRotation.Roll = (INT)(NewRotation.Roll + (65536 - NewRotation.Roll) * SmoothRoll);
			}
		}
	}
	else
		NewRotation.Roll = 0;

	if( NewRotation != Rotation )
	{
		FCheckResult Hit(1.f);
		GetLevel()->MoveActor( this, FVector(0,0,0), NewRotation, Hit );
	}
	unguard;
}

void AActor::physicsRotation( FLOAT deltaTime )
{
	guard(AActor::physicsRotation);
	if( (!bRotateToDesired && !bFixedRotationDir)
		|| (bRotateToDesired && (Rotation == DesiredRotation)) )
		return;

	FRotator NewRotation = Rotation;
	FRotator deltaRotation = RotationRate * deltaTime;
	if( (deltaRotation.Yaw != 0) && (!bRotateToDesired || (DesiredRotation.Yaw != NewRotation.Yaw)) )
		NewRotation.Yaw = fixedTurn( NewRotation.Yaw, DesiredRotation.Yaw, deltaRotation.Yaw );
	if( (deltaRotation.Pitch != 0) && (!bRotateToDesired || (DesiredRotation.Pitch != NewRotation.Pitch)) )
		NewRotation.Pitch = fixedTurn( NewRotation.Pitch, DesiredRotation.Pitch, deltaRotation.Pitch );
	if( (deltaRotation.Roll != 0) && (!bRotateToDesired || (DesiredRotation.Roll != NewRotation.Roll)) )
		NewRotation.Roll = fixedTurn( NewRotation.Roll, DesiredRotation.Roll, deltaRotation.Roll );

	if( NewRotation != Rotation )
	{
		FCheckResult Hit(1.f);
		GetLevel()->MoveActor( this, FVector(0,0,0), NewRotation, Hit );
	}

	if( bRotateToDesired && (Rotation == DesiredRotation) && IsProbing(NAME_EndedRotation) )
		eventEndedRotation();
	unguard;
}

/*-----------------------------------------------------------------------------
	Walking.
-----------------------------------------------------------------------------*/

// Moves a pawn along the ground. A pawn that mustn't fall looks ahead for
// ledges and walks along them; one that hits something tries to step up it;
// and after each step the pawn is set down on the floor, or starts to fall.
void APawn::physWalking( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physWalking);
	if( Region.ZoneNumber == 0 )
	{
		if( Role == ROLE_Authority )
			debugf( TEXT("%s fell out of the world!"), GetName() );
		eventFellOutOfWorld();
		return;
	}

	Velocity.Z = 0;
	Acceleration.Z = 0;
	FVector AccelDir;
	if( Acceleration.IsZero() )
		AccelDir = Acceleration;
	else
		AccelDir = Acceleration.SafeNormal();

	calcVelocity( AccelDir, deltaTime, GroundSpeed, Region.Zone->ZoneGroundFriction, 0, 1, 0 );

	FVector DesiredMove = Velocity;
	if( IsA(APlayerPawn::StaticClass()) || (Region.Zone->ZoneVelocity.SizeSquared() > 90000) )
		DesiredMove = DesiredMove + Region.Zone->ZoneVelocity * 25 * deltaTime;
	DesiredMove.Z = 0;

	FVector GravDir = FVector(0,0,-1);
	if( Region.Zone->ZoneGravity.Z > 0 )
		GravDir.Z = 1;
	FVector Down = GravDir * (MaxStepHeight + 2.0);
	FCheckResult Hit(1.f);
	OldLocation = Location;
	bJustTeleported = 0;
	int bCheckedFall = 0;
	int bMustJump = 0;

	FLOAT remainingTime = deltaTime;
	FLOAT timeTick;
	while( (remainingTime > 0.0) && (Iterations < 8) )
	{
		Iterations++;
		if( (remainingTime > 0.05) && (IsA(APlayerPawn::StaticClass())
			|| (DesiredMove.SizeSquared() * remainingTime * remainingTime > 400.f)) )
			timeTick = Min(0.05f, remainingTime * 0.5f);
		else
			timeTick = remainingTime;
		remainingTime -= timeTick;
		FVector Delta = timeTick * DesiredMove;
		FVector subLoc = Location;
		FVector subMove = Delta;
		int bZeroMove = Delta.IsNearlyZero();
		if( bZeroMove )
		{
			remainingTime = 0;
			bHitSlopedWall = 0;
		}
		else
		{
			FVector ForwardCheck = AccelDir * CollisionRadius;
			if( !bAvoidLedges )
				ForwardCheck *= 0.5;
			if( (!IsA(APlayerPawn::StaticClass()) || bIsWalking) && !bCanFly )
			{
				// Is the way clear, and is there ground where it leads?
				FVector Destn = Location + Delta + ForwardCheck;
				GetLevel()->SingleLineCheck( Hit, this, Destn, Location, TRACE_VisBlocking );
				if( Hit.Time == 1.0 )
				{
					FLOAT DesiredDist = Delta.Size();
					FLOAT TestDown = Max( 4 + MaxStepHeight + CollisionHeight, 4 + CollisionHeight + CollisionRadius + DesiredDist );
					GetLevel()->SingleLineCheck( Hit, this, Destn + TestDown * GravDir, Destn, TRACE_VisBlocking );
					FLOAT MaxRadius = Min(14.f, 0.5f * CollisionRadius);
					if( (Hit.Time == 1.0)
						|| ((Hit.Normal.Z > 0.7) && (Hit.Time * TestDown > CollisionHeight + MaxStepHeight + 4)
							&& (Hit.Time * TestDown > CollisionHeight + 4 + appSqrt(1 - Hit.Normal.Z * Hit.Normal.Z) * (CollisionRadius + DesiredDist)/Hit.Normal.Z)) )
						GetLevel()->SingleLineCheck( Hit, this, Destn + GravDir * (MaxStepHeight + 4.0), Destn, TRACE_VisBlocking, FVector(MaxRadius, MaxRadius, CollisionHeight) );
					if( Hit.Time == 1.0 )
					{
						// A ledge. Trace back below it for its direction.
						Destn = Location + DesiredDist * AccelDir + ForwardCheck;
						FVector DesiredDir = Delta/DesiredDist;
						FVector LedgeDown = GravDir * (CollisionHeight + 6.0);
						GetLevel()->SingleLineCheck( Hit, this, Location + LedgeDown - 2 * CollisionRadius * AccelDir,
							Destn + LedgeDown, TRACE_VisBlocking );
						LedgeDown = GravDir * (MaxStepHeight + 6.0);
						FVector LedgeDir;
						int bMoveForward = 0;
						int bGoodMove = 0;
						if( Hit.Time < 1.0 )
						{
							if( bAvoidLedges )
							{
								LedgeDir = Hit.Normal;
								LedgeDir.Z = 0;
								Delta = -1 * DesiredSpeed * GroundSpeed * timeTick * LedgeDir;
								bMoveForward = 0;
								if( bStopAtLedges )
									MoveTimer = -1;
								else
									MoveTimer -= 0.25;
							}
							else
							{
								LedgeDir.X = Hit.Normal.Y;
								LedgeDir.Y = -1 * Hit.Normal.X;
								LedgeDir.Z = 0;
								LedgeDir = LedgeDir.SafeNormal();
								if( (LedgeDir | AccelDir) < 0 )
									LedgeDir *= -1;
								FLOAT DP = (LedgeDir | AccelDir);
								bMoveForward = ( (DP < 0.5) || (bCanJump && (DP < 0.7)) );
								if( DP < 0.7 )
									Delta = Min(0.8f, DesiredSpeed) * GroundSpeed * timeTick * LedgeDir;
								else
									Delta = DesiredSpeed * GroundSpeed * timeTick * LedgeDir;
							}
						}
						else
						{
							Destn = Location + Delta + ForwardCheck;
							LedgeDir.X = DesiredDir.Y;
							LedgeDir.Y = -1 * DesiredDir.X;
							LedgeDir.Z = 0;
							bMoveForward = 1;
							Delta = Min(0.8f, DesiredSpeed) * GroundSpeed * timeTick * LedgeDir;
							Destn = Location + Delta;
							GetLevel()->SingleLineCheck( Hit, this, Destn, Location, TRACE_VisBlocking, GetCylinderExtent() );
							if( Hit.Time == 1.0 )
							{
								GetLevel()->SingleLineCheck( Hit, this, Destn + LedgeDown, Destn, TRACE_VisBlocking, GetCylinderExtent() );
								if( Hit.Time == 1.0 )
									Delta *= -1;
								else
									bGoodMove = 1;
							}
							else
								bGoodMove = 1;
						}
						if( IsA(APlayerPawn::StaticClass()) )
						{
							bMoveForward = 0;
							if( !bGoodMove )
							{
								Destn = Location + Delta + ForwardCheck;
								GetLevel()->SingleLineCheck( Hit, this, Destn, Location, TRACE_VisBlocking, GetCylinderExtent() );
								if( Hit.Time == 1.0 )
									GetLevel()->SingleLineCheck( Hit, this, Destn + LedgeDown, Destn, TRACE_VisBlocking, FVector(MaxRadius, MaxRadius, CollisionHeight) );
								if( Hit.Time == 1.0 )
								{
									Acceleration = FVector(0,0,0);
									Delta = FVector(0,0,0);
								}
							}
						}
						if( bCanJump && bMoveForward )
						{
							if( !IsProbing(NAME_MayFall) )
								Delta = AccelDir * DesiredDist;
							else if( !bCheckedFall )
							{
								bCheckedFall = 1;
								bMoveForward = 0;
								eventMayFall();
								if( bCanJump )
								{
									bMustJump = 1;
									Delta = AccelDir * DesiredDist;
								}
							}
						}
						if( !bCanJump )
						{
							if( bMoveForward )
							{
								// Is there ground a little further on?
								Destn = Location + DesiredDir * (DesiredDist + CollisionRadius);
								GetLevel()->SingleLineCheck( Hit, this, Destn, Location, TRACE_VisBlocking, GetCylinderExtent() );
								if( Hit.Time == 1.0 )
								{
									GetLevel()->SingleLineCheck( Hit, this, Destn + LedgeDown, Destn, TRACE_VisBlocking, GetCylinderExtent() );
									if( Hit.Time < 1.0 )
									{
										Destn = Location + DesiredDir * DesiredDist;
										GetLevel()->SingleLineCheck( Hit, this, Destn + LedgeDown, Destn, TRACE_VisBlocking, GetCylinderExtent() );
									}
								}
								if( Hit.Time < 1.0 )
									Delta = DesiredDir * DesiredDist;
								else
								{
									bMoveForward = 0;
									if( appFrand() < 2 * timeTick )
										MoveTimer = -1;
									else
										MoveTimer -= 0.1;
								}
							}
							if( !bMoveForward && !bGoodMove )
							{
								Destn = Location + Delta + ForwardCheck;
								GetLevel()->SingleLineCheck( Hit, this, Destn, Location, TRACE_VisBlocking, GetCylinderExtent() );
								if( Hit.Time == 1.0 )
									GetLevel()->SingleLineCheck( Hit, this, Destn + LedgeDown, Destn, TRACE_VisBlocking, GetCylinderExtent() );
								else if( (Hit.Normal | DesiredDir) < MinHitWall )
									MoveTimer = -1;
								if( Hit.Time == 1.0 )
								{
									// Nowhere to go: stop, or back off a spot with no footing.
									GetLevel()->SingleLineCheck( Hit, this, Location + LedgeDown, Location, TRACE_VisBlocking, FVector(MaxRadius, MaxRadius, CollisionHeight) );
									remainingTime = 0;
									MoveTimer = -1;
									Acceleration = FVector(0,0,0);
									if( Hit.Time == 1.0 )
										Delta = -1 * GroundSpeed * timeTick * DesiredDir;
									else
										Delta = FVector(0,0,0);
								}
							}
						}
					}
				}
				subMove = Delta;
			}

			// After a sloped wall, slide along the next one instead of climbing it.
			if( bHitSlopedWall )
			{
				FLOAT DesiredDist = Delta.Size();
				FVector DesiredDir = Delta/DesiredDist;
				FVector CheckDir = DesiredDir * Max(30.f, DesiredDist + 4);
				GetLevel()->SingleLineCheck( Hit, this, Location + CheckDir, Location, TRACE_VisBlocking, GetCylinderExtent() );
				bHitSlopedWall = ( (Hit.Time < 1.0) && (Hit.Normal.Z > 0.01) && (Hit.Normal.Z < 0.7) );
				if( bHitSlopedWall )
				{
					Hit.Normal.Z = 0;
					Hit.Normal = Hit.Normal.SafeNormal();
					Delta = (Delta - Hit.Normal * (Delta | Hit.Normal));
				}
				else if( IsA(APlayerPawn::StaticClass()) )
				{
					// Feel ahead, left and right at step height.
					FVector CheckLoc = Location;
					CheckLoc.Z = CheckLoc.Z - CollisionHeight + MaxStepHeight + 4;
					GetLevel()->SingleLineCheck( Hit, this, CheckLoc + 100 * DesiredDir, CheckLoc, TRACE_VisBlocking );
					bHitSlopedWall = ( (Hit.Time < 1.0) && (Hit.Normal.Z > 0.01) && (Hit.Normal.Z < 0.7) );
					if( !bHitSlopedWall )
					{
						FVector LeftDir = FVector(DesiredDir.Y, -1 * DesiredDir.X, 0) + DesiredDir;
						LeftDir = LeftDir.SafeNormal();
						GetLevel()->SingleLineCheck( Hit, this, CheckLoc + 100 * LeftDir, CheckLoc, TRACE_VisBlocking );
						bHitSlopedWall = ( (Hit.Time < 1.0) && (Hit.Normal.Z > 0.01) && (Hit.Normal.Z < 0.7) );
					}
					if( !bHitSlopedWall )
					{
						FVector LeftDir = FVector(-1 * DesiredDir.Y, DesiredDir.X, 0) + DesiredDir;
						LeftDir = LeftDir.SafeNormal();
						GetLevel()->SingleLineCheck( Hit, this, CheckLoc + 100 * LeftDir, CheckLoc, TRACE_VisBlocking );
						bHitSlopedWall = ( (Hit.Time < 1.0) && (Hit.Normal.Z > 0.01) && (Hit.Normal.Z < 0.7) );
					}
				}
				GetLevel()->MoveActor( this, Delta, Rotation, Hit );
			}
			else
			{
				GetLevel()->MoveActor( this, Delta, Rotation, Hit );
				bHitSlopedWall = ( (Hit.Time < 1.0) && (Hit.Normal.Z > 0.01) && (Hit.Normal.Z < 0.7) );
			}

			if( Hit.Time < 1.0 )
			{
				FVector DesiredDir = Delta.SafeNormal();
				stepUp( GravDir, DesiredDir, Delta * (1.0 - Hit.Time), Hit );
				if( Physics == PHYS_Falling )
				{
					// The script made it jump.
					FLOAT DesiredDist = subMove.Size();
					FLOAT ActualDist = (Location - subLoc).Size2D();
					remainingTime += timeTick * (1 - Min(1.f,ActualDist/DesiredDist));
					eventFalling();
					if( Physics == PHYS_Falling )
					{
						if( remainingTime > 0.01 )
							physFalling( remainingTime, Iterations );
					}
					else if( Physics == PHYS_Flying )
					{
						Velocity = FVector(0,0,AirSpeed);
						Acceleration = FVector(0,0,AccelRate);
						if( remainingTime > 0.01 )
							physFlying( remainingTime, Iterations );
					}
					return;
				}
			}

			if( IsA(APawn::StaticClass()) && (Physics == PHYS_Swimming) )
			{
				((APawn*)this)->startSwimming( Velocity, timeTick, remainingTime, Iterations );
				return;
			}
		}

		// Set the pawn down.
		if( bZeroMove )
		{
			FVector Foot = Location - FVector(0,0,CollisionHeight);
			GetLevel()->SingleLineCheck( Hit, this, Foot - FVector(0,0,20), Foot, TRACE_VisBlocking );
			FLOAT FloorDist = Hit.Time * 20;
			bZeroMove = ((Base == Hit.Actor) && (FloorDist <= 4.6) && (FloorDist >= 4.1));
		}
		if( !bZeroMove )
		{
			GetLevel()->SingleLineCheck( Hit, this, Location + Down, Location, TRACE_ProjTargets, GetCylinderExtent() );
			FLOAT FloorDist = Hit.Time * (MaxStepHeight + 2.0);
			if( Hit.Time < 1.0 && (Hit.Actor != Base || FloorDist > 2.4) )
			{
				GetLevel()->MoveActor( this, Down, Rotation, Hit );
				if( Hit.Actor != Base )
					SetBase( Hit.Actor );
				if( IsA(APawn::StaticClass()) && (Physics == PHYS_Swimming) )
				{
					((APawn*)this)->startSwimming( Velocity, timeTick, remainingTime, Iterations );
					return;
				}
			}
			else if( FloorDist < 1.9 )
			{
				FVector realNorm = Hit.Normal;
				GetLevel()->MoveActor( this, FVector(0,0,2.1 - FloorDist), Rotation, Hit );
				Hit.Time = 0;
				Hit.Normal = realNorm;
			}

			if( !bMustJump && Hit.Time < 1.0 && Hit.Normal.Z >= 0.7 )
			{
				// Slide down slippery slopes.
				if( (Hit.Normal.Z < 1.0) && ((Hit.Normal.Z * Region.Zone->ZoneGroundFriction) < 3.3) )
				{
					FVector Slide = (deltaTime * Region.Zone->ZoneGravity/(2 * Max(0.5f, Region.Zone->ZoneGroundFriction))) * deltaTime;
					Delta = Slide - Hit.Normal * (Slide | Hit.Normal);
					if( (Delta | Slide) >= 0 )
						GetLevel()->MoveActor( this, Delta, Rotation, Hit );
					if( IsA(APawn::StaticClass()) && (Physics == PHYS_Swimming) )
					{
						((APawn*)this)->startSwimming( Velocity, timeTick, remainingTime, Iterations );
						return;
					}
				}
			}
			else
			{
				if( !bMustJump && bCanJump && !bCheckedFall && IsProbing(NAME_MayFall) )
				{
					bCheckedFall = 1;
					eventMayFall();
				}
				if( !bMustJump && (!bCanJump || bIsWalking) )
				{
					// It may not fall: back to where the tick began.
					Velocity = FVector(0,0,0);
					Acceleration = FVector(0,0,0);
					GetLevel()->FarMoveActor( this, OldLocation, 0, 0 );
					MoveTimer = -1;
					return;
				}
				else
				{
					if( Hit.Time < 1.0 )
						bHitSlopedWall = 1;
					FLOAT DesiredDist = subMove.Size();
					FLOAT ActualDist = (Location - subLoc).Size2D();
					if( DesiredDist == 0 )
						remainingTime = 0;
					else
						remainingTime += timeTick * (1 - Min(1.f,ActualDist/DesiredDist));
					Velocity.Z = 0;
					eventFalling();
					if( Physics == PHYS_Walking )
						setPhysics( PHYS_Falling );
					if( !bMustJump && (Physics == PHYS_Falling) )
					{
						FLOAT velZ = Velocity.Z;
						if( !bJustTeleported && (deltaTime > remainingTime) )
							Velocity = (Location - OldLocation)/(deltaTime - remainingTime);
						Velocity.Z = velZ;
						if( remainingTime > 0.01 )
							physFalling( remainingTime, Iterations );
						return;
					}
					else
					{
						Delta = remainingTime * DesiredMove;
						GetLevel()->MoveActor( this, Delta, Rotation, Hit );
						remainingTime = 0;
					}
				}
			}
		}
	}

	// The velocity is what the move came to.
	if( !bJustTeleported )
		Velocity = (Location - OldLocation) / deltaTime;
	Velocity.Z = 0;
	unguard;
}

// Works out a pawn's velocity from its acceleration, friction and top speed.
// Fluid friction also slows it along its way, a brake stops it when it
// doesn't accelerate, and a buoyant pawn feels only part of gravity.
void APawn::calcVelocity( FVector AccelDir, FLOAT deltaTime, FLOAT maxSpeed, FLOAT friction, INT bFluid, INT bBrake, INT bBuoyant )
{
	guard(APawn::calcVelocity);
	FLOAT effectiveFriction = Max((FLOAT)bFluid,friction);
	INT bWalkingPlayer = ( IsA(APlayerPawn::StaticClass()) && bIsWalking );
	if( bBrake && Acceleration.IsZero() )
	{
		// In small steps, so that slow machines brake alike.
		FVector OldVel = Velocity;
		FVector SumVel = FVector(0,0,0);
		FLOAT RemainingTime = deltaTime;
		while( RemainingTime > 0.03 )
		{
			Velocity = Velocity - (2 * Velocity) * 0.03f * effectiveFriction;
			if( (Velocity | OldVel) > 0 )
				SumVel += 0.03f * Velocity/deltaTime;
			RemainingTime -= 0.03;
		}
		Velocity = Velocity - (2 * Velocity) * RemainingTime * effectiveFriction;
		if( (Velocity | OldVel) > 0 )
			SumVel += RemainingTime * Velocity/deltaTime;
		Velocity = SumVel;
		if( ((OldVel | Velocity) < 0.0)
			|| (Velocity.SizeSquared() < 100) )
			Velocity = FVector(0,0,0);
	}
	else
	{
		FLOAT VelSize = Velocity.Size();
		if( bWalkingPlayer )
		{
			if( Acceleration.SizeSquared() > 0.09 * AccelRate * AccelRate )
				Acceleration = AccelDir * AccelRate * 0.3f;
		}
		else if( Acceleration.SizeSquared() > AccelRate * AccelRate )
			Acceleration = AccelDir * AccelRate;
		Velocity = Velocity - (Velocity - AccelDir * VelSize) * deltaTime * effectiveFriction;
	}

	Velocity = Velocity * (1 - bFluid * friction * deltaTime) + Acceleration * deltaTime;

	if( !IsA(APlayerPawn::StaticClass()) )
		maxSpeed *= DesiredSpeed;

	if( bBuoyant )
		Velocity = Velocity + Region.Zone->ZoneGravity * deltaTime * (1.0 - Buoyancy/Mass);

	if( bWalkingPlayer && (Velocity.SizeSquared() > 0.09 * maxSpeed * maxSpeed) )
	{
		FLOAT speed = Velocity.Size();
		Velocity = Velocity/speed;
		Velocity *= Max(0.3f * maxSpeed, speed * (1 - deltaTime * 2 * effectiveFriction));
	}
	else if( Velocity.SizeSquared() > maxSpeed * maxSpeed )
	{
		Velocity = Velocity.SafeNormal();
		Velocity *= maxSpeed;
	}
	unguard;
}

// Tries to get past an obstacle by moving up, on and down again, sliding
// along walls; goes back if that ends on a slope too steep to stand on.
void APawn::stepUp( FVector GravDir, FVector DesiredDir, FVector Delta, FCheckResult &Hit )
{
	guard(APawn::stepUp);
	FVector Down = GravDir * MaxStepHeight;
	FVector Up = -1 * Down;
	GetLevel()->MoveActor( this, Up, Rotation, Hit );
	GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	FLOAT StepTime = Hit.Time;
	if( Hit.Time < 1.0 )
	{
		if( (Abs(Hit.Normal.Z) < 0.2) && (Hit.Time * Delta.SizeSquared() > 144.0) )
		{
			// Came a way, so step up again.
			stepUp( GravDir, DesiredDir, Delta * (1 - Hit.Time), Hit );
			if( Physics == PHYS_Falling )
				return;
		}
		else
		{
			processHitWall( Hit.Normal, Hit.Actor );
			FVector OriginalDelta = Delta;
			FVector OldHitNormal = Hit.Normal;
			Delta = (OriginalDelta - Hit.Normal * (OriginalDelta | Hit.Normal)) * (1.0 - Hit.Time);
			if( (Delta | OriginalDelta) >= 0 )
			{
				GetLevel()->MoveActor( this, Delta, Rotation, Hit );
				if( Hit.Time < 1.0 )
				{
					processHitWall( Hit.Normal, Hit.Actor );
					if( Physics == PHYS_Falling )
						return;
					TwoWallAdjust( DesiredDir, Delta, Hit.Normal, OldHitNormal, Hit.Time );
					GetLevel()->MoveActor( this, Delta, Rotation, Hit );
				}
			}
		}
	}

	GetLevel()->MoveActor( this, Down, Rotation, Hit );
	if( (Hit.Time < 1.0) && (Hit.Normal.Z < 0.75) )
	{
		GetLevel()->MoveActor( this, -Delta * StepTime, Rotation, Hit );
		GetLevel()->MoveActor( this, Down, Rotation, Hit );
		if( Hit.Time < 1.0 )
			processHitWall( Hit.Normal, Hit.Actor );
	}
	Delta = (Down - Hit.Normal * (Down | Hit.Normal)) * (1.0 - Hit.Time);
	if( (Delta | Down) >= 0 )
		GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	unguard;
}

// Tells the script about a wall, unless a pawn only brushes against it.
void AActor::processHitWall( FVector HitNormal, AActor *HitActor )
{
	guard(AActor::processHitWall);
	if( !HitActor || HitActor->IsA(APawn::StaticClass()) )
		return;
	if( IsA(APawn::StaticClass()) )
	{
		if( Acceleration.IsZero() )
			return;
		FVector Dir = (((APawn*)this)->Destination - Location).SafeNormal();
		if( Physics == PHYS_Walking )
		{
			HitNormal.Z = 0;
			Dir.Z = 0;
		}
		if( ((APawn*)this)->MinHitWall < (Dir | HitNormal) )
			return;
		if( !IsProbing(NAME_HitWall) && (Physics != PHYS_Falling) )
		{
			((APawn*)this)->MoveTimer = -1;
			((APawn*)this)->bFromWall = 1;
			return;
		}
	}
	else if( !IsProbing(NAME_HitWall) )
		return;
	eventHitWall( HitNormal, HitActor );
	unguard;
}

/*-----------------------------------------------------------------------------
	Falling.
-----------------------------------------------------------------------------*/

#ifdef _MSC_VER
#pragma DISABLE_OPTIMIZATION
#endif

// Ends a fall. The landing may be refused: by a zone that bounces things
// back, for a pawn where there is no floor (and somewhere near is free), and
// for a decoration that stands on an edge or a slope.
void AActor::processLanded( FVector HitNormal, AActor *HitActor, FLOAT remainingTime, INT Iterations )
{
	guard(AActor::processLanded);
	if( !bIsPawn && Region.Zone->bBounceVelocity && (Region.Zone->ZoneVelocity != FVector(0,0,0)) )
	{
		Velocity = Region.Zone->ZoneVelocity + FVector(0,0,80);
		return;
	}
	if( IsA(APawn::StaticClass()) )
	{
		FCheckResult Hit(1.f);
		GetLevel()->SingleLineCheck( Hit, this, Location - FVector(0,0,0.2 * CollisionRadius + 8.0),
			Location, TRACE_ProjTargets, 0.9f * GetCylinderExtent() );
		if( Hit.Time == 1.0 )
		{
			FVector Adjusted = Location;
			if( GetLevel()->FindSpot( 1.1f * GetCylinderExtent(), Adjusted, 0, 0 ) && (Adjusted != Location) )
			{
				GetLevel()->FarMoveActor( this, Adjusted, 0, 0 );
				Velocity.X += appFrand() * 60 - 30;
				Velocity.Y += appFrand() * 60 - 30;
				return;
			}
		}
	}
	else if( IsA(ADecoration::StaticClass()) )
	{
		if( ((ADecoration*)this)->numLandings < 5 )
		{
			// Is there ground below?
			FCheckResult Hit(1.f);
			GetLevel()->SingleLineCheck( Hit, this, Location - FVector(0,0,(CollisionHeight + CollisionRadius + 8)),
				Location - FVector(0,0,(0.8 * CollisionHeight)), TRACE_ProjTargets );
			if( !Hit.Actor )
			{
				// Which quarters of the cylinder stand on something?
				FVector partExtent = 0.5 * GetCylinderExtent();
				partExtent.Z *= 2;
				int bQuad1 = GetLevel()->SingleLineCheck( Hit, this, Location + FVector(0.5 * CollisionRadius, 0.5 * CollisionRadius, -8),
					Location + FVector(0.5 * CollisionRadius, 0.5 * CollisionRadius, 0), TRACE_ProjTargets, partExtent );
				int bQuad2 = GetLevel()->SingleLineCheck( Hit, this, Location + FVector(-0.5 * CollisionRadius, 0.5 * CollisionRadius, -8),
					Location + FVector(-0.5 * CollisionRadius, 0.5 * CollisionRadius, 0), TRACE_ProjTargets, partExtent );
				int bQuad3 = GetLevel()->SingleLineCheck( Hit, this, Location + FVector(-0.5 * CollisionRadius, -0.5 * CollisionRadius, -8),
					Location + FVector(-0.5 * CollisionRadius, -0.5 * CollisionRadius, 0), TRACE_ProjTargets, partExtent );
				int bQuad4 = GetLevel()->SingleLineCheck( Hit, this, Location + FVector(0.5 * CollisionRadius, -0.5 * CollisionRadius, -8),
					Location + FVector(0.5 * CollisionRadius, -0.5 * CollisionRadius, 0), TRACE_ProjTargets, partExtent );
				if( (bQuad1 + bQuad2 + bQuad3 + bQuad4 > 1) && !(bQuad1 + bQuad3 == 0) && !(bQuad2 + bQuad4 == 0) )
				{
					((ADecoration*)this)->numLandings++;
					Velocity = 2 * Clamp( -1.f * Velocity.Z, 30.f, 30.f + CollisionRadius ) *
						FVector((FLOAT)(bQuad1 + bQuad4 - bQuad2 - bQuad3), (FLOAT)(bQuad1 + bQuad2 - bQuad3 - bQuad4), 0.5);
					return;
				}
			}
			if( IsA(ACarcass::StaticClass()) && (HitNormal.Z < 0.9) && ((ACarcass*)this)->bSlidingCarcass )
			{
				if( appFrand() < 0.2 )
					((ADecoration*)this)->numLandings++;
				Velocity = HitNormal * 120;
				Velocity.Z = 70;
				return;
			}
			((ADecoration*)this)->numLandings = 0;
		}
		else
			((ADecoration*)this)->numLandings = 0;
	}

	eventLanded( HitNormal );
	if( Physics == PHYS_Falling )
	{
		if( IsA(APawn::StaticClass()) )
			setPhysics( PHYS_Walking, HitActor );
		else
		{
			setPhysics( PHYS_None, HitActor );
			Velocity = FVector(0,0,0);
		}
	}
	if( (Physics == PHYS_Walking) && IsA(APawn::StaticClass()) )
	{
		Acceleration = Acceleration.SafeNormal();
		if( remainingTime > 0.01 )
			((APawn*)this)->physWalking( remainingTime, Iterations );
	}
	unguard;
}

#ifdef _MSC_VER
#pragma ENABLE_OPTIMIZATION
#endif

void AActor::physFalling( FLOAT deltaTime, INT Iterations )
{
	guard(AActor::physFalling);
	APawn *ThisPawn = IsA(APawn::StaticClass()) ? (APawn*)this : NULL;
	if( Region.ZoneNumber == 0 )
	{
		if( (Role == ROLE_Authority)
			&& (IsA(AInventory::StaticClass()) || IsA(ADecoration::StaticClass()) || IsA(APawn::StaticClass())) )
			debugf( TEXT("%s fell out of the world!"), GetName() );
		eventFellOutOfWorld();
		return;
	}

	// If set, the most speed along the ground air control may give.
	FLOAT BoundSpeed = 0;
	FVector RealAcceleration = Acceleration;
	if( ThisPawn )
	{
		// No air control up a slope.
		FLOAT AirControl = ThisPawn->AirControl;
		if( AirControl > 0.15f )
		{
			FVector TestWalk = ( AirControl * ThisPawn->AccelRate * Acceleration.SafeNormal() + Velocity ) * deltaTime;
			TestWalk.Z = 0;
			FCheckResult Hit(1.f);
			GetLevel()->SingleLineCheck( Hit, this, Location + TestWalk, Location, TRACE_VisBlocking, FVector( CollisionRadius, CollisionRadius, CollisionHeight ) );
			if( Hit.Actor != NULL )
				AirControl = 0.05f;
		}

		FLOAT maxAccel = ThisPawn->AccelRate * AirControl;
		FVector Velocity2D = Velocity;
		Velocity2D.Z = 0;
		Acceleration.Z = 0;
		FLOAT speed2d = Velocity2D.Size2D();
		if( speed2d < 10.0 )
			maxAccel = maxAccel + (10 - speed2d)/deltaTime;
		else if( speed2d >= ThisPawn->GroundSpeed )
		{
			if( AirControl <= 0.05f )
				maxAccel = 1.f;
			else
				BoundSpeed = speed2d;
		}

		if( Acceleration.SizeSquared() > maxAccel * maxAccel )
		{
			Acceleration = Acceleration.SafeNormal();
			Acceleration = Acceleration * maxAccel;
		}
	}
	FLOAT remainingTime = deltaTime;
	FLOAT timeTick = 0.1f;
	int numBounces = 0;
	FCheckResult Hit(1.f);
	int AdjustApex = 0;

	while( (remainingTime > 0.0) && (Iterations < 8) )
	{
		Iterations++;
		if( remainingTime > 0.1 )
			timeTick = Min(0.1f, remainingTime * 0.5f);
		else
			timeTick = remainingTime;

		remainingTime -= timeTick;
		OldLocation = Location;
		bJustTeleported = 0;

		// The average velocity over the tick.
		FVector OldVelocity = Velocity;
		if( !Region.Zone->bWaterZone )
		{
			if( IsA(ADecoration::StaticClass()) && ((ADecoration*)this)->bBobbing )
				Velocity = OldVelocity + 0.5 * (Acceleration + 0.5 * Region.Zone->ZoneGravity) * timeTick;
			else if( IsA(APlayerPawn::StaticClass()) && ((APawn*)this)->FootRegion.Zone->bWaterZone && (OldVelocity.Z < 0) )
				Velocity = OldVelocity * (1 - ((APawn*)this)->FootRegion.Zone->ZoneFluidFriction * timeTick)
					+ 0.5 * (Acceleration + Region.Zone->ZoneGravity) * timeTick;
			else
				Velocity = OldVelocity + 0.5 * (Acceleration + Region.Zone->ZoneGravity) * timeTick;
		}
		else
			Velocity = OldVelocity * (1 - 2 * Region.Zone->ZoneFluidFriction * timeTick)
				+ 0.5 * (Acceleration + Region.Zone->ZoneGravity * (1.0 - Buoyancy/Max(1.f,Mass))) * timeTick;

		if( !AdjustApex && ((OldVelocity.Z > 0) != (Velocity.Z > 0))
			&& (Abs(OldVelocity.Z) > 5) && (Abs(Velocity.Z) > 5) )
		{
			// Stop at the top, for an even arc.
			AdjustApex = 1;
			FLOAT part = Abs(OldVelocity.Z)/(Abs(OldVelocity.Z) + Abs(Velocity.Z));
			if( (part * timeTick > 0.015) && ((1 - part) * timeTick > 0.015) )
			{
				remainingTime = remainingTime + timeTick * (1 - part);
				timeTick = timeTick * part;
				if( !Region.Zone->bWaterZone )
				{
					if( IsA(ADecoration::StaticClass()) && ((ADecoration*)this)->bBobbing )
						Velocity = OldVelocity + 0.5 * (Acceleration + 0.5 * Region.Zone->ZoneGravity) * timeTick;
					else if( IsA(APlayerPawn::StaticClass()) && ((APawn*)this)->FootRegion.Zone->bWaterZone && (OldVelocity.Z < 0) )
						Velocity = OldVelocity * (1 - ((APawn*)this)->FootRegion.Zone->ZoneFluidFriction * timeTick)
							+ 0.5 * (Acceleration + Region.Zone->ZoneGravity) * timeTick;
					else
						Velocity = OldVelocity + 0.5 * (Acceleration + Region.Zone->ZoneGravity) * timeTick;
				}
				else
					Velocity = OldVelocity * (1 - 2 * Region.Zone->ZoneFluidFriction * timeTick)
						+ 0.5 * (Acceleration + Region.Zone->ZoneGravity * (1.0 - Buoyancy/Max(1.f,Mass))) * timeTick;
			}
		}
		else
			AdjustApex = 0;

		if( BoundSpeed != 0 )
		{
			FVector Vel2D = Velocity;
			Vel2D.Z = 0;
			if( Vel2D.SizeSquared() > BoundSpeed * BoundSpeed )
			{
				Vel2D = Vel2D.SafeNormal();
				Vel2D = Vel2D * BoundSpeed;
				Vel2D.Z = Velocity.Z;
				Velocity = Vel2D;
			}
		}

		FVector ZoneVel = FVector(0,0,0);
		if( !bIsPawn || IsA(APlayerPawn::StaticClass()) || (Region.Zone->ZoneVelocity.SizeSquared() > 40000) )
			ZoneVel = Region.Zone->ZoneVelocity;
		FVector Adjusted = (Velocity + ZoneVel) * timeTick;
		GetLevel()->MoveActor( this, Adjusted, Rotation, Hit );
		if( bDeleteMe )
			return;
		else if( ThisPawn && (Physics == PHYS_Swimming) )
		{
			remainingTime = remainingTime + timeTick * (1.0 - Hit.Time);
			ThisPawn->startSwimming( OldVelocity, timeTick, remainingTime, Iterations );
			return;
		}
		else if( Hit.Time < 1.0 )
		{
			if( Hit.Actor->IsA(APlayerPawn::StaticClass()) && IsA(ADecoration::StaticClass()) )
				((ADecoration*)this)->numLandings = Max(0, ((ADecoration*)this)->numLandings - 1);
			if( bBounce )
			{
				eventHitWall( Hit.Normal, Hit.Actor );
				if( Physics == PHYS_None )
					return;
				else if( numBounces < 2 )
					remainingTime += timeTick * (1.0 - Hit.Time);
				numBounces++;
			}
			else
			{
				if( Hit.Normal.Z > 0.7 )
				{
					remainingTime += timeTick * (1.0 - Hit.Time);
					if( !bJustTeleported && (Hit.Time > 0.1) && (Hit.Time * timeTick > 0.003f) )
						Velocity = (Location - OldLocation)/(timeTick * Hit.Time);
					processLanded( Hit.Normal, Hit.Actor, remainingTime, Iterations );
					return;
				}
				else
				{
					// Slide along the wall.
					processHitWall( Hit.Normal, Hit.Actor );
					FVector OldHitNormal = Hit.Normal;
					FVector Delta = (Adjusted - Hit.Normal * (Adjusted | Hit.Normal)) * (1.0 - Hit.Time);
					if( (Delta | Adjusted) >= 0 )
					{
						GetLevel()->MoveActor( this, Delta, Rotation, Hit );
						if( Hit.Time < 1.0 )
						{
							if( Hit.Normal.Z > 0.7 )
							{
								remainingTime = 0;
								processLanded( Hit.Normal, Hit.Actor, remainingTime, Iterations );
								return;
							}
							else
								processHitWall( Hit.Normal, Hit.Actor );

							FVector DesiredDir = Adjusted.SafeNormal();
							TwoWallAdjust( DesiredDir, Delta, Hit.Normal, OldHitNormal, Hit.Time );
							int bDitch = ( (OldHitNormal.Z > 0) && (Hit.Normal.Z > 0) && (Delta.Z == 0) && ((Hit.Normal | OldHitNormal) < 0) );
							GetLevel()->MoveActor( this, Delta, Rotation, Hit );
							if( bDitch || (Hit.Normal.Z > 0.7) )
							{
								remainingTime = 0;
								processLanded( Hit.Normal, Hit.Actor, remainingTime, Iterations );
								return;
							}
						}
					}
					FLOAT OldZ = OldVelocity.Z;
					OldVelocity = (Location - OldLocation)/timeTick;
					OldVelocity.Z = OldZ;
				}
			}
		}

		if( !bBounce && !bJustTeleported )
		{
			// From the average velocity of the tick to that at its end.
			Velocity = (Location - OldLocation)/timeTick - ZoneVel;
			if( (Velocity.Z < OldVelocity.Z) || (OldVelocity.Z >= 0) )
				Velocity = 2 * Velocity - OldVelocity;
			if( Velocity.SizeSquared() > Region.Zone->ZoneTerminalVelocity * Region.Zone->ZoneTerminalVelocity )
			{
				Velocity = Velocity.SafeNormal();
				Velocity *= Region.Zone->ZoneTerminalVelocity;
			}
		}
	}

	Acceleration = RealAcceleration;
	unguard;
}

/*-----------------------------------------------------------------------------
	Swimming and flying.
-----------------------------------------------------------------------------*/

// The pawn has fallen into water: puts it at the surface and has it swim for
// the rest of the tick.
void APawn::startSwimming( FVector OldVelocity, FLOAT timeTick, FLOAT remainingTime, INT Iterations )
{
	guard(APawn::startSwimming);
	FVector End = Location;
	findWaterLine( OldLocation, End );
	FLOAT waterTime = 0;
	if( End != Location )
	{
		waterTime = timeTick * (End - Location).Size()/(Location - OldLocation).Size();
		remainingTime += waterTime;
		FCheckResult Hit(1.f);
		GetLevel()->MoveActor( this, End - Location, Rotation, Hit );
	}
	if( !bBounce && !bJustTeleported )
	{
		Velocity = (Location - OldLocation)/(timeTick - waterTime);
		Velocity = 2 * Velocity - OldVelocity;
		if( Velocity.SizeSquared() > 16000000.0 )
		{
			Velocity = Velocity.SafeNormal();
			Velocity *= 4000;
		}
	}
	if( (Velocity.Z > -160) && (Velocity.Z < 0) )
		Velocity.Z = -80.0 - Velocity.Size2D() * 0.7;
	if( remainingTime > 0.01 )
		physSwimming( remainingTime, Iterations );
	unguard;
}

void APawn::physFlying( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physFlying);
	FVector AccelDir;
	if( bCollideWorld && (Region.ZoneNumber == 0) )
	{
		debugf( TEXT("%s flew out of the world!"), GetName() );
		if( !bIsPlayer )
			GetLevel()->DestroyActor( this );
		return;
	}
	if( Acceleration.IsZero() )
		AccelDir = Acceleration;
	else
		AccelDir = Acceleration.SafeNormal();

	calcVelocity( AccelDir, deltaTime, AirSpeed, Region.Zone->ZoneFluidFriction, 1, 0, 0 );

	Iterations++;
	OldLocation = Location;
	bJustTeleported = 0;
	FVector ZoneVel;
	if( IsA(APlayerPawn::StaticClass()) || (Region.Zone->ZoneVelocity.SizeSquared() > 90000) )
		ZoneVel = Region.Zone->ZoneVelocity;
	else
		ZoneVel = FVector(0,0,0);
	FVector Adjusted = (Velocity + ZoneVel) * deltaTime;
	FCheckResult Hit(1.f);
	GetLevel()->MoveActor( this, Adjusted, Rotation, Hit );
	if( Hit.Time < 1.0 )
	{
		FVector GravDir = FVector(0,0,-1);
		if( Region.Zone->ZoneGravity.Z > 0 )
			GravDir.Z = 1;
		FVector DesiredDir = Adjusted.SafeNormal();
		FVector VelDir = Velocity.SafeNormal();
		FLOAT UpDown = GravDir | VelDir;
		if( (Abs(Hit.Normal.Z) < 0.2) && (UpDown < 0.5) && (UpDown > -0.2) )
		{
			FLOAT stepZ = Location.Z;
			stepUp( GravDir, DesiredDir, Adjusted * (1.0 - Hit.Time), Hit );
			OldLocation.Z = Location.Z + (OldLocation.Z - stepZ);
		}
		else
		{
			processHitWall( Hit.Normal, Hit.Actor );
			FVector OldHitNormal = Hit.Normal;
			FVector Delta = (Adjusted - Hit.Normal * (Adjusted | Hit.Normal)) * (1.0 - Hit.Time);
			if( (Delta | Adjusted) >= 0 )
			{
				GetLevel()->MoveActor( this, Delta, Rotation, Hit );
				if( Hit.Time < 1.0 )
				{
					processHitWall( Hit.Normal, Hit.Actor );
					TwoWallAdjust( DesiredDir, Delta, Hit.Normal, OldHitNormal, Hit.Time );
					GetLevel()->MoveActor( this, Delta, Rotation, Hit );
				}
			}
		}
	}
	if( !bJustTeleported )
		Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

/*-----------------------------------------------------------------------------
	Rolling.
-----------------------------------------------------------------------------*/

void AActor::physRolling( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physRolling);
	checkSlow(Physics==PHYS_Rolling);
	FVector VelDir = Velocity.SafeNormal();
	FVector AccelDir = Acceleration.SafeNormal();
	Velocity = Velocity - (VelDir - AccelDir) * Velocity.Size()
		* deltaTime * Region.Zone->ZoneGroundFriction;
	Velocity = Velocity * (1 - Region.Zone->ZoneFluidFriction * deltaTime) + Acceleration * deltaTime;
	FVector DesiredMove = Velocity + Region.Zone->ZoneVelocity;
	OldLocation = Location;
	bJustTeleported = 0;

	FLOAT remainingTime = deltaTime;
	FLOAT timeTick = 0.1f;
	FVector GravDir = FVector(0,0,-1);
	if( Region.Zone->ZoneGravity.Z > 0 )
		GravDir.Z = 1;
	FVector Down = GravDir * 16;
	FCheckResult Hit(1.f);
	int numBounces = 0;
	while( (remainingTime > 0.0) && (Iterations < 8) )
	{
		Iterations++;
		if( remainingTime > 0.1 )
			timeTick = Min(0.1f, remainingTime * 0.5f);
		else
			timeTick = remainingTime;
		remainingTime -= timeTick;
		FVector Delta = timeTick * DesiredMove;
		FVector SubMove = Delta;
		FVector SubLoc = Location;
		if( !Delta.IsNearlyZero() )
		{
			GetLevel()->MoveActor( this, Delta, Rotation, Hit );
			if( Hit.Time < 1.0 )
			{
				eventHitWall( Hit.Normal, Hit.Actor );
				if( bBounce )
				{
					if( numBounces < 2 )
						remainingTime += timeTick * (1.0 - Hit.Time);
					numBounces++;
				}
				else
				{
					FVector OriginalDelta = Delta;
					FVector OldHitNormal = Hit.Normal;
					Delta = (Delta - Hit.Normal * (Delta | Hit.Normal)) * (1.0 - Hit.Time);
					if( (Delta | OriginalDelta) >= 0 )
					{
						GetLevel()->MoveActor( this, Delta, Rotation, Hit );
						if( Hit.Time < 1.0 )
						{
							eventHitWall( Hit.Normal, Hit.Actor );
							FVector DesiredDir = DesiredMove.SafeNormal();
							TwoWallAdjust( DesiredDir, Delta, Hit.Normal, OldHitNormal, Hit.Time );
							GetLevel()->MoveActor( this, Delta, Rotation, Hit );
						}
					}
				}
			}
		}

		// Down to the floor, and down slippery slopes.
		GetLevel()->MoveActor( this, Down, Rotation, Hit );
		FLOAT DropTime = Hit.Time;
		FLOAT DropHitZ = Hit.Normal.Z;
		if( DropTime < 1.0 )
		{
			if( (Hit.Normal.Z < 1.0) && ((Hit.Normal.Z * Region.Zone->ZoneGroundFriction) < 3.3) )
			{
				FVector Slide = (deltaTime * Region.Zone->ZoneGravity/(2 * Max(0.5f, Region.Zone->ZoneGroundFriction))) * deltaTime;
				Delta = Slide - Hit.Normal * (Slide | Hit.Normal);
				if( (Delta | Slide) >= 0 )
				{
					GetLevel()->MoveActor( this, Delta, Rotation, Hit );
					DropHitZ = Max(DropHitZ, Hit.Normal.Z);
				}
			}
		}

		if( (DropTime == 1.0) || (DropHitZ < 0.7) )
		{
			// No floor there.
			FVector AdjustUp = -1 * (Down * DropTime);
			GetLevel()->MoveActor( this, AdjustUp, Rotation, Hit );
			FLOAT DesiredDist = SubMove.Size();
			FLOAT ActualDist = (Location - SubLoc).Size2D();
			remainingTime += timeTick * (1 - Min(1.f,ActualDist/DesiredDist));
			eventFalling();
			if( Physics == PHYS_Rolling )
				setPhysics( PHYS_Falling );
			if( Physics == PHYS_Falling )
			{
				if( !bJustTeleported && (deltaTime > remainingTime) )
					Velocity = (Location - OldLocation)/(deltaTime - remainingTime);
				Velocity.Z = 0;
				if( remainingTime > 0.005 )
					physFalling( remainingTime, Iterations );
				return;
			}
			else
			{
				Delta = remainingTime * DesiredMove;
				GetLevel()->MoveActor( this, Delta, Rotation, Hit );
			}
		}
		else if( Hit.Actor != Base )
			SetBase( Hit.Actor );
	}
	if( !bJustTeleported )
		Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

/*-----------------------------------------------------------------------------
	Spiders.
-----------------------------------------------------------------------------*/

// Looks for a floor within step height in a direction (which points away from
// the floor).
inline int APawn::checkFloor( FVector Dir, FCheckResult &Hit )
{
	guardSlow(APawn::checkFloor);
	GetLevel()->SingleLineCheck( Hit, 0, Location - MaxStepHeight * Dir, Location, TRACE_VisBlocking, GetCylinderExtent() );
	if( Hit.Time < 1.0 )
	{
		Floor = Hit.Normal;
		return 1;
	}
	return 0;
	unguardSlow;
}

// Finds a spider another surface to walk on, or has it fall.
int APawn::findNewFloor( FVector OldLocation, FLOAT deltaTime, FLOAT remainingTime, INT Iterations )
{
	guard(APawn::findNewFloor);
	FCheckResult Hit(1.f);
	if( checkFloor( FVector(0,0,1), Hit ) )
		return 1;
	if( checkFloor( FVector(0,1,0), Hit ) )
		return 1;
	if( checkFloor( FVector(0,-1,0), Hit ) )
		return 1;
	if( checkFloor( FVector(1,0,0), Hit ) )
		return 1;
	if( checkFloor( FVector(-1,0,0), Hit ) )
		return 1;

	eventFalling();
	if( Physics == PHYS_Spider )
		setPhysics( PHYS_Falling );
	if( Physics == PHYS_Falling )
	{
		FLOAT velZ = Velocity.Z;
		if( !bJustTeleported && (deltaTime > remainingTime) )
			Velocity = (Location - OldLocation)/(deltaTime - remainingTime);
		Velocity.Z = velZ;
		if( remainingTime > 0.005 )
			physFalling( remainingTime, Iterations );
	}
	return 0;
	unguard;
}

// Walks a pawn on floors, walls and ceilings.
void APawn::physSpider( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physSpider);
	FVector AccelDir;
	if( Acceleration.IsZero() )
	{
		AccelDir = Acceleration;
		FVector OldVel = Velocity;
		Velocity = Velocity - (2 * Velocity) * deltaTime * Region.Zone->ZoneGroundFriction;
		if( (OldVel | Velocity) < 0.0 )
			Velocity = Acceleration;
	}
	else
	{
		AccelDir = Acceleration.SafeNormal();
		FLOAT VelSize = Velocity.Size();
		if( Acceleration.SizeSquared() > AccelRate * AccelRate )
			Acceleration = AccelDir * AccelRate;
		Velocity = Velocity - (Velocity - AccelDir * VelSize) * deltaTime * Region.Zone->ZoneGroundFriction;
	}

	Velocity = Velocity + Acceleration * deltaTime;
	FLOAT maxSpeed = GroundSpeed * DesiredSpeed;
	Iterations++;
	if( Velocity.SizeSquared() > maxSpeed * maxSpeed )
	{
		Velocity = Velocity.SafeNormal();
		Velocity *= maxSpeed;
	}
	FVector ZoneVel;
	if( Region.Zone->ZoneVelocity.SizeSquared() > 90000 )
		ZoneVel = Region.Zone->ZoneVelocity;
	else
		ZoneVel = FVector(0,0,0);
	FVector DesiredMove = Velocity + ZoneVel;
	FLOAT MoveSize = DesiredMove.Size();
	FVector DesiredDir = DesiredMove/MoveSize;

	// The floor may be gone.
	int bFindNewFloor = Floor.IsNearlyZero();
	FCheckResult Hit(1.f);
	FVector GravDir = -1 * Floor;
	FVector Down = GravDir * (MaxStepHeight + 4.0);
	DesiredRotation = Rotation;
	if( !bFindNewFloor )
	{
		GetLevel()->SingleLineCheck( Hit, 0, Location + Down, Location, TRACE_VisBlocking, GetCylinderExtent() );
		bFindNewFloor = (Hit.Time == 1.0);
	}
	if( bFindNewFloor )
	{
		if( !findNewFloor( Location, deltaTime, deltaTime, Iterations ) )
			return;
		else
		{
			GravDir = -1 * Floor;
			Down = GravDir * (MaxStepHeight + 4.0);
		}
	}

	DesiredRotation = Floor.Rotation();
	DesiredRotation.Pitch -= 16384;
	DesiredRotation.Roll = 0;

	// Off a wall, or along the floor.
	FLOAT dotp = AccelDir | Floor;
	FVector realDir = DesiredDir;
	if( (Floor.Z < 0.6) && (dotp > 0.9) )
	{
		Floor = FVector(0,0,0);
		eventFalling();
		setPhysics( PHYS_Falling );
		physFalling( deltaTime, Iterations );
		return;
	}
	else
	{
		DesiredDir = DesiredDir - Floor * (DesiredDir | Floor);
		DesiredDir = DesiredDir.SafeNormal();
	}

	OldLocation = Location;
	bJustTeleported = 0;

	FLOAT remainingTime = deltaTime;
	FLOAT timeTick = 0.05f;
	DesiredMove = MoveSize * DesiredDir;
	while( (remainingTime > 0.0) && (Iterations < 8) )
	{
		Iterations++;
		if( remainingTime > 0.05 )
			timeTick = Min(0.05f, remainingTime * 0.5f);
		else
			timeTick = remainingTime;
		remainingTime -= timeTick;
		FVector Delta = timeTick * DesiredMove;
		FVector subLoc = Location;
		FVector subMove = Delta;
		if( !Delta.IsNearlyZero() )
		{
			GetLevel()->MoveActor( this, Delta, DesiredRotation, Hit );
			if( Hit.Time < 1.0 )
			{
				if( Hit.Normal.Z >= 0 )
				{
					// A wall becomes the floor.
					if( ((Hit.Normal | realDir) < 0) && ((Floor | realDir) < 0) )
						eventHitWall( Hit.Normal, Hit.Actor );
					else
					{
						FVector Combo = (Hit.Normal + Floor).SafeNormal();
						if( (realDir | Combo) > 0.9 )
							eventHitWall( Hit.Normal, Hit.Actor );
					}
					Floor = Hit.Normal;
					GravDir = -1 * Floor;
					Down = GravDir * (MaxStepHeight + 4.0);
				}
				else if( (Hit.Normal | realDir) < 0 )
					eventHitWall( Hit.Normal, Hit.Actor );
				else if( (Floor | realDir) > 0.7 )
				{
					eventFalling();
					if( Physics == PHYS_Spider )
						setPhysics( PHYS_Falling );
					if( Physics == PHYS_Falling )
					{
						FLOAT velZ = Velocity.Z;
						if( !bJustTeleported && (deltaTime > remainingTime) )
							Velocity = (Location - OldLocation)/(deltaTime - remainingTime);
						Velocity.Z = velZ;
						if( remainingTime > 0.005 )
							physFalling( remainingTime, Iterations );
						return;
					}
				}
				FVector DesiredDir = Delta.SafeNormal();
				stepUp( GravDir, DesiredDir, Delta * (1.0 - Hit.Time), Hit );
				if( Physics == PHYS_Falling )
				{
					if( remainingTime > 0.005 )
						physFalling( remainingTime, Iterations );
					return;
				}
			}
		}

		// Down to the floor.
		GetLevel()->MoveActor( this, Down, Rotation, Hit );
		if( Hit.Time == 1.0 )
		{
			if( findNewFloor( OldLocation, deltaTime, remainingTime, Iterations ) )
			{
				GravDir = -1 * Floor;
				Down = GravDir * (MaxStepHeight + 4.0);
			}
			else
				return;
		}
		else
		{
			Floor = Hit.Normal;
			if( Hit.Actor != Base && !Hit.Actor->IsA(APawn::StaticClass()) )
				SetBase( Hit.Actor );
		}
	}
	if( !bJustTeleported )
		Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

/*-----------------------------------------------------------------------------
	Trailers.
-----------------------------------------------------------------------------*/

// Keeps an actor with its owner.
void AActor::physTrailer( FLOAT deltaTime )
{
	guard(APawn::physTrailer);
	if( !Owner )
		return;
	if( DrawType == DT_Sprite )
	{
		if( bTrailerPrePivot )
			GetLevel()->FarMoveActor( this, Owner->Location + PrePivot, 0, 1 );
		else if( bTrailerSameRotation )
			GetLevel()->FarMoveActor( this, Owner->Location - Mass * Owner->Rotation.Vector(), 0, 1 );
		else
			GetLevel()->FarMoveActor( this, Owner->Location, 0, 1 );
		return;
	}

	GetLevel()->FarMoveActor( this, Owner->Location, 0, 1 );
	FCheckResult Hit(1.f);
	FRotator trailRot;
	if( bTrailerSameRotation )
		trailRot = Owner->Rotation;
	else if( Owner->Velocity.IsNearlyZero() )
		trailRot = FRotator(16384,0,0);
	else
		trailRot = (-1 * Owner->Velocity).Rotation();
	GetLevel()->MoveActor( this, FVector(0,0,0), trailRot, Hit );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
