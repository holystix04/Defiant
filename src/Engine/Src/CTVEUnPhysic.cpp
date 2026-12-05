/*=============================================================================
	CTVEUnPhysic.cpp: The Collective's physics: particle effects, and how the
	game's pawns and its player move.
=============================================================================*/

#include "EnginePrivate.h"
#include <math.h>

// Traces the physics. Compiled out, with its arguments (which only read).
#define debugPhysics(...) ((void)0)

/*-----------------------------------------------------------------------------
	Actors.
-----------------------------------------------------------------------------*/

void AActor::performPhysics( FLOAT DeltaSeconds )
{
	guard(AActor::performPhysics);
	switch( Physics )
	{
		case PHYS_Projectile: physProjectile( DeltaSeconds, 0 ); break;
		case PHYS_Falling: physFalling( DeltaSeconds, 0 ); break;
		case PHYS_Rotating: break;
		case PHYS_Interpolating:
		{
			OldLocation = Location;
			physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
		case PHYS_CTVE_Interpolating:
		{
			OldLocation = Location;
			CTVE_physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
		case PHYS_MovingBrush:
		{
			OldLocation = Location;
			physMovingBrush( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
		case PHYS_Trailer: physTrailer( DeltaSeconds ); break;
		case PHYS_Rolling: physRolling( DeltaSeconds, 0 ); break;
		case PHYS_Particle: physParticle( DeltaSeconds ); break;
		case PHYS_WaterRing: physWaterRing( DeltaSeconds ); break;
		case PHYS_Weather: physWeather( DeltaSeconds ); break;
		case PHYS_Bubble: physBubble( DeltaSeconds ); break;
		case PHYS_PipePath: physPipePath( DeltaSeconds ); break;
		case PHYS_Spark: physSpark( DeltaSeconds ); break;
		case PHYS_HotSpark: physHotSpark( DeltaSeconds ); break;
		case PHYS_SteamJet: physSteamJet( DeltaSeconds ); break;
		case PHYS_FanParticle: physFanParticle( DeltaSeconds ); break;
		case PHYS_Newtonian: physNewtonian( DeltaSeconds ); break;
		case PHYS_ExhaustJet: physExhaustJet( DeltaSeconds ); break;
		case PHYS_PlasmaThrower: physPlasmaThrower( DeltaSeconds ); break;
		case PHYS_Disintigration: physDisintigration( DeltaSeconds ); break;
		case PHYS_EMPulseRifle: physEMPulseRifle( DeltaSeconds ); break;
		case PHYS_EMPulseRifleQuad: physEMPulseRifleQuad( DeltaSeconds ); break;
		case PHYS_SwarmObject: physSwarmObject( DeltaSeconds ); break;
		case PHYS_Smoke: physSmoke( DeltaSeconds ); break;
		case PHYS_Lava: physLava( DeltaSeconds ); break;
		case PHYS_GasCloudM4: physGasCloudM4( DeltaSeconds ); break;
		case PHYS_BeamFadeTailCatchup: physBeamFadeTailCatchup( DeltaSeconds ); break;
		case PHYS_BeamFadeTailStationary: physBeamFadeTailStationary( DeltaSeconds ); break;
		case PHYS_PlasmaJet: physPlasmaJet( DeltaSeconds ); break;
		case PHYS_EXP_Core: physEXP_Core( DeltaSeconds ); break;
		case PHYS_EXP_Trail: physEXP_Trail( DeltaSeconds ); break;
		case PHYS_EXP_Ring: physEXP_Ring( DeltaSeconds ); break;
		case PHYS_EXP_Particle: physEXP_Particle( DeltaSeconds ); break;
		case PHYS_EXP_Cinder: physEXP_Cinder( DeltaSeconds ); break;
		case PHYS_EXP_Smoke: physEXP_Smoke( DeltaSeconds ); break;
		case PHYS_EXP_Column: physEXP_Column( DeltaSeconds ); break;
		case PHYS_Fire_Gas: physFire_Gas( DeltaSeconds ); break;
		case PHYS_SpiralJet: physSpiralJet( DeltaSeconds ); break;
		case PHYS_DisintigrationPhaser: physDisintigrationPhaser( DeltaSeconds ); break;
		case PHYS_CTVE_Sparks: physCTVE_Sparks( DeltaSeconds ); break;
		case PHYS_FishInTank: physFishInTank( DeltaSeconds ); break;
	}

	if( !RotationRate.IsZero() )
	{
		switch( Physics )
		{
			case PHYS_RotatingPitch: physRotatingPitch( DeltaSeconds ); break;
			case PHYS_RotatingYaw: physRotatingYaw( DeltaSeconds ); break;
			case PHYS_Rotating: physicsRotation( DeltaSeconds ); break;
		}
	}

	// Actors it touched may have a say.
	if( PendingTouch )
	{
		PendingTouch->eventPostTouch( this );
		AActor* OldTouch = PendingTouch;
		PendingTouch = PendingTouch->PendingTouch;
		OldTouch->PendingTouch = NULL;
	}
	unguard;
}

// Moves on at the actor's velocity, sliding along up to two walls.
void AActor::physNewtonian( FLOAT deltaTime )
{
	guard(AActor::physNewtonian);
	if( bCollideWorld && (Region.ZoneNumber == 0) )
	{
		debugf( TEXT("%s flew out of the world!"), GetName() );
		GetLevel()->DestroyActor( this );
		return;
	}
	OldLocation = Location;
	FVector Delta = Velocity * deltaTime;
	FCheckResult Hit(1.f);
	GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	if( Hit.Time < 1.0 )
	{
		FVector DesiredDir = Delta.SafeNormal();
		FVector VelDir = Velocity.SafeNormal();
		FVector Reflected(0,0,0); // Neither is used.
		processHitWall( Hit.Normal, Hit.Actor );
		FVector OldHitNormal = Hit.Normal;
		FVector Adjusted = (Delta - Hit.Normal * (Delta | Hit.Normal)) * (1.0 - Hit.Time);
		if( (Adjusted | Delta) >= 0 )
		{
			GetLevel()->MoveActor( this, Adjusted, Rotation, Hit );
			if( Hit.Time < 1.0 )
			{
				processHitWall( Hit.Normal, Hit.Actor );
				TwoWallAdjust( DesiredDir, Adjusted, Hit.Normal, OldHitNormal, Hit.Time );
				GetLevel()->MoveActor( this, Adjusted, Rotation, Hit );
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Particles.

	The actor's MultiMesh is the head of a list of them; it stops at the end
	or at the first deleted one.
-----------------------------------------------------------------------------*/

void AActor::physExhaustJet( FLOAT deltaTime )
{
	guard(AActor::physExhaustJet);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->ColorFilter.Y > Obj->ColorFilter.Z )
				Obj->ColorFilter.Y -= 8 * deltaTime;
			else
				Obj->ColorFilter.Y = Obj->ColorFilter.Z += deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->Velocity.Z -= Velocity.Z * deltaTime;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->DrawScale += deltaTime;
			Obj->ScaleGlow -= deltaTime;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// Dir * Dist, built the way an inline constructor would: the three
// products first (Z, Y, X, as arguments are evaluated), held at double
// precision, then stored into the result's components in order.
inline FVector ScaleVec( const FVector& V, FLOAT S )
{
	DOUBLE TZ = V.Z * S;
	DOUBLE TY = V.Y * S;
	DOUBLE TX = V.X * S;
	FVector Result;
	FVector& R = Result;
	R.X = TX;
	R.Y = TY;
	R.Z = TZ;
	return Result;
}

void AActor::physPlasmaThrower( FLOAT deltaTime )
{
	guard(AActor::physPlasmaThrower);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FVector Dir = Owner->Rotation.Vector();
		FVector Start = Owner->Location;
		FVector HitLocation = ((ACTVE_Generator*)Owner)->MMEventLocation;
		FVector HitNormal = ((ACTVE_Generator*)Owner)->WindDir;
		FLOAT HitDist = (HitLocation - Start).Size();
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->DrawScale < 2 )
				Obj->DrawScale += 10 * deltaTime;
			Obj->ScaleGlow = Obj->LifeSpan;
			if( Obj->ScaleGlow > 0.25 )
				Obj->ScaleGlow = 0.25;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->ColorFilter.X = appFrand() * 0.6;
			Obj->ColorFilter.Y = 1;
			Obj->ColorFilter.Z = appFrand() * 0.6;
			FLOAT Dist = (Obj->Location - Start).Size();
			if( HitDist - 50 > Dist )
			{
				// Back into the stream.
				FVector Stream = ScaleVec( Dir, Dist );
				Obj->Acceleration = (Start + Stream - Obj->Location) * 100;
			}
			else if( Obj->Use1 == 0.0 )
			{
				// Off the wall.
				Obj->Velocity += -2 * (HitNormal | Obj->Velocity) * HitNormal;
				Obj->Use1 = 1;
			}
			else
			{
				Obj->DrawScale += 10 * deltaTime;
				Obj->Acceleration = HitLocation + HitNormal * 100 - Obj->Location;
			}
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physDisintigrationPhaser( FLOAT deltaTime )
{
	guard(AActor::physDisintigrationPhaser);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Location.Z -= 30 * deltaTime;
			Obj->ScaleGlow -= 0.5f * deltaTime;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// Fire: each particle goes through stages (Angle is the next one, Phase the
// time left in this one), which set how it grows, glows, rises and changes
// color. The fire's own size and glow scale it, its color filter's blue picks
// orange or green flames, and its green has the particles counted.
void AActor::physFire_Gas( FLOAT deltaTime )
{
	INT NumParticles = 0;
	guard(AActor::physFire_Gas);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FLOAT Size = Owner->DrawScale;
		FLOAT Height = Owner->ScaleGlow;
		FLOAT SmokeChance = Owner->ColorFilter.X;
		FLOAT bCount = Owner->ColorFilter.Y;
		FLOAT bOrange = Owner->ColorFilter.Z;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Phase -= deltaTime;
			Obj->LifeSpan -= deltaTime;
			if( Obj->Phase < 0 )
			{
				if( Obj->Phase < -0.15 )
					Obj->Angle = 4;
				switch( (INT)Obj->Angle )
				{
					case 0:
						Obj->ColorFilter.X = 1;
						Obj->ColorFilter.Y = 1;
						Obj->ColorFilter.Z = 1;
						Obj->DrawScale = 0;
						Obj->ScaleGlow = 0;
						Obj->bUse = 1;
						Obj->Phase = 0.2f;
						Obj->Use1 = (0.3 - 0.0) / Obj->Phase * Size;
						Obj->Use2 = (0.8 - 0.0) / Obj->Phase;
						Obj->Use3 = 0;
						Obj->Vect1.X = 0;
						Obj->Vect1.Y = 0;
						Obj->Vect1.Z = 300;
						Obj->Vect1 = Obj->Vect1 * Height;
						if( bOrange == 1 )
						{
							Obj->Vect2.X = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Y = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Z = (0.0 - 1.0) / Obj->Phase;
						}
						else
						{
							Obj->Vect2.X = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Y = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Z = (0.0 - 1.0) / Obj->Phase;
						}
						Obj->Angle = 1;
						break;
					case 1:
						Obj->Phase = 0.3f;
						Obj->Use1 = (0.6 - 0.3) / Obj->Phase * Size;
						Obj->Use2 = (1.0 - 0.8) / Obj->Phase;
						Obj->Use3 = 12.0 * Height;
						Obj->Vect1.X = 0;
						Obj->Vect1.Y = 0;
						Obj->Vect1.Z = 0;
						Obj->Vect1 = Obj->Vect1 * Height;
						if( bOrange == 1 )
						{
							Obj->ColorFilter.X = 1;
							Obj->ColorFilter.Y = 1;
							Obj->ColorFilter.Z = 0;
							Obj->Vect2.X = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Y = (0.4 - 1.0) / Obj->Phase;
							Obj->Vect2.Z = (0.0 - 0.0) / Obj->Phase;
						}
						else
						{
							Obj->ColorFilter.X = 1;
							Obj->ColorFilter.Y = 1;
							Obj->ColorFilter.Z = 0;
							Obj->Vect2.X = (0.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Y = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Z = (0.0 - 0.0) / Obj->Phase;
						}
						if( appFrand() > SmokeChance )
							Obj->Angle = 5;
						else
							Obj->Angle = 2;
						break;
					case 2:
						Obj->Texture = ((ACTVE_EXP_Smoke*)this)->Tex[0];
						Obj->Phase = 0.5f;
						Obj->Use1 = (1.0 - 0.6) / Obj->Phase * Size;
						Obj->Use2 = (1.0 - 1.0) / Obj->Phase;
						Obj->Use3 = 9.0 * Height;
						Obj->Vect1.X = 0;
						Obj->Vect1.Y = 0;
						Obj->Vect1.Z = 1;
						Obj->Vect1 = Obj->Vect1 * Height;
						if( bOrange == 1 )
						{
							Obj->ColorFilter.X = 1;
							Obj->ColorFilter.Y = 0.4f;
							Obj->ColorFilter.Z = 0;
							Obj->Vect2.X = (0.3 - 1.0) / Obj->Phase;
							Obj->Vect2.Y = (0.3 - 0.4) / Obj->Phase;
							Obj->Vect2.Z = (0.3 - 0.0) / Obj->Phase;
						}
						else
						{
							Obj->ColorFilter.X = 0;
							Obj->ColorFilter.Y = 1;
							Obj->ColorFilter.Z = 0;
							Obj->Vect2.X = (0.5 - 0.0) / Obj->Phase;
							Obj->Vect2.Y = (0.5 - 1.0) / Obj->Phase;
							Obj->Vect2.Z = (0.5 - 0.0) / Obj->Phase;
						}
						Obj->Angle = 3;
						break;
					case 3:
						Obj->Phase = 0.5f;
						Obj->Use1 = (1.1 - 1.0) / Obj->Phase * Size;
						Obj->Use2 = (0.0 - 1.0) / Obj->Phase;
						Obj->Use3 = -9.0 * Height;
						Obj->Vect1.X = 0;
						Obj->Vect1.Y = 0;
						Obj->Vect1.Z = -100;
						Obj->Vect1 = Obj->Vect1 * Height;
						if( bOrange == 1 )
						{
							Obj->ColorFilter.X = 0.3f;
							Obj->ColorFilter.Y = 0.3f;
							Obj->ColorFilter.Z = 0.3f;
							Obj->Vect2.X = (0.5 - 0.3) / Obj->Phase;
							Obj->Vect2.Y = (0.5 - 0.3) / Obj->Phase;
							Obj->Vect2.Z = (0.5 - 0.3) / Obj->Phase;
						}
						else
						{
							Obj->ColorFilter.X = 0.5f;
							Obj->ColorFilter.Y = 0.5f;
							Obj->ColorFilter.Z = 0.5f;
							Obj->Vect2.X = (0.5 - 0.5) / Obj->Phase;
							Obj->Vect2.Y = (0.5 - 0.5) / Obj->Phase;
							Obj->Vect2.Z = (0.5 - 0.5) / Obj->Phase;
						}
						Obj->Angle = 4;
						break;
					case 4:
						Obj->Phase = 10000;
						Obj->LifeSpan = 0.001f;
						Obj->Angle = 3;
						Obj->Use2 = 0;
						Obj->ScaleGlow = 0;
						Obj->DrawScale = 0.0001f;
						Obj->bUse = 0;
						break;
					case 5:
						Obj->Texture = ((ACTVE_EXP_Smoke*)this)->Tex[0];
						Obj->Phase = 0.5f;
						Obj->Use1 = (0.02 - 1.5) / Obj->Phase * Size;
						Obj->Use2 = (0.0 - 1.0) / Obj->Phase;
						Obj->Use3 = 1.0 * Height;
						Obj->Vect1.X = 0;
						Obj->Vect1.Y = 0;
						Obj->Vect1.Z = 0;
						Obj->Vect1 = Obj->Vect1 * Height;
						if( bOrange == 1 )
						{
							Obj->ColorFilter.X = 1;
							Obj->ColorFilter.Y = 0.4f;
							Obj->ColorFilter.Z = 0;
							Obj->Vect2.X = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Y = (0.4 - 0.4) / Obj->Phase;
							Obj->Vect2.Z = (0.0 - 0.0) / Obj->Phase;
						}
						else
						{
							Obj->ColorFilter.X = 0;
							Obj->ColorFilter.Y = 1;
							Obj->ColorFilter.Z = 0;
							Obj->Vect2.X = (0.0 - 0.0) / Obj->Phase;
							Obj->Vect2.Y = (1.0 - 1.0) / Obj->Phase;
							Obj->Vect2.Z = (0.0 - 0.0) / Obj->Phase;
						}
						Obj->Angle = 4;
						break;
				}
			}
			Obj->Velocity += Obj->Acceleration * deltaTime * Obj->Use1 + Obj->Vect1 * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->DrawScale += Obj->Use1 * deltaTime;
			Obj->ColorFilter += Obj->Vect2 * deltaTime;
			if( Owner->TweenRate == 0.0 )
				Obj->ScaleGlow += Obj->Use2 * deltaTime;
			else
			{
				Obj->ScaleGlow += Obj->Use2 * deltaTime;
				if( Obj->ScaleGlow > Owner->TweenRate )
					Obj->ScaleGlow = Owner->TweenRate;
			}
			NumParticles++;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
		if( bCount == 1.0 )
		{
			char Temp[64];
			sprintf( Temp, "Number of Fire Particle in a Fire :%d", NumParticles );
			debugf( Temp );
		}
	}
	unguard;
}

void AActor::physPlasmaJet( FLOAT deltaTime )
{
	guard(AActor::physPlasmaJet);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->ScaleGlow = Obj->LifeSpan;
			Obj->ColorFilter.X = appFrand();
			Obj->ColorFilter.Z = appFrand();
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physEXP_Ring( FLOAT deltaTime )
{
	guard(AActor::physEXP_Ring);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physEXP_Smoke( FLOAT deltaTime )
{
	guard(AActor::physEXP_Smoke);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->DrawScale += Obj->Phase * deltaTime;
			if( Obj->Velocity.Z < -40 )
			{
				Obj->Acceleration = Location - Obj->Location;
				Obj->Acceleration.Z = 50;
			}
			ACTVE_EXP_Smoke* Smoke = (ACTVE_EXP_Smoke*)this;
			if( Smoke )
			{
				if( Style == STY_Translucent )
					{
					INT i = (INT)(appFrand() * 3.9);
					Obj->Texture = Smoke->TranslucentTex[i];
				}
				else if( Obj->LifeSpan < 2.0 )
				{
					INT i = (INT)(14.0 - Obj->LifeSpan * 7.0);
					if( i >= 14 )
						i = 13;
					else if( i < 0 )
						i = 0;
					Obj->Texture = Smoke->FadeTex[i];
				}
				else
					{
					INT i = (INT)(appFrand() * 3.9);
					Obj->Texture = Smoke->Tex[i];
				}
			}
			else
				debugf( TEXT("Can't find smoke.") );
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physEXP_Column( FLOAT deltaTime )
{
	guard(AActor::physEXP_Column);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->DrawScale += Obj->Phase * deltaTime;
			if( Obj->DrawScale < 0.3 )
				Obj->DrawScale = 0.3f;
			ACTVE_EXP_Smoke* Smoke = (ACTVE_EXP_Smoke*)this;
			if( Smoke )
			{
				if( Style == STY_Translucent )
					{
					INT i = (INT)(appFrand() * 3.9);
					Obj->Texture = Smoke->TranslucentTex[i];
				}
				else if( Obj->LifeSpan < 2.0 )
				{
					INT i = (INT)(14.0 - Obj->LifeSpan * 7.0);
					if( i >= 14 )
						i = 13;
					else if( i < 0 )
						i = 0;
					Obj->Texture = Smoke->FadeTex[i];
				}
				else
					{
					INT i = (INT)(appFrand() * 3.9);
					Obj->Texture = Smoke->Tex[i];
				}
			}
			else
				debugf( TEXT("Can't find smoke.") );
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physEXP_Cinder( FLOAT deltaTime )
{
	guard(AActor::physEXP_Cinder);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			if( appFrand() < 0.1 )
			{
				Obj->Acceleration.X += (2 * appFrand() - 1) * Obj->Phase;
				Obj->Acceleration.Y += (2 * appFrand() - 1) * Obj->Phase;
				Obj->Acceleration.Z += (2 * appFrand() - 1) * Obj->Phase;
				Obj->Vect2.X = 2 * appFrand() - 1;
				Obj->Vect2.Y = 2 * appFrand() - 1;
				Obj->Vect2.Z = 2 * appFrand() - 1;
			}
			Obj->ColorFilter = MultiMesh->Vect1 + (MultiMesh->ColorFilter - MultiMesh->Vect1) * appFrand();
			Obj->ScaleGlow = appFrand();
			if( Obj->LifeSpan < 1.0 && Obj->ScaleGlow > Obj->LifeSpan )
				Obj->ScaleGlow = Obj->LifeSpan;
			if( MultiMesh->Angle > 0.0 && !Obj->bUse )
			{
				// Twist.
				FLOAT Speed = Obj->Velocity.Size();
				FVector Dir = Obj->Velocity / Speed;
				FVector Axis = Obj->Vect2;
				FVector Side;
				Side.X = Axis.Y*Dir.Z - Axis.Z*Dir.Y;
				Side.Y = Axis.Z*Dir.X - Axis.X*Dir.Z;
				Side.Z = Axis.X*Dir.Y - Axis.Y*Dir.X;
				Side *= deltaTime * MultiMesh->Angle * 300;
				Obj->Velocity += Side;
				Obj->Velocity *= Speed / Obj->Velocity.Size();
			}
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
			{
				Obj->Angle -= deltaTime;
				if( !Obj->bUse && Obj->Angle < 0 )
				{
					// Leave a trail.
					UCTVE_MultiMesh* Trail = MultiMesh->NativeCreate( this );
					Trail->Location = Obj->Location;
					Trail->DrawScale = appFrand() * Obj->Use1 * 0.7;
					Trail->Velocity = Obj->Velocity * 0.8f;
					Trail->Acceleration = Obj->Acceleration * 0.8f;
					Trail->ScaleGlow = 1;
					Trail->Style = STY_Translucent;
					Trail->LifeSpan = appFrand() * 0.8 + 0.5;
					Trail->ColorFilter = Obj->ColorFilter;
					Trail->Texture = Obj->Texture;
					Trail->bUse = 1;
					Obj->Angle = appFrand() * 0.01 + 0.005;
				}
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
	}
	unguard;
}

void AActor::physEXP_Particle( FLOAT deltaTime )
{
	guard(AActor::physEXP_Particle);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			if( Obj->LifeSpan < 1.0 )
				Obj->ScaleGlow = appFrand() * Obj->LifeSpan;
			else
				Obj->ScaleGlow = appFrand();
			Obj->ColorFilter = MultiMesh->Vect1 + (MultiMesh->ColorFilter - MultiMesh->Vect1) * appFrand();
			if( Obj->LifeSpan < 1.0 && Obj->ScaleGlow > Obj->LifeSpan )
				Obj->ScaleGlow = Obj->LifeSpan;
			if( MultiMesh->Angle > 0.0 && !Obj->bUse )
			{
				FLOAT Speed = Obj->Velocity.Size();
				FVector Dir = Obj->Velocity / Speed;
				FVector Axis = Obj->Vect2;
				FVector Side;
				Side.X = Axis.Y*Dir.Z - Axis.Z*Dir.Y;
				Side.Y = Axis.Z*Dir.X - Axis.X*Dir.Z;
				Side.Z = Axis.X*Dir.Y - Axis.Y*Dir.X;
				Side *= deltaTime * MultiMesh->Angle * 300;
				Obj->Velocity += Side;
				Obj->Velocity *= Speed / Obj->Velocity.Size();
			}
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
			{
				Obj->Angle -= deltaTime;
				if( !Obj->bUse && Obj->Angle < 0 )
				{
					UCTVE_MultiMesh* Trail = MultiMesh->NativeCreate( this );
					Trail->Location = Obj->Location;
					Trail->DrawScale = appFrand() * Obj->Phase * 0.7;
					Trail->Velocity = Obj->Velocity * 0.8f;
					Trail->Acceleration = Obj->Acceleration * 0.8f;
					Trail->ScaleGlow = 1;
					Trail->Style = STY_Translucent;
					Trail->LifeSpan = appFrand() * 0.8 + 0.5;
					Trail->ColorFilter = Obj->ColorFilter;
					Trail->Texture = Obj->Texture;
					Trail->bUse = 1;
					Obj->Angle = appFrand() * 0.01 + 0.005;
				}
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
	}
	unguard;
}

void AActor::physEXP_Core( FLOAT deltaTime )
{
	guard(AActor::physEXP_Core);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// A trail of smoke, which changes color as it ages, and the actor that
// leaves it.
void AActor::physEXP_Trail( FLOAT deltaTime )
{
	guard(AActor::physEXP_Trail);
	if( MultiMesh )
	{
		FVector Color1 = MultiMesh->Vect1;
		FVector Color2 = MultiMesh->Vect2;
		FLOAT Life = MultiMesh->Phase;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->ColorFilter = Color2 + (Color1 - Color2) * (Obj->LifeSpan / Life);
			Obj->LifeSpan -= deltaTime;
			ACTVE_EXP_Smoke* Smoke = (ACTVE_EXP_Smoke*)this;
			if( Smoke )
			{
				if( Style == STY_Translucent )
					{
					INT i = (INT)(appFrand() * 3.9);
					Obj->Texture = Smoke->TranslucentTex[i];
				}
				else if( Obj->LifeSpan < 2.0 )
				{
					INT i = (INT)(14.0 - Obj->LifeSpan * 7.0);
					if( i >= 14 )
						i = 13;
					else if( i < 0 )
						i = 0;
					Obj->Texture = Smoke->FadeTex[i];
				}
				else
					{
					INT i = (INT)(appFrand() * 3.9);
					Obj->Texture = Smoke->Tex[i];
				}
			}
			else
				debugf( TEXT("Can't find smoke.") );
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}

	Velocity += Acceleration * deltaTime;
	Location += Velocity * deltaTime;
	if( MultiMesh && MultiMesh->Angle > 0.0 )
	{
		FLOAT Speed = Velocity.Size();
		FVector Dir = Velocity / Speed;
		FVector Axis = MultiMesh->Acceleration;
		FVector Side;
		Side.X = Axis.Y*Dir.Z - Axis.Z*Dir.Y;
		Side.Y = Axis.Z*Dir.X - Axis.X*Dir.Z;
		Side.Z = Axis.X*Dir.Y - Axis.Y*Dir.X;
		Side *= deltaTime * MultiMesh->Angle * 2500;
		Velocity += Side;
		Velocity *= Speed / Velocity.Size();
	}
	unguard;
}

void AActor::physDisintigration( FLOAT deltaTime )
{
	guard(AActor::physDisintigration);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		FVector Center = Owner->Location;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Rotation.Yaw += Obj->Vect1.X * deltaTime;
			Obj->Rotation.Pitch += Obj->Vect1.Y * deltaTime;
			Obj->Rotation.Roll += Obj->Vect1.Z * deltaTime;
			if( !Obj->bUse )
			{
				Obj->Acceleration = (Center - Obj->Location) * 50;
				Obj->Acceleration.Z = 500;
				Obj->Velocity += Obj->Acceleration * deltaTime;
			}
			else
				Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->ScaleGlow -= deltaTime;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physEMPulseRifleQuad( FLOAT deltaTime )
{
	guard(AActor::physEMPulseRifleQuad);
	if( Owner && MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->LifeSpan > 0.0 )
			{
				if( Obj->LifeSpan < 0.5 )
				{
					Obj->ScaleGlow -= 2.0 * deltaTime;
					if( Obj->ScaleGlow < 0.0 )
						Obj->ScaleGlow = 0;
				}
				else
				{
					Obj->ScaleGlow += 8.0 * deltaTime;
					if( Obj->ScaleGlow > 1.0 )
						Obj->ScaleGlow = 1;
				}
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physEMPulseRifle( FLOAT deltaTime )
{
	guard(AActor::physBibble);
	if( Owner && MultiMesh )
	{
		FLOAT Growth = Acceleration.Z;
		if( Growth > 1.0 )
			Growth = 1;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->LifeSpan > 0.0 )
			{
				if( Obj->LifeSpan < 0.5 )
				{
					Obj->ScaleGlow -= 2.0 * deltaTime;
					if( Obj->ScaleGlow < 0.0 )
						Obj->ScaleGlow = 0;
				}
				else
				{
					Obj->ScaleGlow += 8.0 * deltaTime;
					if( Obj->ScaleGlow > 1.0 )
						Obj->ScaleGlow = 1;
				}
				Obj->DrawScale += (Growth + 0.5) * deltaTime;
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physSwarmObject( FLOAT deltaTime )
{
	guard(AActor::physSwarmObject);
	if( MultiMesh && Cast<ACTVE_Generator>(Owner) )
	{
		INT NumTextures = ((ACTVE_Generator*)Owner)->NumAnimTextures;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		if( NumTextures == 0 )
		{
			// A mesh: it looks where it goes.
			while( Obj && !Obj->bDeleted )
			{
				checkSlow(!Obj->bDeleted);
				Obj->Velocity += Obj->Acceleration * deltaTime;
				Obj->Location += Obj->Velocity * deltaTime;
				Obj->Rotation = Obj->Velocity.Rotation();
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
		else if( NumTextures == 8 )
		{
			// Two animations of four textures.
			while( Obj && !Obj->bDeleted )
			{
				checkSlow(!Obj->bDeleted);
				Obj->Velocity += Obj->Acceleration * deltaTime;
				Obj->Location += Obj->Velocity * deltaTime;
				Obj->Phase += 1;
				if( Obj->bUse && Obj->Phase >= 8 )
					Obj->Phase = 4;
				if( !Obj->bUse && Obj->Phase >= 4 )
					Obj->Phase = 0;
				Obj->Texture = ((ACTVE_Generator*)Owner)->AnimTexture[(INT)Obj->Phase];
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
		else if( NumTextures > 0 )
		{
			while( Obj && !Obj->bDeleted )
			{
				checkSlow(!Obj->bDeleted);
				Obj->Velocity += Obj->Acceleration * deltaTime;
				Obj->Location += Obj->Velocity * deltaTime;
				Obj->Phase += 1;
				if( Obj->Phase >= NumTextures )
					Obj->Phase = 0;
				Obj->Texture = ((ACTVE_Generator*)Owner)->AnimTexture[(INT)Obj->Phase];
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
		else
		{
			while( Obj && !Obj->bDeleted )
			{
				checkSlow(!Obj->bDeleted);
				Obj->Velocity += Obj->Acceleration * deltaTime;
				Obj->Location += Obj->Velocity * deltaTime;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
	}
	unguard;
}

void AActor::physSmoke( FLOAT deltaTime )
{
	guard(AActor::physSmoke);
	FVector Accel;
	INT bFade = 1;
	FVector Force = FVector(0,0,0);
	if( Owner && Cast<ACTVE_Generator>(Owner) )
	{
		bFade = ((ACTVE_Generator*)Owner)->bFadeGlow;
		Force = ((ACTVE_Generator*)Owner)->Forces;
		Force += ((ACTVE_Generator*)Owner)->WindForce;
	}
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Accel = Obj->Acceleration;
			Accel += Force;
			Obj->Velocity += Accel * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			if( Obj->LifeSpan < 1.0 && Obj->LifeSpan > 0.0 && bFade )
				Obj->ScaleGlow = Obj->LifeSpan;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// Drops, which stay at the owner's height and shrink away.
void AActor::physLava( FLOAT deltaTime )
{
	guard(AActor::physSmoke);
	if( MultiMesh && Cast<ACTVE_Generator>(Owner) )
	{
		FVector Floor = Owner->Location;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			if( Obj->Location.Z < Floor.Z )
			{
				Obj->Location.Z = Floor.Z;
				Obj->Velocity = FVector(0,0,0);
				Obj->Acceleration = FVector(0,0,0);
				Obj->bUse = 1;
			}
			if( Obj->bUse )
			{
				Obj->DrawScale -= 0.2 * deltaTime;
				if( Obj->DrawScale <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physParticle( FLOAT deltaTime )
{
	guard(AActor::physParticle);
	FVector Accel;
	INT bFadeSize = 1;
	INT bFade = 1;
	FVector Force = FVector(0,0,0);
	FLOAT Drag = 0;
	FLOAT Growth = 0;
	FLOAT MaxGlow = ScaleGlow;
	if( Cast<ACTVE_Generator>(Owner) )
	{
		bFadeSize = ((ACTVE_Generator*)Owner)->bFadeSize;
		bFade = ((ACTVE_Generator*)Owner)->bFadeGlow;
		Force = ((ACTVE_Generator*)Owner)->Forces;
		Force += ((ACTVE_Generator*)Owner)->WindForce;
		Growth = ((ACTVE_Generator*)Owner)->DeltaSize;
		Drag = ((ACTVE_Generator*)Owner)->DeltaSpeed;
		MaxGlow = ((ACTVE_Generator*)Owner)->MaxScaleGlow;
	}
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Accel = Obj->Acceleration;
			Accel += Force;
			FLOAT Speed = Obj->Velocity.Size();
			if( Speed > 0 )
				Obj->Velocity -= Obj->Velocity * (Drag / Speed * deltaTime);
			Obj->Velocity += Accel * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			if( Obj->LifeSpan < 1.0 && Obj->LifeSpan > 0.0 )
			{
				if( bFadeSize )
					Obj->DrawScale *= Obj->LifeSpan / (deltaTime + Obj->LifeSpan);
				if( bFade )
					Obj->ScaleGlow = MaxGlow * Obj->LifeSpan;
			}
			Obj->DrawScale += Growth * deltaTime;
			if( Obj->DrawScale < 0 )
				Obj->DrawScale = 0;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	else
	{
		// A particle that is an actor of its own.
		Accel = Acceleration;
		Accel += Force;
		FLOAT Speed = Velocity.Size();
		if( Speed > 0 )
			Velocity -= Velocity * (Drag / Speed * deltaTime);
		Velocity += Accel * deltaTime;
		Location += Velocity * deltaTime;
		if( LifeSpan < 1.0 && LifeSpan > 0.0 )
		{
			if( bFade )
				ScaleGlow *= LifeSpan / (deltaTime + LifeSpan);
			if( bFadeSize )
				DrawScale *= LifeSpan / (deltaTime + LifeSpan);
		}
	}
	unguard;
}

// A school of fish: each swims for a point in the tank, which the head's two
// vectors bound; some follow the fish before them instead, and when the fish
// are fed (the head is in use), they go for the surface.
void AActor::physFishInTank( FLOAT deltaTime )
{
	guard(AActor::physFishInTank);
	if( MultiMesh )
	{
		FVector Min = MultiMesh->Vect1;
		FVector Max = MultiMesh->Vect2;
		INT Count = 0;
		FLOAT MaxSpeed = 10;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FVector Leader = MultiMesh->Vect1;
		while( Obj && !Obj->bDeleted )
		{
			FLOAT Accel = appFrand() * 25.0 + 5.0;
			Obj->Phase -= deltaTime;
			if( Obj->Phase < 0 )
			{
				Obj->Phase = appFrand() + 0.3;
				if( Count > 0 && appFrand() < 0.5 )
					Obj->bUse = 1;
				else
				{
					Obj->bUse = 0;
					Obj->Vect1.X = Min.X + (Max.X - Min.X) * appFrand();
					Obj->Vect1.Y = Min.Y + (Max.Y - Min.Y) * appFrand();
					Obj->Vect1.Z = Min.Z + (Max.Z - Min.Z) * appFrand();
				}
				if( MultiMesh->bUse && Obj->Location.Z < Max.Z - 5 )
				{
					Obj->Vect1.Z = Max.Z;
					Obj->Vect1.X = Min.X + (Max.X - Min.X) * ((2 * appFrand() - 1.0) * 0.3 + 0.5);
					Obj->Vect1.Y = Min.Y + (Max.Y - Min.Y) * ((2 * appFrand() - 1.0) * 0.3 + 0.5);
				}
			}
			if( !MultiMesh->bUse && Obj->bUse )
			{
				Obj->Vect1 = Leader;
				Obj->Vect1.X += appFrand() * 4.0 - 2.0;
				Obj->Vect1.Y += appFrand() * 4.0 - 2.0;
				Obj->Vect1.Z += appFrand() * 4.0 - 2.0;
			}
			Obj->Acceleration = Obj->Vect1 - Obj->Location;
			FLOAT Dist = Obj->Acceleration.Size();
			if( Dist < 1.0 )
				Obj->Phase = 0;
			else
				Obj->Acceleration *= Accel / Dist;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			FLOAT Speed = Obj->Velocity.Size();
			if( Speed > MaxSpeed )
				Obj->Velocity *= MaxSpeed / Speed;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->Rotation = Obj->Velocity.Rotation();
			if( Obj->Location.X > Max.X )
				Obj->Location.X = Max.X;
			if( Obj->Location.Y > Max.Y )
				Obj->Location.Y = Max.Y;
			if( Obj->Location.Z > Max.Z )
				Obj->Location.Z = Max.Z;
			if( Obj->Location.X < Min.X )
				Obj->Location.X = Min.X;
			if( Obj->Location.Y < Min.Y )
				Obj->Location.Y = Min.Y;
			if( Obj->Location.Z < Min.Z )
				Obj->Location.Z = Min.Z;
			Leader = Obj->Location;
			Obj = (UCTVE_MultiMesh*)Obj->Next;
			Count++;
		}
	}
	unguard;
}

// (A particle with more than a second left is never passed, only aged.)
void AActor::physGasCloudM4( FLOAT deltaTime )
{
	guard(AActor::physGasCloudM4);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 || Obj->ScaleGlow <= 0.0 || Obj->DrawScale <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
				}
				else if( Obj->LifeSpan < 1.0 )
				{
					Obj->ScaleGlow -= 0.2 * deltaTime;
					Obj->DrawScale -= 0.2 * deltaTime;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
				}
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physBeamFadeTailCatchup( FLOAT deltaTime )
{
	guard(AActor::physBeamFadeTailCatchup);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 || Obj->ScaleGlow <= 0.0 || Obj->DrawScale <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
				}
				else if( Obj->LifeSpan < 1.0 )
				{
					Obj->ScaleGlow -= 0.2 * deltaTime;
					Obj->DrawScale -= 0.2 * deltaTime;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
				}
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physBeamFadeTailStationary( FLOAT deltaTime )
{
	guard(AActor::physBeamFadeTailStationary);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 || Obj->ScaleGlow <= 0.0 || Obj->DrawScale <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
				}
				else if( Obj->LifeSpan < 1.0 )
				{
					Obj->ScaleGlow -= 0.2 * deltaTime;
					Obj->DrawScale -= 0.2 * deltaTime;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
				}
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physWaterRing( FLOAT deltaTime )
{
	guard(AActor::physWaterRing);
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->ScaleGlow -= Obj->Phase * deltaTime;
			Obj->DrawScale += Obj->Angle * deltaTime;
			if( Obj->ScaleGlow < 0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
				Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physHotSpark( FLOAT deltaTime )
{
	guard(AActor::physHotSpark);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->Rotation = Obj->Velocity.Rotation();
			if( appFrand() < 0.3 )
			{
				Obj->Acceleration = VRand() * 500;
				Obj->Acceleration.Z = appFrand() * -500;
				Obj->Velocity = VRand() * 200;
			}
			if( Obj->LifeSpan < 0.5 )
				Obj->ScaleGlow = Obj->LifeSpan * 2;
			else
				Obj->ScaleGlow = appFrand();
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physSteamJet( FLOAT deltaTime )
{
	guard(AActor::physSteamJet);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FLOAT MaxGlow = ((ACTVE_Generator*)Owner)->MaxScaleGlow;
		FLOAT Growth = ((ACTVE_Generator*)Owner)->DeltaSize;
		FVector HitLocation = ((ACTVE_Generator*)Owner)->MMEventLocation;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->DrawScale += Growth * deltaTime;
			if( !Obj->bUse )
			{
				if( Obj->LifeSpan > 0 )
				{
					Obj->LifeSpan -= deltaTime;
					if( Obj->LifeSpan <= 1.0 )
					{
						// It spreads before it goes.
						Obj->Acceleration = HitLocation * 30 + VRand() * 30;
						Obj->LifeSpan = 0.5;
						Obj->bUse = 1;
						continue;
					}
				}
			}
			else
			{
				Obj->ScaleGlow = MaxGlow * Obj->LifeSpan * 2;
				if( Obj->LifeSpan > 0 )
				{
					Obj->LifeSpan -= deltaTime;
					if( Obj->LifeSpan <= 0.0 )
					{
						UCTVE_MultiMesh* Dead = Obj;
						Obj = (UCTVE_MultiMesh*)Obj->Next;
						Dead->MarkDeleted();
						continue;
					}
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// Particles in a widening spiral.
void AActor::physSpiralJet( FLOAT deltaTime )
{
	guard(AActor::physSpiralJet);
	if( MultiMesh )
	{
		FLOAT Growth = MultiMesh->Use1;
		FLOAT MaxGlow = MultiMesh->Use2;
		FLOAT Speed = MultiMesh->Use3;
		FLOAT Radius = MultiMesh->Phase;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FVector XAxis = MultiMesh->Velocity;
		FVector YAxis = MultiMesh->Vect1;
		FVector ZAxis = MultiMesh->Vect2;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Phase += Speed * deltaTime;
			Obj->Location = Location + XAxis * Obj->Phase;
			Obj->Location += YAxis * (Radius * Obj->Phase) * sin(Obj->Angle);
			Obj->Location += ZAxis * (Radius * Obj->Phase) * cos(Obj->Angle);
			Obj->Angle += 6.28 * deltaTime;
			if( Obj->Angle > 6.28 )
				Obj->Angle -= 6.28;
			Obj->DrawScale += Growth * deltaTime;
			if( Obj->LifeSpan < 1.0 )
				Obj->ScaleGlow = MaxGlow * Obj->LifeSpan;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physCTVE_Sparks( FLOAT deltaTime )
{
	guard(AActor::physCTVE_Sparks);
	if( MultiMesh && Cast<ACTVE_Sparks>(this) )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FLOAT MaxGlow = ((ACTVE_Sparks*)this)->MaxScaleGlow;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			Obj->DrawScale = appFrand() * Obj->Phase;
			Obj->Location.X += (appFrand() - 0.5) * 0.2;
			Obj->Location.Y += (appFrand() - 0.5) * 0.2;
			Obj->Location.Z += (appFrand() - 0.5) * 0.2;

			// Air slows it sideways.
			FVector Velocity2D = Obj->Velocity;
			FLOAT Speed = Velocity2D.Size2D();
			if( Speed > 100 )
			{
				Velocity2D /= Speed;
				FLOAT NewSpeed = Max(Speed - deltaTime * 500, 0.f);
				Velocity2D.X *= NewSpeed;
				Velocity2D.Y *= NewSpeed;
				}
			Obj->Velocity.X = Velocity2D.X;
			Obj->Velocity.Y = Velocity2D.Y;

			if( Obj->LifeSpan < 0.5 )
				Obj->ScaleGlow = MaxGlow * Obj->LifeSpan * 2;
			else
				Obj->ScaleGlow = appFrand();
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
			{
				Obj->Angle -= deltaTime;
				if( !Obj->bUse && Obj->Angle < 0 )
				{
					UCTVE_MultiMesh* Trail = MultiMesh->NativeCreate( this );
					Trail->Location = Obj->Location;
					Trail->DrawScale = appFrand() * Obj->Phase * 0.25;
					Trail->Velocity = Obj->Velocity * 0.8f;
					Trail->Acceleration = Obj->Acceleration * 0.8f;
					Obj->Velocity.X += (appFrand() - 0.5) * 30.0;
					Obj->Velocity.Y += (appFrand() - 0.5) * 30.0;
					Obj->Velocity.Z += (appFrand() - 0.5) * 30.0;
					Trail->ScaleGlow = MaxGlow;
					Trail->Style = STY_Translucent;
					Trail->LifeSpan = appFrand() * 0.6;
					Trail->ColorFilter = Obj->ColorFilter;
					Trail->Texture = Obj->Texture;
					Trail->bUse = 1;
					Obj->Angle = appFrand() * 0.02 + 0.01;
				}
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
	}
	unguard;
}

// Particles on a parabola, Phase -1 to 1, as fast and as bright as the fan
// turns.
void AActor::physFanParticle( FLOAT deltaTime )
{
	guard(AActor::physFanParticle);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		FVector Center = Owner->Location;
		FLOAT Rate = Owner->Acceleration.Z;
		SWORD Side = Owner->Acceleration.X;
		while( Obj && !Obj->bDeleted )
		{
			FLOAT Scale;
			if( Obj->Phase > 0 )
				Scale = 1 - Obj->Phase;
			else
				Scale = 1 + Obj->Phase;
			if( Scale < 0.2 )
				Scale = 0.2f;
			Obj->Phase += Scale * Rate * deltaTime;
			if( Obj->Phase > 0.5 )
				Obj->ScaleGlow = (1 - Obj->Phase) * 2;
			else if( Obj->Phase < -0.5 )
				Obj->ScaleGlow = (1 + Obj->Phase) * 2;
			else
				Obj->ScaleGlow = 1;
			if( Obj->Phase > 1 || Obj->Phase < -1 )
				Obj->LifeSpan = 0.001f;
			if( Side == 1 )
			{
				if( Obj->Phase < 0 )
					Obj->LifeSpan = 0.001f;
			}
			else if( Side == -1 )
			{
				if( Obj->Phase > 0 )
					Obj->LifeSpan = 0.001f;
			}
			if( Rate < 1 && Rate > -1 )
			{
				if( Rate > 0 )
					Obj->ScaleGlow *= Rate;
				else
					Obj->ScaleGlow *= -Rate;
			}
			Obj->Location = Center + (Obj->Vect2 * Obj->Phase + Obj->Vect1 * Obj->Phase * Obj->Phase * 4 + Obj->Vect1);
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// A chain of sparks between two points. When the points move, works out
// where each link belongs on the curve the head describes; every tick, has
// the links jump about there, and turns each to the one before it.
void AActor::physSpark( FLOAT deltaTime )
{
	guard(AActor::physSpark);
	SWORD Count = 0;
	if( Cast<ACTVE_ChainSpark>(this) )
	{
		UCTVE_MultiMesh* Head = MultiMesh;
		if( Head )
		{
			UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)Head->Next;
			SWORD NumLinks = ((ACTVE_ChainSpark*)this)->NumSegments;
			checkSlow(NumLinks>0);
			UCTVE_MultiMesh* Prev = NULL;
			if( ((ACTVE_ChainSpark*)this)->bUpdate )
			{
				((ACTVE_ChainSpark*)this)->bUpdate = 0;
				FLOAT T = 0;
				FLOAT Step = Head->Phase;
				FLOAT Waves = Head->Angle;
				FVector P1 = Head->Location;
				FVector P2 = Head->Velocity;
				FVector P3 = Head->Acceleration;
				while( Obj && !Obj->bDeleted )
				{
					FLOAT T2 = T * T;
					FLOAT T3 = T2 * T;
					FLOAT B1 = 3 * T - 6 * T2 + 3 * T3;
					FLOAT B2 = 3 * T2 - 3 * T3;
					FLOAT B3 = T3;
					FVector P;
					P.X = P1.X * B1 + P2.X * B2 + P3.X * B3;
					P.Y = P1.Y * B1 + P2.Y * B2 + P3.Y * B3;
					P.Z = P1.Z * B1 + P2.Z * B2 + P3.Z * B3;
					Obj->Vect1 = P + Head->Vect2;
					if( Head->bUse )
					{
						Obj->Vect1 += Head->AxisScale * sin(Waves * T);
					}
					T += Step;
					Obj->ScaleGlow = ScaleGlow;
					if( Count == 0 || Count == NumLinks - 1 )
					{
						Obj->Location = Obj->Vect1 + VRand() * Obj->Use2;
					}
					else
					{
						Obj->Location = Obj->Vect1 + VRand() * Obj->Use1;
					}
					if( Prev )
					{
						Obj->Rotation = (Prev->Location - Obj->Location).Rotation();
						Obj->AxisScale.X = (Prev->Location - Obj->Location).Size();
					}
					Count++;
					Prev = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
				}
			}
			else
			{
				while( Obj && !Obj->bDeleted )
				{
					Obj->ScaleGlow = ScaleGlow;
					if( Count == 0 || Count == NumLinks - 1 )
					{
						Obj->Location = Obj->Vect1 + VRand() * Obj->Use2;
					}
					else
					{
						Obj->Location = Obj->Vect1 + VRand() * Obj->Use1;
					}
					if( Prev )
					{
						Obj->Rotation = (Prev->Location - Obj->Location).Rotation();
						Obj->AxisScale.X = (Prev->Location - Obj->Location).Size();
					}
					Count++;
					Prev = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
				}
			}
			checkSlow(Count<=NumLinks);
			if( Prev )
			{
				((ACTVE_ChainSpark*)this)->TipLocation = Prev->Location;
			}
		}
	}
	unguard;
}

// Particles that are pulled to and pushed from a point at set times, then
// start over.
void AActor::physPipePath( FLOAT deltaTime )
{
	guard(AActor::physPipePath);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->LifeSpan -= deltaTime;
			if( Obj->LifeSpan < 1.5 )
				Obj->Velocity += (Obj->Acceleration - Obj->Location) * deltaTime;
			else if( Obj->LifeSpan < 2 )
				Obj->Velocity -= (Obj->Acceleration - Obj->Location) * deltaTime;
			else if( Obj->LifeSpan < 3.5 )
				Obj->Velocity += (Obj->Acceleration - Obj->Location) * deltaTime;
			else if( Obj->LifeSpan < 4 )
				Obj->Velocity -= (Obj->Acceleration - Obj->Location) * deltaTime;
			else
				Obj->Velocity += (Obj->Acceleration - Obj->Location) * deltaTime;
			Obj->Velocity -= Obj->Velocity * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->ScaleGlow = Obj->LifeSpan;
			if( Obj->LifeSpan > 4 )
				Obj->ScaleGlow = 1 - (Obj->LifeSpan - 4);
			if( Obj->LifeSpan <= 0.0 )
			{
				Obj->Location = Obj->Vect1;
				Obj->Velocity = Obj->Vect2;
				Obj->LifeSpan = Obj->Use1;
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

// Bubbles, which pop (with a ring, if the generator has a texture for it) at
// the generator's seed height.
void AActor::physBubble( FLOAT deltaTime )
{
	guard(AActor::physBubble);
	if( Cast<ACTVE_Generator>(Owner) && MultiMesh )
	{
		FLOAT Surface = ((ACTVE_Generator*)Owner)->SeedLocation.Z;
		UTexture* Ring = ((ACTVE_Generator*)Owner)->SpecialTexture;
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			if( Obj->Texture == Ring )
			{
				Obj->DrawScale += 0.3 * deltaTime;
				Obj->Location.Z += 10 * deltaTime;
			}
			else
			{
				Obj->Location += Obj->Velocity * deltaTime;
				if( Obj->LifeSpan < 1.0 && Obj->LifeSpan > 0.0 )
				{
					Obj->DrawScale *= Obj->LifeSpan / (deltaTime + Obj->LifeSpan);
					Obj->ScaleGlow = Obj->LifeSpan * 0.5;
				}
				else
					Obj->ScaleGlow = 0.5;
				Obj->Velocity.X -= Obj->Velocity.X * deltaTime;
				Obj->Velocity.Y -= Obj->Velocity.Y * deltaTime;
				Obj->Velocity += Obj->Acceleration * deltaTime;
				Obj->Acceleration = -1 * Obj->Velocity;
				Obj->Acceleration.Z = 0;
				if( Obj->Location.Z > Surface )
				{
					if( Ring )
					{
						Obj->Location.Z = Surface;
						Obj->Texture = Ring;
						Obj->LifeSpan = 0.08f;
						Obj->Velocity = FVector(0,0,0);
						((ACTVE_Generator*)Owner)->MMEventLocation = Obj->Location;
						((ACTVE_Generator*)Owner)->bMMEvent = 1;
					}
					else
						Obj->LifeSpan = 0.001f;
				}
			}
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	unguard;
}

void AActor::physWeather( FLOAT deltaTime )
{
	guard(AActor::physWeather);
	FLOAT MaxGlow = 1;
	FVector Wind = FVector(0,0,0);
	if( Cast<ACTVE_Weather>(this) )
	{
		MaxGlow = ((ACTVE_Weather*)this)->MaxScaleGlow;
		if( !((ACTVE_Weather*)this)->bCheckBlocks )
			Wind = ((ACTVE_Weather*)this)->DropVelocity * 0.33f;
		Wind.Z = 0;
	}
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Velocity += (Wind + Obj->Acceleration) * deltaTime;
			Obj->Location += Obj->Velocity * deltaTime;
			if( Obj->LifeSpan < 0.5 && Obj->LifeSpan > 0.0 )
				Obj->ScaleGlow = MaxGlow * Obj->LifeSpan * 2;
			else if( Obj->ScaleGlow < MaxGlow )
				Obj->ScaleGlow += deltaTime;
			if( Obj->LifeSpan > 0 )
			{
				Obj->LifeSpan -= deltaTime;
				if( Obj->LifeSpan <= 0.0 )
				{
					UCTVE_MultiMesh* Dead = Obj;
					Obj = (UCTVE_MultiMesh*)Obj->Next;
					Dead->MarkDeleted();
					continue;
				}
			}
			Obj = (UCTVE_MultiMesh*)Obj->Next;
		}
	}
	else
		debugf( TEXT("Weather has no multimesh.") );
	unguard;
}

/*-----------------------------------------------------------------------------
	Projectiles and turning.
-----------------------------------------------------------------------------*/

void AActor::physProjectile( FLOAT deltaTime, INT Iterations )
{
	guard(AActor::physProjectile);
	if( MultiMesh )
	{
		// What it trails.
		UCTVE_MultiMesh* Obj = (UCTVE_MultiMesh*)MultiMesh->Next;
		while( Obj && !Obj->bDeleted )
		{
			Obj->Location += Obj->Velocity * deltaTime;
			Obj->Velocity += Obj->Acceleration * deltaTime;
			if( Obj->LifeSpan <= 0.0 )
			{
				UCTVE_MultiMesh* Dead = Obj;
				Obj = (UCTVE_MultiMesh*)Obj->Next;
				Dead->MarkDeleted();
			}
			else
			{
				if( Obj->bUse )
				{
					if( Obj->LifeSpan <= 1.0 )
					{
						Obj->ScaleGlow = Obj->LifeSpan;
						Obj->LifeSpan -= deltaTime;
					}
				}
				else if( Obj->LifeSpan <= 1.0 )
				{
					Obj->DrawScale *= Obj->LifeSpan / (deltaTime + Obj->LifeSpan);
					Obj->LifeSpan -= deltaTime;
				}
				Obj = (UCTVE_MultiMesh*)Obj->Next;
			}
		}
	}

	FLOAT remainingTime = deltaTime;
	INT numBounces = 0;
	if( Region.ZoneNumber == 0 )
	{
		GetLevel()->DestroyActor( this );
		return;
	}
	OldLocation = Location;
	bJustTeleported = 0;
	FCheckResult Hit(1.f);
	while( (remainingTime > 0.0) && (Iterations < 8) )
	{
		Iterations++;
		if( Region.Zone->bWaterZone )
			Velocity = Velocity * (1.0 - 0.2 * Region.Zone->ZoneFluidFriction * remainingTime);
		Velocity = Velocity + Acceleration * remainingTime;
		FLOAT timeTick = remainingTime;
		remainingTime = 0;
		if( IsA(AProjectile::StaticClass()) )
		{
			AProjectile* Proj = (AProjectile*)this;
			if( Velocity.SizeSquared() > Proj->MaxSpeed * Proj->MaxSpeed )
			{
				Velocity = Velocity.SafeNormal();
				Velocity *= Proj->MaxSpeed;
			}
		}
		FVector Delta = Velocity * deltaTime;
		Hit.Time = 1;
		GetLevel()->MoveActor( this, Delta, Rotation, Hit );
		if( Hit.Time < 1.0 && !bDeleteMe && !bJustTeleported )
		{
			FVector DesiredDir = Delta.SafeNormal();
			eventHitWall( Hit.Normal, Hit.Actor );
			if( bBounce )
			{
				if( numBounces < 2 )
					remainingTime = timeTick * (1.0 - Hit.Time);
				numBounces++;
				if( Physics == PHYS_Falling )
					physFalling( remainingTime, Iterations );
			}
		}
	}
	if( !bBounce && !bJustTeleported )
		Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

// Turns pitch only.
void AActor::physRotatingPitch( FLOAT deltaTime )
{
	guard(AActor::physicsRotationPitch);
	if( (!bRotateToDesired && !bFixedRotationDir)
		|| (bRotateToDesired && (Rotation.Pitch == DesiredRotation.Pitch)) )
		return;

	FRotator NewRotation = Rotation;
	INT deltaPitch = (INT)(RotationRate.Pitch * deltaTime);
	if( (deltaPitch != 0) && (!bRotateToDesired || (DesiredRotation.Pitch != NewRotation.Pitch)) )
		NewRotation.Pitch = fixedTurn( NewRotation.Pitch, DesiredRotation.Pitch, deltaPitch );

	if( NewRotation != Rotation )
	{
		FCheckResult Hit(1.f);
		GetLevel()->MoveActor( this, FVector(0,0,0), NewRotation, Hit );
	}

	if( bRotateToDesired && (Rotation.Pitch == DesiredRotation.Pitch) && IsProbing(NAME_EndedRotation) )
		eventEndedRotation();
	unguard;
}

// Turns yaw only.
void AActor::physRotatingYaw( FLOAT deltaTime )
{
	guard(AActor::physicsRotationYaw);
	if( (!bRotateToDesired && !bFixedRotationDir)
		|| (bRotateToDesired && (Rotation.Yaw == DesiredRotation.Yaw)) )
		return;

	FRotator NewRotation = Rotation;
	INT deltaYaw = (INT)(RotationRate.Yaw * deltaTime);
	if( (deltaYaw != 0) && (!bRotateToDesired || (DesiredRotation.Yaw != NewRotation.Yaw)) )
		NewRotation.Yaw = fixedTurn( NewRotation.Yaw, DesiredRotation.Yaw, deltaYaw );

	if( NewRotation != Rotation )
	{
		FCheckResult Hit(1.f);
		GetLevel()->MoveActor( this, FVector(0,0,0), NewRotation, Hit );
	}

	if( bRotateToDesired && (Rotation.Yaw == DesiredRotation.Yaw) && IsProbing(NAME_EndedRotation) )
		eventEndedRotation();
	unguard;
}

/*-----------------------------------------------------------------------------
	Pawns.
-----------------------------------------------------------------------------*/

void APawn::performPhysics( FLOAT DeltaSeconds )
{
	guard(APawn::performPhysics);
	FVector OldVelocity = Velocity;
	switch( Physics )
	{
		case PHYS_Newtonian: physNewtonian( DeltaSeconds ); break;
		case PHYS_Walking: physWalking( DeltaSeconds, 0 ); break;
		case PHYS_Falling: physFalling( DeltaSeconds, 0 ); break;
		case PHYS_Flying: physFlying( DeltaSeconds, 0 ); break;
		case PHYS_Swimming: physSwimming( DeltaSeconds, 0 ); break;
		case PHYS_Spider: physSpider( DeltaSeconds, 0 ); break;
		case PHYS_SimpleWalking: physSimpleWalking( DeltaSeconds, 0 ); break;
		case PHYS_Fish: physFish( DeltaSeconds, 0 ); break;
		case PHYS_Interpolating:
		{
			OldLocation = Location;
			physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
		case PHYS_CTVE_Interpolating:
		{
			OldLocation = Location;
			CTVE_physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
	}

	if( Physics == PHYS_Newtonian )
		newtonianRotation( DeltaSeconds );
	else if( (Physics != PHYS_Spider)
		&& (IsA(APlayerPawn::StaticClass()) || (Rotation != DesiredRotation) || (RotationRate.Roll > 0)) )
		physicsRotation( DeltaSeconds, OldVelocity );

	MoveTimer -= DeltaSeconds;
	AvgPhysicsTime = 0.8 * AvgPhysicsTime + 0.2 * DeltaSeconds;

	if( PendingTouch )
	{
		PendingTouch->eventPostTouch( this );
		AActor* OldTouch = PendingTouch;
		PendingTouch = PendingTouch->PendingTouch;
		OldTouch->PendingTouch = NULL;
	}
	unguard;
}

void APawn::newtonianRotation( FLOAT deltaTime )
{
	guard(AActor::newtonianRotation);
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

// Flight without drag.
void APawn::physNewtonian( FLOAT deltaTime )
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

	calcVelocity( AccelDir, deltaTime, AirSpeed, 0, 1, 0, 0 );

	OldLocation = Location;
	bJustTeleported = 0;
	FVector Adjusted = Velocity * deltaTime;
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

// Walks on smooth ground, without stepping up or sliding along anything.
void APawn::physSimpleWalking( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physSimpleWalking);
	Velocity.Z = 0;
	Acceleration.Z = 0;
	FVector AccelDir;
	if( Acceleration.IsZero() )
		AccelDir = Acceleration;
	else
		AccelDir = Acceleration.SafeNormal();
	AccelRate = 300;
	calcVelocity( AccelDir, deltaTime, GroundSpeed, Region.Zone->ZoneGroundFriction, 0, 1, 0 );

	FCheckResult Hit(1.f);
	OldLocation = Location;
	Velocity = Rotation.Vector() * GroundSpeed;
	FVector Dest = Location + Velocity * deltaTime;
	GetLevel()->SingleLineCheck( Hit, this, Dest - FVector(0,0,10), Dest + FVector(0,0,10), TRACE_VisBlocking, GetCylinderExtent() );
	if( Hit.Time != 1.0 )
	{
		FVector Floor = Dest + FVector(0,0,10) - FVector(0,0,10) * 2 * Hit.Time;
		Floor.Z += 2;
		Velocity = (Floor - Location).SafeNormal() * GroundSpeed;
		GetLevel()->MoveActor( this, Velocity * deltaTime, Rotation, Hit );
		if( Hit.Time != 1.0 )
		{
			if( Floor.Z < Dest.Z )
				GetLevel()->MoveActor( this, Dest - Location, Rotation, Hit );
			else
			{
				GetLevel()->MoveActor( this, FVector(0,0,60) * deltaTime, Rotation, Hit );
				FVector Slide = Velocity;
				Slide.Z = 0;
				GetLevel()->MoveActor( this, Slide * deltaTime, Rotation, Hit );
			}
		}
	}
	else
	{
		setPhysics( PHYS_Falling );
		eventFalling();
	}

	GetLevel()->SingleLineCheck( Hit, this, Location - FVector(0,0,10), Location, TRACE_VisBlocking, GetCylinderExtent() );
	if( Hit.Time == 1.0 )
	{
		setPhysics( PHYS_Falling );
		eventFalling();
	}
	else if( Hit.Normal.Z < 0.6 )
		eventHitWall( Hit.Normal, Hit.Actor );
	unguard;
}

/*-----------------------------------------------------------------------------
	The Collective's pawns.
-----------------------------------------------------------------------------*/

void ACTVE_Pawn::performPhysics( FLOAT DeltaSeconds )
{
	guard(ACTVE_Pawn::performPhysics);
	FVector OldVelocity = Velocity;
	FLOAT OldZ = Location.Z;
	switch( Physics )
	{
		case PHYS_Newtonian: physNewtonian( DeltaSeconds ); break;
		case PHYS_Walking: physWalking( DeltaSeconds, 0 ); break;
		case PHYS_Falling: physFalling( DeltaSeconds, 0 ); break;
		case PHYS_Flying: physFlying( DeltaSeconds, 0 ); break;
		case PHYS_Swimming: physSwimming( DeltaSeconds, 0 ); break;
		case PHYS_Spider: physSpider( DeltaSeconds, 0 ); break;
		case PHYS_Interpolating:
		{
			OldLocation = Location;
			physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
		case PHYS_CTVE_Interpolating:
		{
			OldLocation = Location;
			CTVE_physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
	}

	// Steps are smoothed by moving the mesh after the pawn.
	if( Physics == PHYS_Walking && OldZ != Location.Z )
		PivotOffset.Z += OldZ - Location.Z;
	if( PivotOffset.Z != 0.0 )
	{
		PivotOffset.Z -= PivotOffset.Z * Min(1.0, DeltaSeconds * 10.0);
		PrePivot = OriginalPrePivot + PivotOffset;
	}

	if( Physics == PHYS_Newtonian )
		newtonianRotation( DeltaSeconds );
	else if( (Physics != PHYS_Spider)
		&& (IsA(APlayerPawn::StaticClass()) || (Rotation != DesiredRotation) || (RotationRate.Roll > 0)) )
		physicsRotation( DeltaSeconds, OldVelocity );

	MoveTimer -= DeltaSeconds;
	AvgPhysicsTime = 0.8 * AvgPhysicsTime + 0.2 * DeltaSeconds;

	if( PendingTouch )
	{
		PendingTouch->eventPostTouch( this );
		AActor* OldTouch = PendingTouch;
		PendingTouch = PendingTouch->PendingTouch;
		OldTouch->PendingTouch = NULL;
	}
	unguard;
}

// As for other pawns, but pushed off pawns it stands on, and without the
// players' feel for slopes.
void ACTVE_Pawn::physWalking( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_Pawn::physWalking);
	checkSlow(Region.Zone!=NULL);
	if( Region.ZoneNumber == 0 )
	{
		if( Role == ROLE_Authority )
			debugf( TEXT("%s fell out of the world!"), GetName() );
		eventFellOutOfWorld();
		return;
	}

	if( Base && Base->IsA(APawn::StaticClass()) )
	{
		// Off another pawn's head.
		FVector Away = Location - Base->Location;
		Away.Z = 0;
		Acceleration += Away.SafeNormal() * 100;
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
	while( (remainingTime > 0.0) && (Iterations < 4) )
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

// As for other pawns, but an actor that helps navigation may allow higher
// steps.
void ACTVE_Pawn::stepUp( FVector GravDir, FVector DesiredDir, FVector Delta, FCheckResult& Hit )
{
	guard(ACTVE_Pawn::stepUp);
	FVector Down = GravDir * MaxStepHeight;
	FVector Up = -1 * Down;
	for( INT i=0; i<ARRAY_COUNT(Touching); i++ )
		if( Touching[i] && Touching[i]->IsA(ACTVE_NavigationAssist::StaticClass()) )
			if( Cast<ACTVE_NavigationAssist>(Touching[i])->MaxStepHeightOverride > 0.0 )
				Up = FVector(0,0,Cast<ACTVE_NavigationAssist>(Touching[i])->MaxStepHeightOverride);
	GetLevel()->MoveActor( this, Up, Rotation, Hit );
	GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	FLOAT StepTime = Hit.Time;
	if( Hit.Time < 1.0 )
	{
		if( (Abs(Hit.Normal.Z) < 0.2) && (Hit.Time * Delta.SizeSquared() > 144.0) )
		{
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
	if( (Hit.Time < 1.0) && (Hit.Normal.Z < 0.7) )
	{
		FCheckResult BackHit(1.f);
		GetLevel()->MoveActor( this, -Delta * StepTime, Rotation, BackHit );
		GetLevel()->MoveActor( this, Down, Rotation, BackHit );
		processHitWall( Hit.Normal, Hit.Actor );
	}
	if( (Hit.Time < 1.0) && (Hit.Normal.Z < 0.5) )
	{
		Delta = (Down - Hit.Normal * (Down | Hit.Normal)) * (1.0 - Hit.Time);
		if( (Delta | Down) >= 0 )
			GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	}
	unguard;
}

// Goes by the way the pawn accelerates, not where it is bound.
void ACTVE_Pawn::processHitWall( FVector HitNormal, AActor* HitActor )
{
	guard(ACTVE_Pawn::processHitWall);
	if( !HitActor || HitActor->IsA(APawn::StaticClass()) )
		return;
	if( IsA(APawn::StaticClass()) )
	{
		if( Acceleration.IsZero() )
			return;
		FVector Dir;
		if( IsA(APawn::StaticClass()) )
			Dir = Acceleration.SafeNormal();
		else
			Dir = (Destination - Location).SafeNormal();
		if( Physics == PHYS_Walking )
		{
			HitNormal.Z = 0;
			Dir.Z = 0;
		}
		if( MinHitWall < (Dir | HitNormal) )
			return;
		if( !IsProbing(NAME_HitWall) && (Physics != PHYS_Falling) )
		{
			MoveTimer = -1;
			bFromWall = 1;
			return;
		}
	}
	else if( !IsProbing(NAME_HitWall) )
		return;
	eventHitWall( HitNormal, HitActor );
	unguard;
}

/*-----------------------------------------------------------------------------
	Swimming.
-----------------------------------------------------------------------------*/

// Finds where a line from inside the water to outside it crosses the surface,
// by halving it.
void APawn::findWaterLine( FVector Start, FVector& End )
{
	guard(APawn::findWaterLine);
	FVector MidPoint = 0.5f * (Start + End);
	FPointRegion MidRegion = GetLevel()->Model->PointRegion( Level, MidPoint );
	if( MidRegion.Zone->bWaterZone )
		Start = MidPoint;
	else
		End = MidPoint;
	if( (End - Start).SizeSquared() < 0.1 )
	{
		End = Start;
		return;
	}
	findWaterLine( Start, End );
	unguard;
}

// Swims by a delta, not out of the water; leaves what is left of the delta,
// turned along the wall it hit. Returns whether a wall stopped it.
bool APawn::Swim( FVector& Delta, FCheckResult& Hit )
{
	guard(APawn::Swim);
	FCheckResult Hit2(1.f);
	FVector Start = Location;
	GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	Delta *= 1.0 - Hit.Time;
	if( !Region.Zone->bWaterZone )
	{
		FVector End = Location;
		findWaterLine( Start, End );
		End.X = Location.X;
		End.Y = Location.Y;
		GetLevel()->MoveActor( this, End - Location, Rotation, Hit2 );
		if( Hit2.Time < 1.0 )
		{
			GetLevel()->MoveActor( this, Start - Location, Rotation, Hit2 );
			Hit2.Normal.Z = 0;
			Hit.Normal = Hit2.Normal.SafeNormal();
			Hit.Time = 0;
			Delta.Z = 0;
		}
	}
	if( Hit.Time < 1.0 )
	{
		if( (Hit.Normal | Delta.SafeNormal()) < MinHitWall )
		{
			if( IsProbing(NAME_HitWall) )
				eventHitWall( Hit.Normal, Hit.Actor );
			return true;
		}
		Delta -= Hit.Normal * (Delta | Hit.Normal);
	}
	return false;
	unguard;
}

void APawn::physSwimming( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physSwimming);
	FVector OldHitNormal = FVector(0,0,0);
	FCheckResult Hit(1.f);
	OldLocation = Location;
	bJustTeleported = 0;
	FVector AccelDir;
	if( Acceleration.IsZero() )
		AccelDir = Acceleration;
	else
		AccelDir = Acceleration.SafeNormal();
	calcVelocity( AccelDir, deltaTime, WaterSpeed, Region.Zone->ZoneFluidFriction, 1, 0, 1 );

	FVector Delta = (Velocity + Region.Zone->ZoneVelocity) * deltaTime;
	FLOAT Remaining = 1;
	while( Remaining > 0.01 && Iterations < 3 )
	{
		Iterations++;
		if( Swim( Delta, Hit ) )
			break;
		Remaining -= Remaining * Hit.Time;
	}
	Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

void APawn::physFish( FLOAT deltaTime, INT Iterations )
{
	guard(APawn::physFish);
	checkSlow(Region.Zone!=NULL);
	checkSlow(deltaTime>0.f);
	FCheckResult Hit(1.f);
	OldLocation = Location;
	bJustTeleported = 0;
	FVector AccelDir;
	if( Acceleration.IsZero() )
	{
		AccelDir = Acceleration;
	}
	else
	{
		AccelDir = Acceleration.SafeNormal();
	}
	calcVelocity( AccelDir, deltaTime, WaterSpeed, Region.Zone->ZoneFluidFriction, 1, 0, 1 );

	FVector Delta = (Velocity + Region.Zone->ZoneVelocity) * deltaTime;
	FLOAT Remaining = 1;
	while( Remaining > 0.01 && Iterations < 3 )
	{
		Iterations++;
		if( Swim( Delta, Hit ) )
		{
			break;
		}
		Remaining -= Remaining * Hit.Time;
	}
	checkSlow(Remaining>=0.f);

	// On towards its destination.
	FVector Accel;
	Accel = Destination - Location;
	FLOAT Dist = Accel.Size();
	checkSlow(AccelRate>=0.f);
	if( Dist > 20 )
	{
		Accel = Accel * AccelRate / Dist;
		LastSeenPos = Accel;
	}
	else
	{
		Accel = FVector(0,0,0);
	}
	Velocity += Accel * deltaTime;
	FLOAT Speed = Velocity.Size();
	checkSlow(WaterSpeed>0.f);
	if( Speed > WaterSpeed )
	{
		Velocity *= WaterSpeed / Speed;
	}
	Rotation = Velocity.Rotation();
	unguard;
}

/*-----------------------------------------------------------------------------
	The player: what surfaces it can use.
-----------------------------------------------------------------------------*/

void ACTVE_PlayerPawn::performPhysics( FLOAT DeltaSeconds )
{
	guard(ACTVE_PlayerPawn::performPhysics);
	FVector OldVelocity = Velocity;
	switch( Physics )
	{
		case PHYS_Walking: physWalking( DeltaSeconds, 0 ); break;
		case PHYS_Falling: physFalling( DeltaSeconds, 0 ); break;
		case PHYS_Flying: physFlying( DeltaSeconds, 0 ); break;
		case PHYS_Swimming: physSwimming( DeltaSeconds, 0 ); break;
		case PHYS_Clambering: physClambering( DeltaSeconds, 0 ); break;
		case PHYS_Hanging: physHanging( DeltaSeconds, 0 ); break;
		case PHYS_Climbing: physClimbing( DeltaSeconds, 0 ); break;
		case PHYS_Interpolating:
		{
			physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
		case PHYS_CTVE_Interpolating:
		{
			CTVE_physPathing( DeltaSeconds );
			Velocity = (Location - OldLocation)/DeltaSeconds;
			break;
		}
	}
	physicsRotation( DeltaSeconds, OldVelocity );
	MoveTimer -= DeltaSeconds;
	AvgPhysicsTime = 0.8 * AvgPhysicsTime + 0.2 * DeltaSeconds;
	unguard;
}

// The script turns the player.
void ACTVE_PlayerPawn::physicsRotation( FLOAT deltaTime, FVector OldVelocity )
{
	guard(ACTVE_PlayerPawn::physicsRotation);
	unguard;
}

// The height of a BSP node's highest vertex.
FLOAT ACTVE_PlayerPawn::GetNodeHighPoint( INT iNode )
{
	guardSlow(ACTVE_PlayerPawn::GetNodeHighPoint);
	FLOAT High = -100000000;
	if( iNode >= 0 )
	{
		FBspNode* Node = &XLevel->Model->Nodes(iNode);
		if( Node )
		{
			FVert* Verts = &XLevel->Model->Verts(Node->iVertPool);
			for( INT i=0; i<Node->NumVertices; i++ )
			{
				FLOAT Z = GetLevel()->Model->Points(Verts[i].pVertex).Z;
				if( Z > High )
					High = Z;
			}
		}
	}
	return High;
	unguardSlow;
}

// How far a node reaches to both sides of the player, who faces it.
void ACTVE_PlayerPawn::GetNodeXOffsets( FCheckResult& Hit, FLOAT& MinX, FLOAT& MaxX )
{
	guardSlow(ACTVE_PlayerPawn::GetNodeXOffsets);
	FCoords Coords = GMath.UnitCoords / Hit.Normal.Rotation();
	FBspNode* Node = &XLevel->Model->Nodes(Hit.Item);
	FVert* Verts = &XLevel->Model->Verts(Node->iVertPool);
	MinX = 99999;
	MaxX = -99999;
	for( INT i=0; i<Node->NumVertices; i++ )
	{
		FVector Point = GetLevel()->Model->Points(Verts[i].pVertex);
		FVector Offset = (Point - Location).TransformVectorBy( Coords );
		if( Offset.Y < MinX )
			MinX = Offset.Y;
		if( Offset.Y > MaxX )
			MaxX = Offset.Y;
	}
	unguardSlow;
}

void ACTVE_PlayerPawn::GetSurfaceInfo( FCheckResult& Hit, INT& iNode, INT& iSurf, enum ESurfaceHitType& HitType )
{
	guardSlow(ACTVE_PlayerPawn::GetSurfaceInfo);
	iSurf = INDEX_NONE;
	iNode = INDEX_NONE;
	HitType = SHT_None;
	if( Hit.Actor && Hit.Item >= 0 )
	{
		if( Hit.Actor->IsA(ALevelInfo::StaticClass()) )
		{
			HitType = SHT_Wall;
			iNode = Hit.Item;
			FBspNode* Node = &XLevel->Model->Nodes(iNode);
			if( Node )
			{
				iSurf = Node->iSurf;
				FBspSurf* Surf = &XLevel->Model->Surfs(iSurf);
				if( Surf->Texture && Surf->Texture->TexTag == 1 )
					HitType = SHT_Ladder;
			}
		}
		else if( Hit.Actor->IsA(AMover::StaticClass()) )
			HitType = SHT_Mover;
		else
			HitType = SHT_Actor;
	}
	unguardSlow;
}

// Whether a node comes inside a box, given in the box's own axes: Y to the
// sides, Z up and down, and X to the back.
bool ACTVE_PlayerPawn::ClipNodeToBox( INT iNode, FCoords& Coords, FVector& Location, FLOAT X, FLOAT Y, FLOAT Z )
{
	guardSlow(ACTVE_PlayerPawn::ClipNodeToBox);
	FBspNode* Node = &XLevel->Model->Nodes(iNode);
	FVert* Verts = &XLevel->Model->Verts(Node->iVertPool);
	INT Outside[6];
	Outside[0] = 0;
	Outside[1] = 0;
	Outside[2] = 0;
	Outside[3] = 0;
	Outside[4] = 0;
	for( INT i=0; i<Node->NumVertices; )
	{
		FVector Point = GetLevel()->Model->Points(Verts[i].pVertex);
		i++;
		Point = (Point - Location).TransformVectorBy( Coords );
		if( Point.Y < -X )
			Outside[0]++;
		else if( Point.Y > X )
			Outside[1]++;
		if( Point.Z < -Y )
			Outside[2]++;
		else if( Point.Z > Y )
			Outside[3]++;
		if( Point.X < -Z )
			Outside[4]++;
		if( Outside[0] != i && Outside[1] != i && Outside[2] != i && Outside[3] != i && Outside[4] != i && i )
			return true;
	}
	return false;
	unguardSlow;
}

// A hit may name a node that is merely coplanar with the one really hit:
// finds the one in front of the player.
void ACTVE_PlayerPawn::TestHitIntegrity( FCheckResult& Hit, FVector& Dir, FLOAT Radius, FLOAT Height )
{
	guardSlow(ACTVE_PlayerPawn::TestHitIntegrity);
	if( Hit.Item < 0 || (Hit.Actor && Hit.Actor->IsA(AMover::StaticClass())) )
		return;
	FVector Diff = Hit.Normal - XLevel->Model->Nodes(Hit.Item).Plane;
	if( !Diff.IsNearlyZero() )
	{
		if( Abs(Diff.X) > 0.1 || Abs(Diff.Y) > 0.1 || Abs(Diff.Z) > 0.1 )
		{
			Hit.Item = INDEX_NONE;
			return;
		}
		Hit.Normal = XLevel->Model->Nodes(Hit.Item).Plane;
	}
	FVector Facing = -Hit.Normal;
	if( fabs(Facing.Z) > 0.99 )
		return;
	Facing.Z = 0;
	Facing = Facing.SafeNormal();
	FCoords Coords = GMath.UnitCoords / Facing.Rotation();

	// The cylinder's corner, for a wall that isn't along an axis.
	FLOAT MinDir = Min( fabs(Facing.X), fabs(Facing.Y) );
	if( MinDir > 0.0 )
	{
		FLOAT MaxDir = Max( fabs(Facing.X), fabs(Facing.Y) );
		Radius = Radius + MinDir / MaxDir * (sqrt(2 * CollisionRadius * CollisionRadius) - Radius);
	}
	Radius += 0.1;
	INT iNode = Hit.Item;
	while( iNode != INDEX_NONE && !ClipNodeToBox( iNode, Coords, Dir, Radius, Height + 0.1, Radius ) )
		iNode = GetLevel()->Model->Nodes(iNode).iPlane;
	if( iNode != INDEX_NONE )
		Hit.Item = iNode;
	unguardSlow;
}

// Puts the player somewhere else at once. The camera may catch up slowly.
void PlacePlayer( ACTVE_PlayerPawn* Pawn, FVector NewLocation, UBOOL bSmooth )
{
	FVector SavedLocation = Pawn->OldLocation;
	Pawn->GetLevel()->FarMoveActor( Pawn, NewLocation, 1, 1 );
	Pawn->OldLocation = SavedLocation;
	if( bSmooth && Pawn->OldLocation != Pawn->Location )
		Pawn->LocationOffset += Pawn->OldLocation - Pawn->Location;
}

// Moves up an obstacle the player has hit, as high as allowed, going on at
// every surface it finds, then looks for something to stand on there. Returns
// how much of the way there is room for, and notes the ledge.
FLOAT ACTVE_PlayerPawn::TestStepUp( FCheckResult& Hit, FLOAT Radius, FLOAT Height, FVector Start, FVector Dir, FVector Delta )
{
	guardSlow(ACTVE_PlayerPawn::TestStepUp);
	FCheckResult TestHit(1.f);
	FVector Loc = Start;
	FVector Up = FVector(0,0,0);
	FLOAT Depth = 0;
	FLOAT MoveHeight = Dir.Z; // Not used.
	FLOAT MoveDist = appSqrt( Dir.X * Dir.X + Dir.Y * Dir.Y );
	LedgeHeight = Location.Z - CollisionHeight;
	bool bFoundTop = false;
	bool bHitMover = false;
	INT iNode, iSurf;
	ESurfaceHitType HitType;
	GetSurfaceInfo( Hit, iNode, iSurf, HitType );
	SurfaceHitType = HitType;
	while( Loc.Z - Start.Z < Radius && !bHitMover )
	{
		INT OldSurf = iSurf;
		INT OldNode = iNode;
		FLOAT Step;
		if( iNode >= 0 )
		{
			FLOAT NodeHeight = GetNodeHighPoint(iNode);
			NodeHeight -= Loc.Z - Delta.Z;
			Step = Radius - (Loc.Z - Start.Z);
			if( NodeHeight <= Step && NodeHeight >= 0.0 && Hit.Normal.Z <= 0.65 )
			{
				Step = NodeHeight;
				bFoundTop = true;
			}
		}
		else
			Step = Radius - (Loc.Z - Start.Z);

		// Up, and then on.
		Up.Z = Step + 1.0;
		GetLevel()->SingleLineCheck( TestHit, this, Loc + Up, Loc, TRACE_ProjTargets, Delta );
		if( TestHit.Time < 1.0 )
		{
			if( HitType != SHT_Mover )
				break;
			bHitMover = true;
		}
		Loc += Up * TestHit.Time;
		GetLevel()->SingleLineCheck( TestHit, this, Loc + Dir, Loc, TRACE_ProjTargets, Delta );
		Loc += Dir * TestHit.Time;
		Depth += (1.0 - Depth) * TestHit.Time;
		if( TestHit.Time >= 1.0 || TestHit.Item < 0 )
			break;

		// Another surface.
		TestHitIntegrity( TestHit, Loc, Delta.X, Delta.Z );
		GetSurfaceInfo( TestHit, iNode, iSurf, HitType );
		if( iSurf == OldSurf )
		{
			if( iNode == OldNode )
			{
				Depth = 0;
				break;
			}
			iNode = TestHit.Item;
			Dir *= 1.0 - TestHit.Time;
		}
		else
		{
			if( !(Depth < 0.1) )
				break;
			if( Loc.Z - Start.Z != Up.Z )
				break;
			if( (Hit.Normal - TestHit.Normal).IsNearlyZero() )
			{
				TestHitIntegrity( TestHit, Loc, Delta.X, Delta.Z );
				iNode = TestHit.Item;
				Dir *= 1.0 - TestHit.Time;
			}
			else
			{
				if( Depth < 0.01 )
				{
					Depth = 0;
					Hit = TestHit;
				}
				break;
			}
		}
	}
	if( MoveDist * Depth >= 3.0 || Depth >= 0.99 )
	{
		// Down to the top of it.
		Up.Z = -(Loc.Z - Start.Z + 1);
		GetLevel()->SingleLineCheck( TestHit, this, Loc + Up, Loc, TRACE_VisBlocking, Delta );
		if( TestHit.Time < 1.0
			&& (TestHit.Normal.Z > 0.65 || (bFoundTop && ((Depth > 0.1 && TestHit.Time < 0.1) || Hit.Normal == TestHit.Normal))) )
		{
			LedgeItem = TestHit.Item;
			LedgeHeight = TestHit.Location.Z - Delta.Z;
			LedgeNormal = TestHit.Normal;
			if( Height != 0 )
			{
				// The headroom there.
				Loc += Up * TestHit.Time;
				FLOAT Extra = Height - Delta.Z;
				Up.Z = Extra * 2;
				if( Up.Z != 0.0 )
				{
					GetLevel()->SingleLineCheck( TestHit, this, Loc + Up, Loc, TRACE_VisBlocking, Delta );
					HeadRoom = Extra * TestHit.Time + Delta.Z;
				}
				else
					HeadRoom = Height;
			}
			return Depth;
		}
	}
	return 0;
	unguardSlow;
}

// Changes the player's collision height, and keeps its feet where they are.
void ScalePlayer( ACTVE_PlayerPawn* Pawn, FLOAT NewHeight )
{
	guard(ScalePlayer);
	if( Pawn->CollisionHeight != NewHeight )
	{
		if( Pawn->bCollideActors && Pawn->GetLevel() && Pawn->GetLevel()->Hash )
			Pawn->GetLevel()->Hash->RemoveActor( Pawn );
		Pawn->Location.Z += NewHeight - Pawn->CollisionHeight;
		Pawn->CollisionHeight = NewHeight;
		if( Pawn->bCollideActors && Pawn->GetLevel() && Pawn->GetLevel()->Hash )
			Pawn->GetLevel()->Hash->AddActor( Pawn );
	}
	unguard;
}

// Is there level ground behind the ledge, near or a little further?
bool ACTVE_PlayerPawn::TestForStrongLedgeFooting( FVector Location, FVector Dir )
{
	guard(ACTVE_PlayerPawn::TestForStrongLedgeFooting);
	FCheckResult Hit(1.f);
	FVector Down = FVector(0,0,2);
	Dir += -Location * (CollisionRadius + 10.0);
	Dir.Z = LedgeHeight + 1.0;
	GetLevel()->SingleLineCheck( Hit, this, Dir - Down, Dir, TRACE_VisBlocking );
	if( Hit.Time < 1.0 && fabs(Hit.Normal.Z) > 0.9 )
		return true;
	Dir += -Location * 10;
	GetLevel()->SingleLineCheck( Hit, this, Dir - Down, Dir, TRACE_VisBlocking );
	if( Hit.Time < 1.0 && fabs(Hit.Normal.Z) > 0.9 )
		return true;
	Dir += -Location * 4;
	GetLevel()->SingleLineCheck( Hit, this, Dir - Down, Dir, TRACE_VisBlocking );
	if( Hit.Time < 1.0 && fabs(Hit.Normal.Z) > 0.9 )
		return true;
	return false;
	unguard;
}

// Is there a level edge for both hands?
bool ACTVE_PlayerPawn::TestForHandHold( FVector Dir, FVector Start )
{
	guard(ACTVE_PlayerPawn::TestForHandHold);
	FCheckResult Hit(1.f);
	FLOAT Reach = CollisionRadius * 1.6;
	FVector Down = FVector(0,0,2);
	Start.Z = LedgeHeight - 2.0;
	FVector Ahead = -Dir * Reach;
	Ahead.Z = 0;
	GetLevel()->SingleLineCheck( Hit, this, Start + Ahead, Start, TRACE_VisBlocking );
	FLOAT Dot = Hit.Normal.X*Dir.X + Hit.Normal.Y*Dir.Y + Hit.Normal.Z*Dir.Z;
	if( Hit.Time < 1.0 && Dot > 0.99 )
	{
		Dir.Z = 0;
		Start = Hit.Location - Dir * 0.9;
		Start.Z += 3.0;
		FVector Side = (-Dir ^ FVector(0,0,1)) * 8;
		Start += Side;
		GetLevel()->SingleLineCheck( Hit, this, Start - Down, Start, TRACE_VisBlocking );
		if( Hit.Time < 1.0 && fabs(Hit.Normal.Z) > 0.9 )
		{
			Side = Side * 2;
			Start -= Side;
			GetLevel()->SingleLineCheck( Hit, this, Start - Down, Start, TRACE_VisBlocking );
			if( Hit.Time < 1.0 && fabs(Hit.Normal.Z) > 0.9 )
			{
				if( Hit.Actor != Base )
					SetBase( Hit.Actor );
				return true;
			}
		}
	}
	return false;
	unguard;
}

// What to do about a wall the player walked into: duck under it, step up it
// (Height is then how much of the move that made), or, if it is a ledge one
// can hold on to, return true.
bool ACTVE_PlayerPawn::TestForLedge( FCheckResult& Hit, FVector Dir, FLOAT& Height )
{
	guardSlow(ACTVE_PlayerPawn::TestForLedge);
	Height = 0;
	if( Dir.IsNearlyZero() )
		return false;
	FVector MoveDir = Dir.SafeNormal();
	Dir.Z = 0;
	FVector Move2D = Dir;
	FVector Dir2D = Dir.SafeNormal();
	bool bDuck = false;
	FVector Extent = GetCylinderExtent();
	FLOAT DuckHeight = DuckCollisionHeight + 1.0;
	FVector Loc = Location;
	FCheckResult TestHit(1.f);
	FLOAT OldHeight = CollisionHeight;
	FLOAT Reach = 2 * ((AActor*)&StaticClass()->Defaults(0))->CollisionRadius;
	Dir = MoveDir * Reach;
	FVector Step2D = Dir2D * Reach;
	XLevel->Model->DebugSurf1 = Hit.Item;
	TestHitIntegrity( Hit, Loc, CollisionRadius, CollisionHeight );
	XLevel->Model->DebugSurf2 = Hit.Item;
	if( Hit.Item >= 0 && CollisionHeight > DuckHeight && DuckStage == 0 && Physics == PHYS_Walking )
	{
		Loc.Z += DuckHeight - Extent.Z;
		Extent.Z = DuckHeight;
		GetLevel()->SingleLineCheck( TestHit, this, Loc + Dir, Loc, TRACE_ProjTargets, Extent );
		if( TestHit.Time >= 1.0 )
		{
			if( PushToAutoDuckTimer > 0.3 )
				bDuck = true;
		}
		else if( TestHit.Time < 0.1 && TestHit.Item != Hit.Item && TestHit.Item >= 0 && Hit.Normal == TestHit.Normal )
		{
			TestHitIntegrity( TestHit, Loc, CollisionRadius, DuckHeight );
			XLevel->Model->DebugSurf2 = TestHit.Item;
			Hit = TestHit;
		}
	}

	// How high one may reach: for a wall that is faced, all the way up.
	FVector Facing = Rotation.Vector();
	FLOAT MaxStep = MaxStepHeight;
	FVector& Normal = Hit.Normal;
	FLOAT TestHeight = CollisionHeight;
	if( Hit.Item >= 0
		&& Hit.Normal.Z > -0.1 && Hit.Normal.Z < 0.1
		&& (Dir2D | Hit.Normal) < -0.85
		&& (Facing | Hit.Normal) < -0.85
		&& !bIsCrouching
		&& (!GetLevel()->GetLevelInfo()->bNoActionLevel || Physics == PHYS_Climbing) )
	{
		TestHeight = StandCollisionHeight;
		MaxStep = 2 * (ArmCollisionHeight + StandCollisionHeight);
	}
	Height = TestStepUp( Hit, MaxStep, TestHeight, Loc, Step2D, Extent );
	LedgeDepth = Height * Reach;
	FLOAT Rise = LedgeHeight - (Location.Z - CollisionHeight);
	if( Rise > MaxStepHeight + 1.0 )
	{
		if( LedgeDepth > ((AActor*)&StaticClass()->Defaults(0))->CollisionRadius * (Rise > 45 ? 1.6 : 0.5)
			&& LedgeNormal.Z > 0.9
			&& LedgeItem >= 0
			&& TestForStrongLedgeFooting( Normal, Location )
			&& TestForHandHold( Normal, Location ) )
			return true;
	}
	else if( Rise == 0.0 )
	{
		if( bDuck )
		{
			if( CollisionHeightOverride == 0 )
				CollisionHeightOverride = OldHeight;
			ForceDuckLocation = Location + FVector(0,0,DuckCollisionHeight - CollisionHeight);
			bIsCrouching = 1;
			Height = 1;
			return false;
		}
	}
	else if( LedgeDepth < 0.4 * ((AActor*)&StaticClass()->Defaults(0))->CollisionRadius )
	{
		Height = 0;
		return false;
	}
	else
	{
		Height = Clamp( LedgeDepth / 3.0, 0.0, 1.0 );
		if( Height > 0.99 )
		{
			if( !bIsCrouching && HeadRoom < CollisionHeight )
			{
				if( CollisionHeightOverride == 0 )
					CollisionHeightOverride = OldHeight;
				ForceDuckLocation = Location + FVector(0,0,DuckCollisionHeight - CollisionHeight);
				bIsCrouching = 1;
				return false;
			}

			// Step up.
			FVector Up = FVector(0,0,Max(LedgeHeight - (Location.Z - CollisionHeight), 1.f));
			GetLevel()->MoveActor( this, Up, Rotation, TestHit );
			if( Move2D.Size2D() < 3.0 )
				Move2D = Dir2D * 3;
			GetLevel()->MoveActor( this, Move2D, Rotation, TestHit );
			if( TestHit.Time < 0.01 && LedgeNormal.Z < 0.999 )
			{
				DOUBLE MaxUp = MaxStepHeight + 1.0;
				if( Up.Z < MaxUp )
				{
					Up.Z = Up.Z + (MaxUp - Up.Z);
					GetLevel()->MoveActor( this, Up, Rotation, TestHit );
					GetLevel()->MoveActor( this, Move2D, Rotation, TestHit );
				}
			}
			Height = TestHit.Time;
			if( TestHit.Time < 0.01 )
			{
				GetLevel()->MoveActor( this, -Up, Rotation, TestHit );
				Height = 0;
			}
		}
		return false;
	}
	Height = 0;
	return false;
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	The player: walking.
-----------------------------------------------------------------------------*/

// The node the player last stepped onto; -1 for none, -2 in between.
static INT GStepItem = -2;

void ACTVE_PlayerPawn::physWalking( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::physWalking);
	FVector OldHitNormal(0,0,0); // Not used.
	FCheckResult Hit(1.f);
	bStepped = 0;
	bool bNarrow = false;
	for( INT i=0; i<ARRAY_COUNT(Touching); i++ )
		if( Touching[i] && Touching[i]->IsA(ACTVE_NavigationAssist::StaticClass()) )
			if( Cast<ACTVE_NavigationAssist>(Touching[i])->bNarrowOpening )
			{
				// Keep to the middle of a narrow opening.
				ACTVE_NavigationAssist* Nav = Cast<ACTVE_NavigationAssist>(Touching[i]);
				bNarrow = true;
				FVector Step = Acceleration * deltaTime;
				if( Step.Size() > 0.0 )
				{
					FVector ToNav = Nav->Location - Location;
					ToNav.Z = 0;
					if( ToNav.Size() > 0.1 && (ToNav | Step) > 0.0 )
					{
						FVector NavDir = Nav->Rotation.Vector();
						FVector Side = Acceleration - NavDir * (Acceleration | NavDir);
						Acceleration -= Side;
						FVector Closest = Location + NavDir * (ToNav | NavDir);
						FVector Offset = Nav->Location - Closest;
						Offset.Z = 0;
						Acceleration += Offset / deltaTime;
					}
				}
			}
	if( Base && Base->IsA(APawn::StaticClass()) )
	{
		FVector Away = Location - Base->Location;
		Away.Z = 0;
		Acceleration += Away.SafeNormal() * 100;
	}

	Acceleration.Z = 0;
	bJustTeleported = 0;
	PushToAutoDuckTimer += deltaTime;
	FVector AccelDir;
	if( Acceleration.IsZero() )
		AccelDir = Acceleration;
	else
		AccelDir = Acceleration.SafeNormal();
	calcVelocity( AccelDir, deltaTime, GroundSpeed, Region.Zone->ZoneGroundFriction, 0, 1, 0 );

	FVector Move = Velocity;
	Move = Move + Region.Zone->ZoneVelocity;
	FLOAT Speed = Move.Size();
	if( Speed >= Region.Zone->ZoneTerminalVelocity )
	{
		FLOAT Scale = Region.Zone->ZoneTerminalVelocity / Speed;
		Move *= Scale;
	}
	Move = Move * deltaTime;
	FLOAT Remaining = 1;
	FLOAT StepTime;
	Move -= FloorNormal * (Move | FloorNormal);
	Move.IsNearlyZero();
	while( !Move.IsNearlyZero() && Remaining > 0.01 && Iterations < 3 )
	{
		Iterations++;
		GetLevel()->MoveActor( this, Move, Rotation, Hit );
		Remaining -= Hit.Time * Remaining;
		Move *= 1.0 - Hit.Time;
		if( Hit.Time < 1.0 )
		{
			GStepItem = -2;
			if( TestForLedge( Hit, Move, StepTime ) )
			{
				FVector Facing = -Hit.Normal;
				Rotation = Facing.Rotation();
				if( eventChangePhysics( PHYS_Clambering ) )
					return;
			}
			if( StepTime > 0.0 )
			{
				Remaining -= StepTime * Remaining;
				bStepped = 1;
				GStepItem = Hit.Item;
				Move *= 1.0 - StepTime;
			}
			else
			{
				FVector HitNormal = Hit.Normal;
				if( Hit.Item >= 0 && CheckClimbing( Hit, Move, true, false, true, true ) )
				{
					FVector Facing = -Hit.Normal;
					Rotation = Facing.Rotation();
					if( eventChangePhysics( PHYS_Climbing ) )
						return;
				}
				if( Move.IsNearlyZero() )
					break;

				// Along the wall.
				FLOAT MoveSize = appSqrt( Move.X * Move.X + Move.Y * Move.Y + Move.Z * Move.Z );
				FVector MoveDir = Move / MoveSize;
				FLOAT Dot = HitNormal | MoveDir;
				FLOAT Speed2D = Velocity.Size2D();
				Move -= HitNormal * (Dot * MoveSize);
				if( !bNarrow )
				{
					eventHitWall( FVector(Dot,Speed2D,Move.Size2D() * Remaining / deltaTime), Hit.Actor );
					if( Dot < -0.8 )
						break;
				}
			}
		}
	}

	// Down to the floor.
	Move = FVector(0,0,-(MaxStepHeight + 2.0));
	GetLevel()->MoveActor( this, Move, Rotation, Hit );
	if( Hit.Item > 0 )
	{
		FBspNode* Node = &XLevel->Model->Nodes(Hit.Item);
		if( Node )
		{
			FBspSurf* Surf = &XLevel->Model->Surfs(Node->iSurf);
			FloorTexture = Surf->Texture;
		}
	}
	if( Hit.Time < 1.0 && Hit.Normal.Z < 0.65 && !bStepped && GStepItem != Hit.Item )
	{
		// Too steep: slide.
		Move -= Hit.Normal * (Move.X * Hit.Normal.X + (Move.Y * Hit.Normal.Y + Move.Z * Hit.Normal.Z));
		GetLevel()->MoveActor( this, Move, Rotation, Hit );
		if( Hit.Time < 1.0 && Hit.Normal.Z < 0.65 )
			bStepped = 1;
	}
	if( Hit.Time < 1.0 )
	{
		if( Hit.Actor != Base )
			SetBase( Hit.Actor );
		FloorNormal = Hit.Normal;
	}
	if( (Hit.Time >= 1.0 || FloorNormal.Z < 0.65) && !bStepped && (GStepItem == INDEX_NONE || GStepItem != Hit.Item) )
	{
		FloorNormal = FVector(0,0,0);
		GetLevel()->MoveActor( this, Move * -Hit.Time, Rotation, Hit );
		eventFalling();
		if( Physics == PHYS_Walking )
			setPhysics( PHYS_Falling );
		PushToAutoDuckTimer = 0;
	}
	else if( !bJustTeleported )
	{
		if( !bStepped )
			Velocity = (Location - OldLocation) / deltaTime;
		Velocity.Size();
		if( Velocity.Size() > 10.0 )
			PushToAutoDuckTimer = 0;
		FLOAT DeltaZ = OldLocation.Z - Location.Z;
		LocationOffset.Z += DeltaZ;
		PivotOffset.Z += DeltaZ;
	}
	if( Physics == PHYS_Swimming )
		startSwimming( Velocity, 0, 0, 0 );
	unguard;
}

// Slower sideways, backwards, walking, crouching and crawling.
void ACTVE_PlayerPawn::calcVelocity( FVector AccelDir, FLOAT deltaTime, FLOAT maxSpeed, FLOAT friction, INT bFluid, INT bBrake, INT bBuoyant )
{
	guard(ACTVE_PlayerPawn::calcVelocity);
	checkSlow(maxSpeed>=0.f);
	checkSlow(friction>=0.f);
	if( (bWasLeft || bWasRight) && !bWasForward && !bWasBack )
	{
		if( bIsWalking || bIsCrouching )
			maxSpeed *= 0.5;
		else
			maxSpeed *= 0.8;
	}
	else if( !bWasForward && bWasBack )
		maxSpeed *= 0.8;
	if( bIsCrawling )
		maxSpeed *= 0.75;

	FLOAT effectiveFriction = Max((FLOAT)bFluid,friction);
	if( bBrake && Acceleration.IsZero() )
	{
		FVector OldVel = Velocity;
		Velocity = Velocity - (2 * Velocity) * deltaTime * effectiveFriction;
		if( ((OldVel | Velocity) < 0.0)
			|| (Velocity.SizeSquared() < 5) )
			Velocity = FVector(0,0,0);
	}
	else
	{
		FLOAT VelSize = Velocity.Size();
		if( bIsWalking || bIsCrouching )
		{
			if( Acceleration.SizeSquared() > 0.09 * AccelRate * AccelRate )
				Acceleration = AccelDir * AccelRate * 0.3f;
		}
		else if( Acceleration.SizeSquared() > AccelRate * AccelRate )
			Acceleration = AccelDir * AccelRate;
		Velocity = Velocity - (Velocity - AccelDir * VelSize) * deltaTime * effectiveFriction;
	}

	Velocity = Velocity * (1 - bFluid * friction * deltaTime) + Acceleration * deltaTime;

	if( (bIsWalking || bIsCrouching) && (Velocity.SizeSquared() > 0.09 * maxSpeed * maxSpeed) )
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

/*-----------------------------------------------------------------------------
	The player: ledges and ladders.
-----------------------------------------------------------------------------*/

// Pulls the player up a ledge (at DodgeClickTimer's speed), then forward onto
// it.
void ACTVE_PlayerPawn::physClambering( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::physClambering);
	checkSlow(Physics==PHYS_Clambering);
	checkSlow(deltaTime>0.f);
	checkSlow(LedgeHeight>=0.f);
	FCheckResult Hit(1.f);
	Velocity = Acceleration = FVector(0,0,0);
	if( DodgeClickTimer > 0.0 )
	{
		GetLevel()->MoveActor( this, FVector(0,0,DodgeClickTimer) * deltaTime, Rotation, Hit );
		if( Hit.Time < 1.0 )
		{
			eventChangePhysics( PHYS_Falling );
			return;
		}
	}
	FLOAT Above = Location.Z - CollisionHeight - LedgeHeight;
	if( Above >= 0.0 )
	{
		if( DodgeClickTimer > 0.0 )
		{
			FVector Ahead = Rotation.Vector() * 4;
			GetLevel()->MoveActor( this, Ahead, Rotation, Hit );
			if( Hit.Time >= 1.0 || Above > 4.0 )
			{
				eventLanded( Hit.Normal );
			}
		}
		else
		{
			GetLevel()->MoveActor( this, Rotation.Vector() * 120 * deltaTime, Rotation, Hit );
			if( Hit.Time < 1.0 )
			{
				eventChangePhysics( PHYS_Walking );
			}
		}
	}
	unguard;
}

// Whether there is a ladder in front of the player: where it was hit, and at
// its feet, its middle and its head, as asked. Puts the player in front of
// the one it hit.
bool ACTVE_PlayerPawn::CheckClimbing( FCheckResult& Hit, FVector Dir, bool b1, bool b2, bool b3, bool b4 )
{
	guard(ACTVE_PlayerPawn::physClimbing);
	checkSlow(b1 || b2 || b3 || b4);
	checkSlow(GetLevel()!=NULL);
	checkSlow(CollisionRadius>0.f);
	checkSlow(CollisionHeight>4.f);
	FCheckResult TestHit(1.f);
	INT iNode, iSurf;
	ESurfaceHitType HitType;
	if( bIsCrouching )
	{
		return false;
	}
	if( b1 )
	{
		GetSurfaceInfo( Hit, iNode, iSurf, HitType );
		if( HitType != SHT_Ladder )
		{
			return false;
		}
		Dir.Z = 0;
		if( Hit.Normal.Z < -0.1 || Hit.Normal.Z > 0.1 )
		{
			return false;
		}
		if( (Dir.SafeNormal() | Hit.Normal) > 0.85 )
		{
			return false;
		}
		if( (Rotation.Vector() | Hit.Normal) > 0.85 )
		{
			return false;
		}
		Dir = -Hit.Normal * (CollisionRadius * 1.6);
	}
	else
	{
		Dir = Rotation.Vector() * (CollisionRadius * 1.6);
	}
	if( b2 || b4 || b3 )
	{
		FVector Start = Location;
		if( b2 )
		{
			Start.Z = Location.Z - (CollisionHeight - 4.0);
			GetLevel()->SingleLineCheck( TestHit, this, Start + Dir, Start, TRACE_VisBlocking );
			if( TestHit.Time >= 1.0 )
			{
				return false;
			}
			GetSurfaceInfo( TestHit, iNode, iSurf, HitType );
			if( HitType != SHT_Ladder )
			{
				return false;
			}
		}
		if( b3 )
		{
			Start.Z = Location.Z;
			GetLevel()->SingleLineCheck( TestHit, this, Start + Dir, Start, TRACE_VisBlocking );
			if( TestHit.Time >= 1.0 )
			{
				return false;
			}
			GetSurfaceInfo( TestHit, iNode, iSurf, HitType );
			if( HitType != SHT_Ladder )
			{
				return false;
			}
		}
		if( b4 )
		{
			Start.Z = Location.Z + (CollisionHeight - 4.0);
			GetLevel()->SingleLineCheck( TestHit, this, Start + Dir, Start, TRACE_VisBlocking );
			if( TestHit.Time >= 1.0 )
			{
				return false;
			}
			GetSurfaceInfo( TestHit, iNode, iSurf, HitType );
			if( HitType != SHT_Ladder )
			{
				return false;
			}
		}
	}
	if( b1 )
	{
		FLOAT Shift = 0;
		GetLevel()->MoveActor( this, Dir, Rotation, TestHit );
		FLOAT MinX, MaxX;
		GetNodeXOffsets( Hit, MinX, MaxX );
		if( MinX > -12.0 )
		{
			Shift = MinX + 12.0;
		}
		else if( MaxX < 12.0 )
		{
			Shift = MaxX - 12.0;
		}
		Dir = (Hit.Normal ^ FVector(0,0,1)) * -Shift + Hit.Normal * 2;
		PlacePlayer( this, Location + Dir, 1 );
	}
	return true;
	unguard;
}

void ACTVE_PlayerPawn::physClimbing( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::physClimbing);
	FCheckResult Hit(1.f);
	FVector Move = Acceleration * deltaTime;
	if( CheckClimbing( Hit, Move, false, Move.Z < 0.0, false, Move.Z > 0.0 ) )
	{
		GetLevel()->MoveActor( this, Move, Rotation, Hit );
		XLevel->Model->DebugSurf1 = Hit.Item;
		if( Hit.Time < 1.0 && Hit.Normal.Z > 0.0 )
		{
			Velocity.Z = 0;
			processLanded( Hit.Normal, Hit.Actor, (1.0 - Hit.Time) * deltaTime, Iterations );
			return;
		}
	}
	else if( Move.Z > 0.0 )
	{
		// Off the top.
		FVector Ahead = Rotation.Vector() * 4;
		GetLevel()->MoveActor( this, Ahead, Rotation, Hit );
		XLevel->Model->DebugSurf1 = Hit.Item;
		FLOAT StepTime;
		if( Hit.Time < 1.0 && TestForLedge( Hit, Ahead, StepTime ) )
			if( eventChangePhysics( PHYS_Clambering ) )
				return;
	}
	else if( eventChangePhysics( PHYS_Falling ) )
		return;
	Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

// Whether one's hands can reach over a ledge, with room for them all the way;
// finds the height they hold on at.
bool ACTVE_PlayerPawn::TestForHangLedge( FVector Dir, FVector& Location )
{
	guardSlow(ACTVE_PlayerPawn::TestForHangLedge);
	FCheckResult Hit(1.f);
	Dir = Dir * -4;
	Location.Z += StandCollisionHeight + ArmCollisionHeight;
	FVector Up = FVector(0,0,2 * HandCollisionHeight);
	GetLevel()->SingleLineCheck( Hit, this, Location + Up, Location, TRACE_VisBlocking, FVector(CollisionRadius,CollisionRadius,HandCollisionHeight) );
	if( Hit.Time < 1.0 )
		return false;
	Location += Up;
	GetLevel()->SingleLineCheck( Hit, this, Location + Dir, Location, TRACE_VisBlocking, FVector(CollisionRadius,CollisionRadius,HandCollisionHeight) );
	if( Hit.Time < 1.0 )
		return false;
	Location += Dir;
	GetLevel()->SingleLineCheck( Hit, this, Location - Up, Location, TRACE_VisBlocking, FVector(CollisionRadius,CollisionRadius,HandCollisionHeight) );
	Location -= Up * Hit.Time;
	return Hit.Time < 1.0;
	unguardSlow;
}

// Moves along a ledge the player hangs from.
void ACTVE_PlayerPawn::physHanging( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::physHanging);
	FCheckResult Hit(1.f);
	FVector Move = Acceleration * deltaTime;
	FVector Delta = Move;
	FVector Dir = -Rotation.Vector();
	Dir.Z = 0;
	Dir = Dir.SafeNormal();
	FVector HangLocation = Location;
	if( TestForHangLedge( Dir, HangLocation ) )
	{
		GetLevel()->SingleLineCheck( Hit, this, HangLocation + Move, HangLocation, TRACE_VisBlocking, FVector(CollisionRadius,CollisionRadius,HandCollisionHeight) );
		Delta *= Hit.Time;
		if( TestForHandHold( Dir, Location + Delta ) )
			GetLevel()->MoveActor( this, Delta, Rotation, Hit );
	}
	else
		eventFalling();
	Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

/*-----------------------------------------------------------------------------
	The player: falling.
-----------------------------------------------------------------------------*/

void ACTVE_PlayerPawn::processLanded( FVector HitNormal, AActor* HitActor, FLOAT remainingTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::processLanded);
	FloorNormal = HitNormal;
	eventLanded( HitNormal );
	setPhysics( PHYS_Walking, HitActor );
	Acceleration = Acceleration.SafeNormal();
	if( remainingTime > 0.01 )
		physWalking( remainingTime, Iterations );
	unguard;
}

// Falls, and catches hold of ladders and ledges on the way.
void ACTVE_PlayerPawn::physFalling( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::physFalling);
	FVector OldHitNormal = FVector(0,0,0);
	INT Items[4];
	INT NumItems = 0;
	FCheckResult Hit(1.f);
	bJustTeleported = 0;
	FLOAT maxAccel = AirControl * AccelRate;
	FLOAT Speed2D = Velocity.Size2D();
	if( Speed2D < 10.0 )
		maxAccel += (10 - Speed2D) / deltaTime;
	if( Acceleration.SizeSquared() > maxAccel * maxAccel )
	{
		Acceleration = Acceleration.SafeNormal();
		Acceleration = Acceleration * maxAccel;
	}

	// Lighter just off the ground.
	if( FootRegion.Zone->bWaterZone )
	{
		Velocity *= 1 - FootRegion.Zone->ZoneFluidFriction * deltaTime;
		Velocity += (Acceleration + Region.Zone->ZoneGravity * 1.4f) * deltaTime;
	}
	else
		Velocity += (Acceleration + Region.Zone->ZoneGravity * 1.4f) * (Clamp(1.0 - deltaTime * 2.2,0.5,1.0) * deltaTime);
	FLOAT Speed = Velocity.Size();
	if( Speed >= Region.Zone->ZoneTerminalVelocity )
		Velocity *= Region.Zone->ZoneTerminalVelocity / Speed;
	FVector MoveVelocity = Velocity + Region.Zone->ZoneVelocity;
	FVector DesiredDir;
	DesiredDir = MoveVelocity.SafeNormal();
	FVector Move = MoveVelocity * deltaTime;
	FLOAT Remaining = 1;
	INT bStuck = 0;
	while( Remaining > 0.01 && Iterations < 4 )
	{
		Iterations++;
		GetLevel()->MoveActor( this, Move, Rotation, Hit );
		Remaining -= Hit.Time * Remaining;
		if( Physics == PHYS_Swimming )
		{
			startSwimming( Velocity, deltaTime, Remaining * deltaTime, Iterations );
			return;
		}
		if( Hit.Time < 1.0 )
		{
			debugPhysics( TEXT("Falling: moved %f %f %f, hit %f %f %f"), Move.X, Move.Y, Move.Z, Hit.Normal.X, Hit.Normal.Y, Hit.Normal.Z );
			// Between the same surfaces?
			INT i;
			for( i=0; i<NumItems; i++ )
				if( Items[i] == Hit.Item )
					break;
			if( i == NumItems )
				Items[NumItems++] = Hit.Item;
			else
				bStuck = 1;
			if( Hit.Normal.Z > 0.65 || (Velocity.Z <= 1.0 && bStuck && Iterations == 4 && Remaining > 0.99) )
			{
				processLanded( Hit.Normal, Hit.Actor, Remaining * deltaTime, Iterations );
				return;
			}
			if( Iterations == 1 )
			{
				FLOAT Dot = Move.SafeNormal() | Hit.Normal;
				eventHitWall( FVector(Dot,Velocity.Size2D(),0), Hit.Actor );
				Move = (Move - Hit.Normal * (Move | Hit.Normal)) * (1.0 - Hit.Time);
			}
			else
				TwoWallAdjust( DesiredDir, Move, Hit.Normal, OldHitNormal, Hit.Time );
			OldHitNormal = Hit.Normal;
		}
		if( CollisionHeight == ArmCollisionHeight + StandCollisionHeight )
		{
			// The arms are up: feel for something to hold.
			FVector Ahead = Rotation.Vector() * 6;
			if( (Ahead | MoveVelocity) > -1.0 )
			{
				FVector Start = Location;
				Start.Z += StandCollisionHeight;
				GetLevel()->SingleLineCheck( Hit, this, Start + Ahead, Start, TRACE_VisBlocking, FVector(CollisionRadius,CollisionRadius,HandCollisionHeight + ArmCollisionHeight) );
				if( Hit.Time < 1.0 && Hit.Item >= 0 && Hit.Normal.Z > -0.1 && Hit.Normal.Z < 0.1
					&& (Rotation.Vector() | Hit.Normal) < 0.85 )
				{
					if( CheckClimbing( Hit, Ahead, true, false, true, true ) )
					{
						Rotation = (-Hit.Normal).Rotation();
						if( eventChangePhysics( PHYS_Climbing ) )
							return;
					}
					Start += Ahead * Hit.Time;
					Start += Hit.Normal;
					Ahead *= CollisionRadius / 6.0;
					Start.Z -= ArmCollisionHeight;
					FLOAT StepTime = TestStepUp( Hit, 2 * (HandCollisionHeight + ArmCollisionHeight), StandCollisionHeight, Start, Ahead, FVector(CollisionRadius,CollisionRadius,HandCollisionHeight) );
					LedgeDepth = StepTime * CollisionRadius;
					if( LedgeDepth >= 4.0 && LedgeNormal.Z > 0.9 && LedgeItem >= 0 )
					{
						FVector HitNormal = Hit.Normal;
						Start.Z = LedgeHeight - StandCollisionHeight - ArmCollisionHeight;
						GetLevel()->SingleLineCheck( Hit, this, Start, Location, TRACE_ProjTargets, FVector(CollisionRadius,CollisionRadius,CollisionHeight) );
						if( Hit.Time < 1.0 )
						{
							// Nearly there will do.
							FVector Near = Location + (Start - Location) * (Hit.Time * 0.98);
							FVector Short = Near - Start;
							if( Short.SizeSquared2D() < 16.0 )
							{
								Start.X = Near.X;
								Start.Y = Near.Y;
								GetLevel()->SingleLineCheck( Hit, this, Start, Location, TRACE_ProjTargets, FVector(CollisionRadius,CollisionRadius,CollisionHeight) );
							}
						}
						if( Hit.Time >= 1.0 )
						{
							FVector HangLocation = Start;
							if( TestForHangLedge( HitNormal, HangLocation ) && TestForHandHold( HitNormal, Start ) )
							{
								FRotator OldRotation = Rotation;
								Rotation = (-HitNormal).Rotation();
								if( eventChangePhysics( PHYS_Hanging ) )
								{
									PlacePlayer( this, Start, 1 );
									return;
								}
								Rotation = OldRotation;
							}
						}
					}
				}
			}
		}
	}
	Velocity = (Location - OldLocation) / deltaTime;
	unguard;
}

/*-----------------------------------------------------------------------------
	The player: swimming.
-----------------------------------------------------------------------------*/

// The player has fallen into water: finds its surface.
void ACTVE_PlayerPawn::startSwimming( FVector OldVelocity, FLOAT timeTick, FLOAT remainingTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::startSwimming);
	FVector Start = OldLocation;
	FVector End = Location;
	Start.Z += ChestHeight * CollisionHeight;
	End.Z += ChestHeight * CollisionHeight;
	findWaterLine( Start, End );
	unguard;
}

// Finds where a line crosses the water's surface, halving it until there is
// hardly anything left.
void ACTVE_PlayerPawn::findWaterLine( FVector Start, FVector& End )
{
	guard(ACTVE_PlayerPawn::findWaterLine);
	FVector Middle = (Start + End) * 0.5f;
	FPointRegion Region = GetLevel()->Model->PointRegion( Level, Middle );
	if( Region.Zone->bWaterZone )
		Start = Middle;
	else
		End = Middle;
	if( (End - Start).SizeSquared() < 0.1 )
	{
		WaterHeight = -9999999;
		Region = GetLevel()->Model->PointRegion( Level, Start );
		if( Region.Zone->bWaterZone )
		{
			Region = GetLevel()->Model->PointRegion( Level, End );
			if( !Region.Zone->bWaterZone )
				WaterHeight = Start.Z;
		}
		End = Start;
	}
	else
		findWaterLine( Start, End );
	unguard;
}

bool ACTVE_PlayerPawn::Swim( FVector& Delta, FCheckResult& Hit )
{
	guard(ACTVE_PlayerPawn::Swim);
	return false;
	unguard;
}

// Brings a player whose chest has come out of the water back down to its
// surface; returns whether that can't be done, and it has landed.  Finds the
// surface above it too.
INT ACTVE_PlayerPawn::AdjustToWaterSurface( FVector Start, FVector End, FLOAT Height )
{
	guardSlow(ACTVE_PlayerPawn::AdjustToWaterSurface);
	FCheckResult Hit(1.f);
	FVector EndChest = GetChestLocation( End );
	if( !ChestRegion.Zone->bWaterZone )
	{
		FVector StartChest = GetChestLocation( Start );
		FVector Surface = EndChest;
		findWaterLine( Start, Surface );
		FLOAT Above = EndChest.Z - Surface.Z + 0.1f;
		FPointRegion StartRegion = GetLevel()->Model->PointRegion( Level, StartChest );
		FVector Move;
		if( StartChest.Z <= Surface.Z && StartRegion.Zone->bWaterZone )
		{
			FLOAT Alpha = Clamp( 1.f - Above / (EndChest.Z - StartChest.Z), 0.f, 1.f );
			Move = (StartChest - EndChest) * (1.0 - Alpha);
		}
		else
			Move = FVector(0,0,-Above);
		FLOAT OldZ = Location.Z;
		FVector FirstMove( Move.X, Move.Y, Move.Z ); // Not used.
		GetLevel()->MoveActor( this, Move, Rotation, Hit );
		if( Hit.Time < 1.0 && Hit.Normal.Z < 0.65 )
		{
			Move = (Move - Hit.Normal * (Move | Hit.Normal)) * (1.0 - Hit.Time);
			if( Move.Z != 0.f )
				Move *= fabs( (Above - (OldZ - Location.Z)) / Move.Z ) + 0.1f;
			FVector OldHitNormal = Hit.Normal;
			GetLevel()->MoveActor( this, Move, Rotation, Hit );
			if( Hit.Time < 1.0 )
			{
				FVector Down = FVector(0,0,-1);
				TwoWallAdjust( Down, Move, Hit.Normal, OldHitNormal, Hit.Time );
				if( Move.Z != 0.f )
					Move *= fabs( (Above - (OldZ - Location.Z)) / Move.Z ) + 0.1f;
				GetLevel()->MoveActor( this, Move, Rotation, Hit );
			}
		}
		if( !ChestRegion.Zone->bWaterZone )
		{
			eventLanded( FVector(0,0,1) );
			return 1;
		}
		FLOAT Moved = Location.Z - OldZ;
		PivotOffset.Z -= Moved;
		LocationOffset.Z -= Moved;
	}
	FVector Over = Location;
	FLOAT Reach = CollisionHeight + 100.f;
	Over.Z = Reach + Over.Z;
	findWaterLine( Location, Over );
	return 0;
	unguardSlow;
}

// Where the chest is when the player is at a location.
FVector ACTVE_PlayerPawn::GetChestLocation( FVector Offset )
{
	FVector Result = Offset;
	FLOAT Height = (Physics == PHYS_Swimming ? CollisionHeight : StandCollisionHeight) * ChestHeight;
	Result.Z += Height;
	return Result;
}

// Swims, at the surface or under it, and climbs out onto ledges, steps and
// ladders.
void ACTVE_PlayerPawn::physSwimming( FLOAT deltaTime, INT Iterations )
{
	guard(ACTVE_PlayerPawn::physSwimming);
	FVector OldHitNormal = FVector(0,0,-1);
	FCheckResult Hit(1.f);
	bJustTeleported = 0;
	FLOAT SurfaceTime = 1;
	if( AdjustToWaterSurface( Location, Location, 1 ) )
		return;
	bOnWaterSurface = 0;
	if( WaterHeight > -100000.f )
	{
		FLOAT Depth = Clamp( WaterHeight - GetChestLocation( Location ).Z, 0.f, 100.f );
		if( Depth < 100.0 && Acceleration.Z > -240.0 )
		{
			Acceleration.Z = Max( Acceleration.Z, Depth );
			if( Depth < 1.f )
				bOnWaterSurface = 1;
		}
	}
	FVector AccelDir;
	if( Acceleration.IsZero() )
		AccelDir = Acceleration;
	else
		AccelDir = Acceleration.SafeNormal();
	calcVelocity( AccelDir, deltaTime, WaterSpeed, ChestRegion.Zone->ZoneFluidFriction, 1, 0, 1 );
	FVector Move = (Velocity + Region.Zone->ZoneVelocity) * deltaTime;
	FVector DesiredDir;
	DesiredDir = Move.SafeNormal();
	FLOAT Remaining = 1;
	while( Remaining > 0.01 && Iterations < 3 )
	{
		Iterations++;
		FVector Start = Location;
		if( bOnWaterSurface && Move.Z > 0.f && OldHitNormal.Z < 0.65 )
			Move.Z = 0;
		GetLevel()->MoveActor( this, Move, Rotation, Hit );
		if( !bOnWaterSurface )
			if( AdjustToWaterSurface( Start, Start + Move, SurfaceTime ) )
				return;
		if( bOnWaterSurface && Hit.Time < 1.0 )
		{
			FVector Dir = Move;
			XLevel->Model->DebugSurf1 = Hit.Item;
			Dir.Z = 0;
			TestHitIntegrity( Hit, Location, CollisionRadius, CollisionHeight );
			XLevel->Model->DebugSurf2 = Hit.Item;
			FLOAT StepTime;
			if( TestForLedge( Hit, Dir, StepTime ) )
			{
				Rotation = (-Hit.Normal).Rotation();
				if( eventChangePhysics( PHYS_Clambering ) )
					return;
			}
			if( StepTime > 0.0 )
			{
				FCheckResult DownHit(1.f);
				GetLevel()->MoveActor( this, FVector(0,0,-(MaxStepHeight + 2.0)), Rotation, DownHit );
				if( !ChestRegion.Zone->bWaterZone )
				{
					// Out of the water.
					OldLocation = Location;
					eventLanded( Hit.Normal );
					setPhysics( PHYS_Walking );
					return;
				}
			}
			else if( Hit.Item >= 0 && CheckClimbing( Hit, Dir, true, false, true, true ) )
			{
				Rotation = (-Hit.Normal).Rotation();
				if( eventChangePhysics( PHYS_Climbing ) )
					return;
			}
		}
		if( SurfaceTime < Hit.Time )
		{
			Hit.Time = SurfaceTime;
			Hit.Normal = FVector(0,0,-1);
		}
		Remaining -= Hit.Time * Remaining;
		if( Hit.Time < 1.0 )
		{
			if( bOnWaterSurface && Hit.Normal.Z > 0.f && Hit.Normal.Z < 0.65 )
			{
				OldHitNormal = FVector(0,0,-1);
				TwoWallAdjust( DesiredDir, Move, Hit.Normal, OldHitNormal, Hit.Time );
			}
			else if( Iterations == 1 )
				Move = (Move - Hit.Normal * (Move.X * Hit.Normal.X + (Move.Y * Hit.Normal.Y + Move.Z * Hit.Normal.Z))) * (1.0 - Hit.Time);
			else
				TwoWallAdjust( DesiredDir, Move, Hit.Normal, OldHitNormal, Hit.Time );
			OldHitNormal = Hit.Normal;
		}
	}
	if( bOnWaterSurface )
		Velocity.Z = 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
