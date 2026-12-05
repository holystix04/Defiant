/*=============================================================================
	CTVE_ChainSpark.cpp: Arcs that jump between two points.
=============================================================================*/

#include "EnginePrivate.h"

IMPLEMENT_CLASS(ACTVE_ChainSpark);

/*-----------------------------------------------------------------------------
	Natives.
-----------------------------------------------------------------------------*/

void ACTVE_ChainSpark::execForceUpdate( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_ChainSpark::execForceUpdate);
	P_GET_FLOAT(DeltaTime);
	P_FINISH;

	Update();
	unguard;
}

void ACTVE_ChainSpark::execChainSparkTick( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_ChainSpark::execChainSparkTick);
	P_GET_FLOAT(DeltaTime);
	P_FINISH;

	if( bGrows )
	{
		Growth += DeltaTime * GrowthRate;
		if( Growth > 1.0 )
		{
			Growth = 1.f;
			bGrows = 0;
		}
		bUpdate = 1;
	}
	else
	{
		Growth = 1.f;
	}

	if( bTravels )
	{
		StartLoc  += StartVelocity  * DeltaTime;
		FinishLoc += FinishVelocity * DeltaTime;
		bUpdate = 1;
	}

	if( bFade )
	{
		// Fade once, then go.
		ScaleGlow -= DeltaTime * FadeSpeed;
		LightBrightness = (INT)(ScaleGlow * 100.f);
		if( ScaleGlow < 0.0 )
			GetLevel()->DestroyActor( this );
	}
	else if( bCycleFade )
	{
		// Fade up and down between the two limits.
		if( bFadePlus )
		{
			ScaleGlow += DeltaTime * FadeSpeed;
			if( ScaleGlow > MaxGlow )
			{
				bFadePlus = 0;
				ScaleGlow = MaxGlow;
			}
		}
		else
		{
			ScaleGlow -= DeltaTime * FadeSpeed;
			if( ScaleGlow < MinGlow )
			{
				bFadePlus = 1;
				ScaleGlow = MinGlow;
			}
		}
	}

	if( bUpdate )
		Update();
	unguard;
}

/*-----------------------------------------------------------------------------
	The arc.
-----------------------------------------------------------------------------*/

// A point of the arc's Bezier curve.
FVector ACTVE_ChainSpark::BezierPos( FLOAT Alpha )
{
	FLOAT Square = Alpha * Alpha;
	FLOAT Cube   = Square * Alpha;
	FLOAT W1 = 3.f*Alpha - 6.f*Square + 3.f*Cube;
	FLOAT W2 = 3.f*Square - 3.f*Cube;

	FVector Pos;
	Pos.X = W1*P1.X + W2*P2.X + Cube*P3.X;
	Pos.Y = W1*P1.Y + W2*P2.Y + Cube*P3.Y;
	Pos.Z = W1*P1.Z + W2*P2.Z + Cube*P3.Z;
	return Pos + StartLoc;
}

// Picks a random direction across the arc for its sine wave.
void ACTVE_ChainSpark::DetermineAlter()
{
	if( bSinVariation )
	{
		FVector Dir = P3 - P1;
		FCoords Coords = GMath.UnitCoords / Dir.Rotation();
		Alter  = Coords.YAxis * (2.0*appFrand() - 1.0);
		Alter += Coords.ZAxis * (2.0*appFrand() - 1.0);
		FLOAT Size = Alter.Size();
		if( Size > 0.f )
			Alter *= Amplitude / Size;
		SinScale = WaveLengths * 6.28;
	}
}

// Passes the arc's shape on to its mesh.
void ACTVE_ChainSpark::Update()
{
	if( MultiMesh )
	{
		UCTVE_MultiMesh* Mesh = MultiMesh;
		Mesh->Location     = startPath;
		Mesh->Velocity     = FinishLoc + FinishPath - StartLoc;
		Mesh->Acceleration = FinishLoc - StartLoc;
		Mesh->Phase        = Growth / (NumSegments-1);
		Mesh->Vect2        = StartLoc;
		Mesh->bUse         = bSinVariation;
		if( bSinVariation )
		{
			DetermineAlter();
			Mesh->AxisScale = Alter;
			Mesh->Angle     = SinScale;
		}
		GetLevel()->FarMoveActor( this, (StartLoc + FinishLoc) * 0.5f );
	}
}

/*-----------------------------------------------------------------------------
	Jumping.
-----------------------------------------------------------------------------*/

// Whether an end of the arc moves about.
bool ACTVE_ChainSpark::DoJumps()
{
	if( bStartJumps || bEndJumps )
		return true;
	return false;
}

void ACTVE_ChainSpark::HandleJumping( FLOAT DeltaTime )
{
}

/*-----------------------------------------------------------------------------
	Segments.
-----------------------------------------------------------------------------*/

void ACTVE_ChainSpark::execSpawnChain( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_ChainSpark::execSpawnChain);
	P_FINISH;

	for( INT i=0; i<NumSegments; i++ )
		Generate();
	unguard;
}

// Makes one segment.
UCTVE_MultiMesh* ACTVE_ChainSpark::Generate()
{
	UCTVE_MultiMesh* Segment = MultiMesh->NativeCreate( this );
	Segment->Use1        = SpikeMag;
	Segment->Use2        = EndSpikeMag;
	Segment->Vect1.Z     = -999999.f;
	Segment->Vect2.Z     = -999999.f;
	Segment->ColorFilter = SparkColor;
	Segment->Style       = STY_Translucent;
	Segment->DrawScale   = 1.f;
	Segment->ScaleGlow   = 1.f;
	Segment->AxisScale   = AxisScale;
	return Segment;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
