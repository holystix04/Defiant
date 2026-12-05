/*=============================================================================
	UnPrim.cpp: Primitives, what actors look like to rendering and collision.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	UPrimitive.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UPrimitive);

void UPrimitive::Serialize( FArchive& Ar )
{
	guard(UPrimitive::Serialize);
	Super::Serialize( Ar );
	Ar << BoundingBox << BoundingSphere;
	unguard;
}

/*-----------------------------------------------------------------------------
	Bounds: an actor's collision cylinder, or the primitive's own.
-----------------------------------------------------------------------------*/

FBox UPrimitive::GetCollisionBoundingBox( const AActor* Owner ) const
{
	guard(UPrimitive::GetCollisionBoundingBox);
	if( Owner )
	{
		FVector Extent( Owner->CollisionRadius+1.f, Owner->CollisionRadius+1.f, Owner->CollisionHeight+1.f );
		return FBox( Owner->Location - Extent, Owner->Location + Extent );
	}
	else return BoundingBox;
	unguard;
}

FBox UPrimitive::GetRenderBoundingBox( const AActor* Owner, UBOOL Exact )
{
	guard(UPrimitive::GetRenderBoundingBox);
	if( Owner )
	{
		FVector Extent( Owner->CollisionRadius+1.f, Owner->CollisionRadius+1.f, Owner->CollisionHeight+1.f );
		return FBox( Owner->Location - Extent, Owner->Location + Extent );
	}
	else return BoundingBox;
	unguard;
}

FSphere UPrimitive::GetRenderBoundingSphere( const AActor* Owner, UBOOL Exact )
{
	guard(UPrimitive::GetRenderBoundingSphere);
	if( Owner )
		return FSphere( Owner->Location, appSqrt(Square(Owner->CollisionRadius) + Square(Owner->CollisionHeight)) );
	else
		return BoundingSphere;
	unguard;
}

/*-----------------------------------------------------------------------------
	Collision with an actor's cylinder.
-----------------------------------------------------------------------------*/

UBOOL UPrimitive::PointCheck
(
	FCheckResult&	Result,
	AActor*			Owner,
	FVector			Location,
	FVector			Extent,
	DWORD			ExtraNodeFlags
)
{
	guard(UPrimitive::PointCheck);
	if
	(	Owner
	&&	Square(Owner->Location.Z-Location.Z)                                      < Square(Owner->CollisionHeight+Extent.Z)
	&&	Square(Owner->Location.X-Location.X)+Square(Owner->Location.Y-Location.Y) < Square(Owner->CollisionRadius+Extent.X) )
	{
		Result.Actor    = Owner;
		Result.Normal   = (Location - Owner->Location).SafeNormal();
		if     ( Result.Normal.Z < -0.5 ) Result.Location = FVector( Location.X, Location.Y, Owner->Location.Z - Extent.Z);
		else if( Result.Normal.Z > +0.5 ) Result.Location = FVector( Location.X, Location.Y, Owner->Location.Z - Extent.Z);
		else                              Result.Location = (Owner->Location - Extent.X * (Result.Normal*FVector(1,1,0)).SafeNormal()) + FVector(0,0,Location.Z);
		return 0;
	}
	else return 1;
	unguard;
}

UBOOL UPrimitive::LineCheck
(
	FCheckResult&	Result,
	AActor*			Owner,
	FVector			End,
	FVector			Start,
	FVector			Extent,
	DWORD			ExtraNodeFlags
)
{
	guard(UPrimitive::LineCheck);
	if( !Owner )
		return 1;

	// The cylinder, grown by the extent.
	FVector NetExtent = Extent + Owner->GetCylinderExtent();

	// Reject lines that stay on one side of it.
	FLOAT MaxX = Owner->Location.X + NetExtent.X;
	if( Start.X>MaxX && End.X>MaxX )
		return 1;
	FLOAT MinX = Owner->Location.X - NetExtent.X;
	if( Start.X<MinX && End.X<MinX )
		return 1;
	FLOAT MaxY = Owner->Location.Y + NetExtent.Y;
	if( Start.Y>MaxY && End.Y>MaxY )
		return 1;
	FLOAT MinY = Owner->Location.Y - NetExtent.Y;
	if( Start.Y<MinY && End.Y<MinY )
		return 1;
	FLOAT TopZ = Owner->Location.Z + NetExtent.Z;
	if( Start.Z>TopZ && End.Z>TopZ )
		return 1;
	FLOAT BotZ = Owner->Location.Z - NetExtent.Z;
	if( Start.Z<BotZ && End.Z<BotZ )
		return 1;

	// The part of the line between top and bottom.
	FLOAT T0=0.f, T1=1.f;
	if( Start.Z>TopZ && End.Z<TopZ )
	{
		FLOAT T = (TopZ - Start.Z)/(End.Z - Start.Z);
		if( T > T0 )
		{
			T0 = T;
			Result.Normal = FVector(0,0,1);
		}
	}
	else if( Start.Z<TopZ && End.Z>TopZ )
		T1 = ::Min( T1, (TopZ - Start.Z)/(End.Z - Start.Z) );
	if( Start.Z<BotZ && End.Z>BotZ )
	{
		FLOAT T = (BotZ - Start.Z)/(End.Z - Start.Z);
		if( T > T0 )
		{
			T0 = T;
			Result.Normal = FVector(0,0,-1);
		}
	}
	else if( Start.Z>BotZ && End.Z<BotZ )
		T1 = ::Min( T1, (BotZ - Start.Z)/(End.Z - Start.Z) );
	if( T0 >= T1 )
		return 1;

	// Seen from above, where the line meets the circle.
	FLOAT   Kx        = Start.X - Owner->Location.X;
	FLOAT   Ky        = Start.Y - Owner->Location.Y;
	FLOAT   Vx        = End.X - Start.X;
	FLOAT   Vy        = End.Y - Start.Y;
	FLOAT   A         = Vx*Vx + Vy*Vy;
	FLOAT   B         = 2.f * (Kx*Vx + Ky*Vy);
	FLOAT   C         = Kx*Kx + Ky*Ky - Square(NetExtent.X);
	FLOAT   Discrim   = B*B - 4.0*A*C;

	// From inside, only moving farther in is blocked.
	if( C<Square(1.0) && Start.Z>BotZ && Start.Z<TopZ )
	{
		FLOAT Dir = ((End-Start)*FVector(1,1,0)) | (Start-Owner->Location);
		if( Dir < -0.1 )
		{
			Result.Time      = 0.f;
			Result.Location  = Start;
			Result.Normal    = ((Start-Owner->Location)*FVector(1,1,0)).SafeNormal();
			Result.Actor     = Owner;
			Result.Primitive = NULL;
			return 0;
		}
		else return 1;
	}
	if( Discrim < 0 )
		return 1;

	// A line that is nearly vertical.
	if( A < Square(0.0001) )
	{
		if( C > 0 )
			return 1;
	}
	else
	{
		Discrim   = appSqrt(Discrim);
		FLOAT R2A = 0.5/A;
		T1        = ::Min( T1, +(Discrim-B) * R2A );
		FLOAT T   = -(Discrim+B) * R2A;
		if( T > T0 )
		{
			T0 = T;
			Result.Normal   = (Start + (End-Start)*T0 - Owner->Location);
			Result.Normal.Z = 0;
			Result.Normal.Normalize();
		}
		if( T0 >= T1 )
			return 1;
	}
	Result.Time      = Clamp( T0-0.001, 0.0, 1.0 );
	Result.Location  = Start + (End-Start) * Result.Time;
	Result.Actor     = Owner;
	Result.Primitive = NULL;
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
