/*=============================================================================
	CTVE_Weather.cpp: Rain and snow.
=============================================================================*/

#include "EnginePrivate.h"

IMPLEMENT_CLASS(ACTVE_Weather);

// How short a drop's life is cut when it starts inside a block.
#define INSIDE_LIFESPAN 0.0001f

/*-----------------------------------------------------------------------------
	Natives.
-----------------------------------------------------------------------------*/

void ACTVE_Weather::execWeatherTick( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_Weather::execWeatherTick);
	P_GET_FLOAT(DeltaTime);
	P_FINISH;

	// Move towards the wanted intensity, or to none.
	if( bActive )
	{
		if( Intensity < MaxIntensity )
			Intensity += DeltaTime * DeltaIntensityRate;
		else if( Intensity > MaxIntensity )
			Intensity -= DeltaTime * DeltaIntensityRate;
	}
	else if( Intensity > 0.f )
	{
		Intensity -= DeltaTime * DeltaIntensityRate;
	}
	if( Intensity > 1.f )
		Intensity = 1.f;
	if( Intensity <= 0.f )
	{
		Intensity = 0.f;
		bShutDown = 1;
		return;
	}

	// The wind changes now and then, and the drops' velocity follows it.
	if( appFrand() < WindActivity )
	{
		DestWind   = VRand() * MaxLateralMove;
		DestWind.Z = FallRate;
	}
	FVector Delta = DestWind - DropVelocity;
	FLOAT   Size  = Delta.Size();
	if( Size > 0.0 )
		DropVelocity += Delta * Min<FLOAT>( 2500.0 * DeltaTime * WindActivity, Size ) / Size;

	WaitCheckBlocks -= DeltaTime;
	if( WaitCheckBlocks <= 0.f )
		CheckBlocks();
	if( !bCheckBlocks && bInvertWeatherBlockers )
		return;

	// New drops.
	if( MultiMesh )
	{
		if( Intensity > 0.01 )
		{
			FLOAT Rate  = 1.f / (Intensity * 2000.f);
			INT   Count = (INT)(DeltaTime / Rate);
			while( Count-- > 0 )
				Generate();
		}
	}
	else
	{
		debugf( TEXT("Weather bad MultiMesh") );
	}
	unguard;
}

void ACTVE_Weather::execInitialSetUp( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_Weather::execInitialSetUp);
	P_FINISH;

	SeedLocation = Location;
	FLOAT Rate  = 1.f / (Intensity * 2000.f);
	INT   Count = (INT)(1.0 / Rate);
	if( bDebugMode )
	{
		MaxIntensity = 0.f;
		Count        = 4000;
	}
	DropVelocity.X = 0.f;
	DropVelocity.Y = 0.f;
	if( !bCheckBlocks && bInvertWeatherBlockers )
		return;

	// Start with drops all the way down.
	while( Count-- > 0 )
	{
		UCTVE_MultiMesh* MM = Generate();
		FLOAT Time = appFrand() * MM->LifeSpan - 0.001;
		if( Time > 0.f )
		{
			MM->LifeSpan -= Time;
			MM->Location += MM->Velocity * Time;
			if( bDebugMode )
			{
				MM->Velocity     = FVector(0,0,0);
				MM->Acceleration = FVector(0,0,0);
				MM->LifeSpan     = 500.f;
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Drops.
-----------------------------------------------------------------------------*/

// Makes one drop.
UCTVE_MultiMesh* ACTVE_Weather::Generate()
{
	UCTVE_MultiMesh* MM = MultiMesh->NativeCreate( this );
	MM->Acceleration = FVector(0,0,0);
	MM->Location     = RandomWeatherZone();
	MM->DrawScale    = appFrand() * SizeVariance + Size;
	MM->Velocity     = DropVelocity;
	MM->ScaleGlow    = StartScaleGlow;
	MM->Texture      = Texture;
	MM->Velocity.Z  += appFrand() * FallRateVariance;
	MM->Style        = Style;
	MM->LifeSpan     = -1.f * (MM->Location.Z - Location.Z) / MM->Velocity.Z;
	if( MM->LifeSpan < 0.f )
		MM->LifeSpan = INSIDE_LIFESPAN;

	if( !bInvertWeatherBlockers )
	{
		if( bCheckBlocks )
		{
			VerifyMM( MM );
		}
		else
		{
			MM->Acceleration   = VRand() * FallRate * Chaos;
			MM->Acceleration.Z = 0.f;
		}
	}
	else
	{
		// Weather inside the blocks only.
		INT Num = NumCheckBlocks;
		INT i   = appRand() % Num;
		if( i >= 0 && i <= Num )
		{
			if( Block[CheckBlock[i]].bCheck )
			{
				if( Block[CheckBlock[i]].bBox )
					InvertMMBlock( MM, CheckBlock[i] );
				else
					InvertMMRadius( MM, CheckBlock[i] );
			}
		}
	}

	MM->Rotation      = CurrentRotation;
	MM->Rotation.Roll = appRand() % 65536;
	return MM;
}

// A random place for a drop to start.
FVector ACTVE_Weather::RandomWeatherZone()
{
	FVector Spot = SeedLocation;
	Spot.X += appFrand() * SpawnRange - SpawnRange * 0.5;
	Spot.Y += appFrand() * SpawnRange - SpawnRange * 0.5;
	Spot.Z += appFrand() * DropHeightRange + DropHeight;
	return Spot;
}

/*-----------------------------------------------------------------------------
	Blocks.
-----------------------------------------------------------------------------*/

// Finds the blocks near the weather, and whether one shelters the player.
void ACTVE_Weather::CheckBlocks()
{
	SpawnRange       = 1300.f;
	WaitCheckBlocks  = 0.4f;
	bCheckBlocks     = 0;
	bShutDown        = 0;
	NumCheckBlocks   = 0;
	bPlayerSheltered = 0;
	for( INT i=0; i<NumBlocks; i++ )
	{
		FVector Delta;
		Delta.X = SeedLocation.X - Block[i].Pos.X;
		Delta.Y = SeedLocation.Y - Block[i].Pos.Y;
		FLOAT Dist = Delta.Size2D();
		Block[i].bCheck = 0;
		if( Block[i].bBox && Block[i].XSize != 0.f )
		{
			FLOAT Range = CheckBlockRange + Max( SpawnRange, Block[i].SpawnRange ) * 0.5;
			if
			(	Block[i].XSize *  0.5f + Range > Delta.X
			&&	Block[i].XSize * -0.5f - Range < Delta.X
			&&	Block[i].YSize *  0.5f + Range > Delta.Y
			&&	Block[i].YSize * -0.5f - Range < Delta.Y )
			{
				if( BlockSheltersPlayer(i) )
					bPlayerSheltered = 1;
				CheckBlock[NumCheckBlocks] = i;
				NumCheckBlocks++;
				bCheckBlocks = 1;
				Block[i].bCheck = 1;
			}
		}
		else
		{
			FLOAT Range = Block[i].Radius + (CheckBlockRange + Max( SpawnRange, Block[i].SpawnRange ) * 0.5);
			if( Dist < Range )
			{
				if( BlockSheltersPlayer(i) )
					bPlayerSheltered = 1;
				CheckBlock[NumCheckBlocks] = i;
				NumCheckBlocks++;
				bCheckBlocks = 1;
				Block[i].bCheck = 1;
			}
		}
	}
}

// Whether the player is in a block.
bool ACTVE_Weather::BlockSheltersPlayer( INT Index )
{
	FVector Delta = FVector( Location.X, Location.Y, Location.Z + 70.f ) - Block[Index].Pos;
	if( Block[Index].bBox )
	{
		if( Block[Index].XSize != 0.f )
		{
			if
			(	Delta.X < Block[Index].XSize *  0.5f
			&&	Delta.X > Block[Index].XSize * -0.5f
			&&	Delta.Y < Block[Index].YSize *  0.5f
			&&	Delta.Y > Block[Index].YSize * -0.5f
			&&	Delta.Z < Block[Index].ZSize *  0.5f )
				return true;
		}
		else
		{
			if
			(	Delta.X <  Block[Index].Radius
			&&	Delta.X > -Block[Index].Radius
			&&	Delta.Y <  Block[Index].Radius
			&&	Delta.Y > -Block[Index].Radius
			&&	Delta.Z <  Block[Index].Height )
				return true;
		}
	}
	else
	{
		if( Delta.Z < Block[Index].Height && Delta.Size2D() < Block[Index].Radius )
			return true;
	}
	return false;
}

// Ends a drop's life where it meets a box. Returns whether it comes near it.
bool ACTVE_Weather::VerifyMMBlock( UCTVE_MultiMesh* MM, INT Index )
{
	FVector Delta = MM->Location - Block[Index].Pos;
	FLOAT   Drift = MaxLateralMove * MM->LifeSpan;
	if( Block[Index].XSize != 0.f )
	{
		FLOAT XSize = Block[Index].XSize * 0.5;
		FLOAT YSize = Block[Index].YSize * 0.5;
		FLOAT ZSize = Block[Index].ZSize * 0.5;
		if
		(	XSize + Drift > Delta.X
		&&	-XSize - Drift < Delta.X
		&&	YSize + Drift > Delta.Y
		&&	-YSize - Drift < Delta.Y )
		{
			FLOAT Top = ZSize + Block[Index].Pos.Z;
			if
			(	Delta.X < XSize
			&&	Delta.X > -XSize
			&&	Delta.Y < YSize
			&&	Delta.Y > -YSize )
			{
				// Over the box.
				if( Delta.Z < ZSize )
				{
					MM->LifeSpan = INSIDE_LIFESPAN;
					return true;
				}
				FLOAT Time = -1.f * (MM->Location.Z - Top) / MM->Velocity.Z;
				if( Time < MM->LifeSpan )
					MM->LifeSpan = Time;
			}
			else
			{
				// Beside it: the time to the nearer side.
				FLOAT XTime, YTime;
				if( Delta.X > XSize )
					XTime = -1.f * (Delta.X - XSize) / MM->Velocity.X;
				else if( Delta.X < -XSize )
					XTime = (-Delta.X - XSize) / MM->Velocity.X;
				else
					XTime = MM->LifeSpan;
				if( Delta.Y > YSize )
					YTime = -1.f * (Delta.Y - YSize) / MM->Velocity.Y;
				else if( Delta.Y < -YSize )
					YTime = (-Delta.Y - YSize) / MM->Velocity.Y;
				else
					YTime = MM->LifeSpan;
				if( XTime > 0.f )
				{
					if( YTime > 0.f && XTime > YTime )
						XTime = YTime;
				}
				else if( YTime > 0.f )
					XTime = YTime;
				else
					XTime = MM->LifeSpan;
				if( XTime < MM->LifeSpan )
				{
					if( XTime * MM->Velocity.Z + MM->Location.Z > Top )
					{
						// Still above it by then.
						XTime = -1.f * (MM->Location.Z - Top) / MM->Velocity.Z;
						if( XTime < MM->LifeSpan )
							MM->LifeSpan = XTime;
						if( MM->LifeSpan < 0.f )
							MM->LifeSpan = 0.00001f;
					}
					else
						MM->LifeSpan = XTime;
				}
			}
			return true;
		}
	}
	else
	{
		FLOAT Radius = Block[Index].Radius;
		FLOAT Range  = Radius + Drift;
		if( Delta.X < Range && Delta.Y < Range && Delta.X > -Range && Delta.Y > -Range )
		{
			FLOAT Top = Block[Index].Height + Block[Index].Pos.Z;
			if( Delta.X < Radius && Delta.Y < Radius && Delta.X > -Radius && Delta.Y > -Radius )
			{
				if( MM->Location.Z < Top )
				{
					MM->LifeSpan = INSIDE_LIFESPAN;
					return true;
				}
				FLOAT Time = -1.f * (MM->Location.Z - Top) / MM->Velocity.Z;
				Delta = MM->Location + MM->Velocity * Time - Block[Index].Pos;
				if( Delta.X < Radius && Delta.Y < Radius && Delta.X > -Radius && Delta.Y > -Radius && MM->LifeSpan > Time )
					MM->LifeSpan = Time;
			}
			else
			{
				FLOAT XTime, YTime;
				if( Delta.X > Radius )
					XTime = -1.f * (Delta.X - Radius) / MM->Velocity.X;
				else if( -Radius > Delta.X )
					XTime = (-Delta.X - Radius) / MM->Velocity.X;
				else
					XTime = MM->LifeSpan;
				if( Delta.Y > Radius )
					YTime = -1.f * (Delta.Y - Radius) / MM->Velocity.Y;
				else if( -Radius > Delta.Y )
					YTime = (-Delta.Y - Radius) / MM->Velocity.Y;
				else
					YTime = MM->LifeSpan;
				if( XTime > 0.f )
				{
					if( YTime > 0.f && XTime > YTime )
						XTime = YTime;
				}
				else if( YTime > 0.f )
					XTime = YTime;
				else
					XTime = MM->LifeSpan;
				if( XTime < MM->LifeSpan )
				{
					if( XTime * MM->Velocity.Z + MM->Location.Z > Top )
					{
						XTime = -1.f * (MM->Location.Z - Top) / MM->Velocity.Z;
						if( XTime < MM->LifeSpan )
							MM->LifeSpan = XTime;
						if( MM->LifeSpan < 0.f )
							MM->LifeSpan = 0.00001f;
					}
					else
						MM->LifeSpan = XTime;
				}
			}
			return true;
		}
	}
	return false;
}

// The same for a cylinder.
bool ACTVE_Weather::VerifyMMRadius( UCTVE_MultiMesh* MM, INT Index )
{
	FVector Delta = MM->Location - Block[Index].Pos;
	FLOAT Radius = Block[Index].Radius;
	FLOAT Range  = MaxLateralMove * MM->LifeSpan + Radius;
	FLOAT Dist   = Delta.Size2D();
	FLOAT Height = Block[Index].Height + Block[Index].Pos.Z;
	FLOAT* Edge  = &Height;
	FLOAT Top    = *Edge;
	if( Dist < Range )
	{
		if( Dist < Radius )
		{
			// Over it.
			if( MM->Location.Z < Height )
			{
				MM->LifeSpan = INSIDE_LIFESPAN;
				return true;
			}
			FLOAT Time = -1.f * (MM->Location.Z - Top) / MM->Velocity.Z;
			FVector End = MM->Location + MM->Velocity * Time - Block[Index].Pos;
			if( End.Size2D() < Radius && MM->LifeSpan > Time )
				MM->LifeSpan = Time;
		}
		else
		{
			FVector& Vel = MM->Velocity;
			FVector Velocity = Vel;
			FLOAT Time = (Dist - Radius) / Velocity.Size2D();
			if( Time < MM->LifeSpan )
			{
				if( Time * Vel.Z + MM->Location.Z > Top )
				{
					Time = -1.f * (MM->Location.Z - Top) / MM->Velocity.Z;
					if( Time < MM->LifeSpan )
						MM->LifeSpan = Time;
				}
				else
					MM->LifeSpan = Time;
			}
		}
		return true;
	}
	return false;
}

// Moves a drop into a box, to fall through it.
void ACTVE_Weather::InvertMMBlock( UCTVE_MultiMesh* MM, INT Index )
{
	MM->Velocity.X = 0.f;
	MM->Velocity.Y = 0.f;
	if( Block[Index].XSize != 0.f )
	{
		MM->Location.X = (2.0*appFrand() - 1.0) * Block[Index].XSize;
		MM->Location.Y = (2.0*appFrand() - 1.0) * Block[Index].YSize;
		MM->Location.Z = Block[Index].ZSize * 0.5;
		MM->LifeSpan   = -1.0 * Block[Index].ZSize / MM->Velocity.Z;
	}
	else
	{
		MM->Location.X = (2.0*appFrand() - 1.0) * Block[Index].Radius;
		MM->Location.Y = (2.0*appFrand() - 1.0) * Block[Index].Radius;
		MM->Location.Z = Block[Index].Height;
		MM->LifeSpan   = -2.0 * Block[Index].Height / MM->Velocity.Z;
	}
	MM->Location += Block[Index].Pos;
}

// Moves a drop into a cylinder, to fall through it.
void ACTVE_Weather::InvertMMRadius( UCTVE_MultiMesh* MM, INT Index )
{
	FLOAT Radius = appFrand() * Block[Index].Radius;
	MM->Location    = FVector(0,0,0);
	MM->Location.X += (2.0*appFrand() - 1.0) * Block[Index].Radius;
	MM->Location.Y += (2.0*appFrand() - 1.0) * Block[Index].Radius;
	FLOAT Size = MM->Location.Size();
	if( Size > 0.f )
		MM->Location *= Radius / Size;
	MM->Location   += Block[Index].Pos;
	MM->Location.Z += Block[Index].Height;
	MM->Velocity.X  = 0.f;
	MM->Velocity.Y  = 0.f;
	MM->LifeSpan    = -1.0 * (2.0*Block[Index].Height) / MM->Velocity.Z;
}

// Checks a drop against every block near the weather.
void ACTVE_Weather::VerifyMM( UCTVE_MultiMesh* MM )
{
	for( INT i=0; i<NumCheckBlocks; i++ )
	{
		if( Block[CheckBlock[i]].bCheck )
		{
			if( Block[CheckBlock[i]].bBox )
				VerifyMMBlock( MM, CheckBlock[i] );
			else
				VerifyMMRadius( MM, CheckBlock[i] );
		}
	}
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
