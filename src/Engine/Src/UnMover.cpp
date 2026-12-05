/*=============================================================================
	UnMover.cpp: Movers, brushes that move between key positions.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	AMover.
-----------------------------------------------------------------------------*/

AMover::AMover()
{}

void AMover::Spawned()
{
	guard(AMover::Spawned);
	ABrush::Spawned();
	BasePos = Location;
	BaseRot = Rotation;
	unguard;
}

void AMover::PostLoad()
{
	guard(AMover::PostLoad);
	AActor::PostLoad();

	// Positions it can't have been in, so it counts as moved.
	SavedPos = FVector(-12345,-12345,-12345);
	SavedRot = FRotator(123,456,789);

	// Some brushes were saved with broken links.
	if( Brush && Brush->Polys )
		for( INT i=0; i<Brush->Polys->Element.Num(); i++ )
			Brush->Polys->Element(i).iLink = i;
	unguard;
}

// The editor has moved the mover: to a new base if it is at its first key,
// otherwise the key it is at.
void AMover::PostEditMove()
{
	guard(AMover::PostEditMove);
	ABrush::PostEditMove();
	if( KeyNum == 0 )
	{
		BasePos = Location - OldPos;
		BaseRot = Rotation - OldRot;
	}
	else
	{
		KeyPos[KeyNum] = Location - (BasePos + KeyPos[0]);
		KeyRot[KeyNum] = Rotation - (BaseRot + KeyRot[0]);
		OldPos = KeyPos[KeyNum];
		OldRot = KeyRot[KeyNum];
	}
	Location = BasePos + KeyPos[KeyNum];
	unguard;
}

void AMover::PostEditChange()
{
	guard(AMover::PostEditChange);
	ABrush::PostEditChange();
	KeyNum = Clamp( (INT)KeyNum, (INT)0, (INT)ARRAY_COUNT(KeyPos)-1 );
	BasePos = Location - OldPos;
	BaseRot = Rotation - OldRot;
	OldPos = KeyPos[KeyNum];
	OldRot = KeyRot[KeyNum];
	Location = BasePos + OldPos;
	Rotation = BaseRot + OldRot;
	PostEditMove();
	unguard;
}

/*-----------------------------------------------------------------------------
	Raytracing.
-----------------------------------------------------------------------------*/

void AMover::PreRaytrace()
{
	guard(AMover::PreRaytrace);
	ABrush::PreRaytrace();
	SavedPos = FVector(0,0,0);
	SavedRot = FRotator(0,0,0);
	unguard;
}

// Moves to where the mover shadows the world.
void AMover::SetWorldRaytraceKey()
{
	guard(AMover::SetWorldRaytraceKey);
	if( WorldRaytraceKey!=255 )
	{
		WorldRaytraceKey = Clamp((INT)WorldRaytraceKey,0,(INT)ARRAY_COUNT(KeyPos)-1);
		if( bCollideActors && GetLevel()->Hash ) GetLevel()->Hash->RemoveActor( this );
		Location = BasePos + KeyPos[WorldRaytraceKey];
		Rotation = BaseRot + KeyRot[WorldRaytraceKey];
		if( bCollideActors && GetLevel()->Hash ) GetLevel()->Hash->AddActor( this );
		if( GetLevel()->BrushTracker )
			GetLevel()->BrushTracker->Update( this );
	}
	else
	{
		if( GetLevel()->BrushTracker )
			GetLevel()->BrushTracker->Flush( this );
	}
	unguard;
}

// Moves to where the mover itself is lit.
void AMover::SetBrushRaytraceKey()
{
	guard(AMover::SetBrushRaytraceKey);
	BrushRaytraceKey = Clamp((INT)BrushRaytraceKey,0,(INT)ARRAY_COUNT(KeyPos)-1);
	if( bCollideActors && GetLevel()->Hash ) GetLevel()->Hash->RemoveActor( this );
	Location = BasePos + KeyPos[BrushRaytraceKey];
	Rotation = BaseRot + KeyRot[BrushRaytraceKey];
	if( bCollideActors && GetLevel()->Hash ) GetLevel()->Hash->AddActor( this );
	if( GetLevel()->BrushTracker )
		GetLevel()->BrushTracker->Update( this );
	unguard;
}

// Moves back.
void AMover::PostRaytrace()
{
	guard(AMover::PostRaytrace);
	ABrush::PostRaytrace();
	if( bCollideActors && GetLevel()->Hash ) GetLevel()->Hash->RemoveActor( this );
	Location = BasePos + KeyPos[KeyNum];
	Rotation = BaseRot + KeyRot[KeyNum];
	if( bCollideActors && GetLevel()->Hash ) GetLevel()->Hash->AddActor( this );
	SavedPos = FVector(0,0,0);
	SavedRot = FRotator(0,0,0);
	if( GetLevel()->BrushTracker )
		GetLevel()->BrushTracker->Update( this );
	unguard;
}
IMPLEMENT_CLASS(AMover);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
