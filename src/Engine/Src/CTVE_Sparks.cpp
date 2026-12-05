/*=============================================================================
	CTVE_Sparks.cpp: Spark bursts.
=============================================================================*/

#include "EnginePrivate.h"

IMPLEMENT_CLASS(ACTVE_Sparks);

/*-----------------------------------------------------------------------------
	Natives.
-----------------------------------------------------------------------------*/

void ACTVE_Sparks::execSparkTick( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_Sparks::execSparkTick);
	P_GET_FLOAT(DeltaTime);
	P_FINISH;

	if( BurstDelay > 0.f )
	{
		// Between bursts there is no glow.
		LightType = LT_None;
	}
	else
	{
		Burst();
		BurstDelay = appFrand() * MaxWaitTime;
		if( bLightFX )
			LightType = saveLightType;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Bursts.
-----------------------------------------------------------------------------*/

// Throws a random number of sparks from a random place in the emitter's range.
void ACTVE_Sparks::Burst()
{
	FVector Spot = SeedLocation;
	Spot += RangeWidth  * YAxis * (2.0*appFrand() - 1.0);
	Spot += RangeHeight * ZAxis * (2.0*appFrand() - 1.0);
	GetLevel()->FarMoveActor( this, Spot );

	INT Count = appRand() % MaxSparksPerBurst;
	while( Count-- > 0 )
		Generate();

	// The light it casts sits in front of the sparks.
	GetLevel()->FarMoveActor( this, Spot + XAxis * 20.f );
}

// Makes one spark.
UCTVE_MultiMesh* ACTVE_Sparks::Generate()
{
	UCTVE_MultiMesh* Spark = MultiMesh->NativeCreate( this );
	Spark->Acceleration = FVector(0,0,-300);
	Spark->Location     = Location;
	Spark->DrawScale    = appFrand() * SizeVariance + Size;
	Spark->Velocity     = Speed * XAxis * (appFrand() + 0.5) + Speed * YAxis * (appFrand() - 0.5) + Speed * ZAxis * (appFrand() - 0.5);
	Spark->ScaleGlow    = MaxScaleGlow;
	Spark->Style        = STY_Translucent;
	Spark->LifeSpan     = appFrand() * SparkLifeVariance + SparkLife;
	Spark->Rotation     = Rotation;
	Spark->ColorFilter  = Color;
	Spark->Texture      = Texture;
	Spark->bUse         = 0;
	Spark->Phase        = appFrand() * SizeVariance + Size;
	Spark->Angle        = 0.f;
	return Spark;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
