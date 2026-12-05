/*=============================================================================
	UnActCol.cpp: The hash table that finds actors by place, for collision.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	FCollisionHash.
-----------------------------------------------------------------------------*/

//
// Space is cut into cubes, and the actors are listed in the bucket of every
// cube they touch. Several cubes share a bucket; each link keeps its cube.
//
class ENGINE_API FCollisionHash : public FCollisionHashBase
{
public:
	// FCollisionHashBase interface.
	FCollisionHash();
	~FCollisionHash();
	void Tick();
	void AddActor( AActor *Actor );
	void RemoveActor( AActor *Actor );
	FCheckResult* ActorLineCheck( FMemStack& Mem, FVector End, FVector Start, FVector Extent, BYTE ExtraNodeFlags );
	FCheckResult* ActorPointCheck( FMemStack& Mem, FVector Location, FVector Extent, DWORD ExtraNodeFlags );
	FCheckResult* ActorRadiusCheck( FMemStack& Mem, FVector Location, FLOAT Radius, DWORD ExtraNodeFlags );
	FCheckResult* ActorEncroachmentCheck( FMemStack& Mem, AActor* Actor, FVector Location, FRotator Rotation, DWORD ExtraNodeFlags );
	void CheckActorNotReferenced( AActor* Actor );

	// Constants.
	enum { BULK_ALLOC  = 1024              };
	enum { NUM_BUCKETS = 16384             };
	enum { BASIS_BITS  = 8                 };
	enum { BASIS_MASK  = (1<<BASIS_BITS)-1 };
	static constexpr INT GRAN_XY = 256;
	static constexpr INT GRAN_Z  = 256;
	static constexpr INT XY_OFS  = 32768;
	static constexpr INT Z_OFS   = 32768;

	// A bucket's list.
	struct FCollisionLink
	{
		AActor*          Actor;
		FCollisionLink*  Next;
		INT				 iLocation;	// The cube.
	} *Hash[NUM_BUCKETS], *Available;
	TArray<FCollisionLink*> LinksToFree;

	// Statics.
	static UBOOL Inited;
	static INT CollisionTag;
	static INT HashX[NUM_BUCKETS];
	static INT HashY[NUM_BUCKETS];
	static INT HashZ[NUM_BUCKETS];

	// Implementation.
	void GetActorExtent( AActor* Actor, INT& iX0, INT& iX1, INT& iY0, INT& iY1, INT& iZ0, INT& iZ1 );
	void GetHashIndices( FVector Location, INT& iX, INT& iY, INT& iZ )
	{
		iX = Clamp<INT>(appRound( (Location.X + XY_OFS) * (1.f/GRAN_XY) ), 0, NUM_BUCKETS-1 );
		iY = Clamp<INT>(appRound( (Location.Y + XY_OFS) * (1.f/GRAN_XY) ), 0, NUM_BUCKETS-1 );
		iZ = Clamp<INT>(appRound( (Location.Z + Z_OFS ) * (1.f/GRAN_Z ) ), 0, NUM_BUCKETS-1 );
	}
	struct FCollisionLink*& GetHashLink( INT iX, INT iY, INT iZ, INT& iLocation )
	{
		iLocation = iX + (iY << BASIS_BITS) + (iZ << (BASIS_BITS*2));
		return Hash[ HashX[iX] ^ HashY[iY] ^ HashZ[iZ] ];
	}
};

ENGINE_API FCollisionHashBase* GNewCollisionHash()
{
	guard(GNewCollisionHash);
	return new(TEXT("FCollisionHash"))FCollisionHash;
	unguard;
}

// Statics.
UBOOL FCollisionHash::Inited=0;
INT FCollisionHash::CollisionTag=0;
INT FCollisionHash::HashX[NUM_BUCKETS];
INT FCollisionHash::HashY[NUM_BUCKETS];
INT FCollisionHash::HashZ[NUM_BUCKETS];
static INT GActorsAdded=0, GFragsAdded=0, GUsed=0, GChecks=0;

/*-----------------------------------------------------------------------------
	Setup.
-----------------------------------------------------------------------------*/

FCollisionHash::FCollisionHash()
:	Available( NULL )
{
	guard(FCollisionHash::FCollisionHash);

	// The hash tables: numbers in random order.
	if( !Inited )
	{
		Inited = 1;
		INT i;
		for( i=0; i<NUM_BUCKETS; i++ )
		{
			HashX[i] = HashY[i] = HashZ[i] = i;
		}
		for( i=0; i<NUM_BUCKETS; i++ )
		{
			Exchange( HashX[i], HashX[appRand() % NUM_BUCKETS] );
			Exchange( HashY[i], HashY[appRand() % NUM_BUCKETS] );
			Exchange( HashZ[i], HashZ[appRand() % NUM_BUCKETS] );
		}
	}
	for( INT i=0; i<NUM_BUCKETS; i++ )
		Hash[i] = NULL;
	unguard;
}

FCollisionHash::~FCollisionHash()
{
	guard(FCollisionHash::~FCollisionHash);
	for( INT i=0; i<LinksToFree.Num(); i++ )
		appFree( LinksToFree(i) );
	unguard;
}

void FCollisionHash::Tick()
{
	guard(FCollisionHash::Tick);
	GActorsAdded = GFragsAdded = GChecks = 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Adding and removing.
-----------------------------------------------------------------------------*/

// The cubes an actor touches.
void FCollisionHash::GetActorExtent
(
	AActor *Actor,
	INT &X0, INT &X1, INT &Y0, INT &Y1, INT &Z0, INT &Z1
)
{
	guard(FCollisionHash::GetActorExtent);
	FBox Box = Actor->GetPrimitive()->GetCollisionBoundingBox( Actor );
	GetHashIndices( Box.Min, X0, Y0, Z0 );
	GetHashIndices( Box.Max, X1, Y1, Z1 );
	unguard;
}

void FCollisionHash::AddActor( AActor *Actor )
{
	guard(FCollisionHash::AddActor);
	check(Actor->bCollideActors);
	if( Actor->bDeleteMe )
		return;
	CheckActorNotReferenced( Actor );
	GActorsAdded++;

	INT X0,Y0,Z0,X1,Y1,Z1;
	GetActorExtent( Actor, X0, X1, Y0, Y1, Z0, Z1 );
	for( INT X=X0; X<=X1; X++ )
	{
		for( INT Y=Y0; Y<=Y1; Y++ )
		{
			for( INT Z=Z0; Z<=Z1; Z++ )
			{
				INT iLocation;
				FCollisionLink*& Link = GetHashLink( X, Y, Z, iLocation );
				if( !Available )
				{
					// Make a lot of links at once.
					Available = new(TEXT("FCollisionLink"))FCollisionLink[BULK_ALLOC];
					LinksToFree.AddItem( Available );
					for( INT i=0; i<BULK_ALLOC-1; i++ )
						Available[i].Next = &Available[i+1];
					Available[BULK_ALLOC-1].Next = NULL;
				}
				FCollisionLink* NewLink = Available;
				Available               = Available->Next;
				NewLink->Actor          = Actor;
				NewLink->Next           = Link;
				NewLink->iLocation      = iLocation;
				Link                    = NewLink;
				GUsed++;
				GFragsAdded++;
			}
		}
	}
	Actor->ColLocation = Actor->Location;
	unguard;
}

void FCollisionHash::RemoveActor( AActor* Actor )
{
	guard(FCollisionHash::RemoveActor);
	check(Actor->bCollideActors);
	if( Actor->bDeleteMe )
		return;
	if( Actor->Location!=Actor->ColLocation )
		appErrorf( TEXT("%s moved without proper hashing"), Actor->GetFullName() );

	INT X0,Y0,Z0,X1,Y1,Z1;
	GetActorExtent( Actor, X0, X1, Y0, Y1, Z0, Z1 );
	for( INT X=X0; X<=X1; X++ )
	{
		for( INT Y=Y0; Y<=Y1; Y++ )
		{
			for( INT Z=Z0; Z<=Z1; Z++ )
			{
				INT iLocation;
				FCollisionLink** Link = &GetHashLink( X, Y, Z, iLocation );
				while( *Link )
				{
					if( (*Link)->Actor != Actor )
					{
						Link = &(*Link)->Next;
					}
					else
					{
						FCollisionLink* Scrap = *Link;
						*Link                 = (*Link)->Next;
						Scrap->Next           = Available;
						Available             = Scrap;
						GUsed--;
					}
				}
			}
		}
	}
	CheckActorNotReferenced( Actor );
	unguard;
}

/*-----------------------------------------------------------------------------
	Checks; each visits an actor once, however many cubes it touches.
-----------------------------------------------------------------------------*/

FCheckResult* FCollisionHash::ActorPointCheck
(
	FMemStack&		Mem,
	FVector			Location,
	FVector			Extent,
	DWORD			ExtraNodeFlags
)
{
	guard(FCollisionHash::ActorPointCheck);
	FCheckResult* Result=NULL;
	INT X0,Y0,Z0,X1,Y1,Z1;
	GetHashIndices( Location - Extent, X0, Y0, Z0 );
	GetHashIndices( Location + Extent, X1, Y1, Z1 );
	CollisionTag++;
	for( INT X=X0; X<=X1; X++ ) for( INT Y=Y0; Y<=Y1; Y++ ) for( INT Z=Z0; Z<=Z1; Z++ )
	{
		INT iLocation;
		for( FCollisionLink* Link = GetHashLink( X, Y, Z, iLocation ); Link; Link=Link->Next )
		{
			if
			(	Link->Actor->CollisionTag != CollisionTag
			&&	Link->iLocation           == iLocation )
			{
				Link->Actor->CollisionTag = CollisionTag;
				FCheckResult TestHit(1.f);
				if( Link->Actor->GetPrimitive()->PointCheck( TestHit, Link->Actor, Location, Extent, 0 )==0 )
				{
					check(TestHit.Actor==Link->Actor);
					FCheckResult* New = new(GMem)FCheckResult;
					*New = TestHit;
					New->GetNext() = Result;
					Result = New;
				}
			}
		}
	}
	return Result;
	unguard;
}

FCheckResult* FCollisionHash::ActorRadiusCheck
(
	FMemStack&		Mem,
	FVector			Location,
	FLOAT			Radius,
	DWORD			ExtraNodeFlags
)
{
	guard(FCollisionHash::ActorVisRadiusCheck);
	FCheckResult* Result=NULL;
	INT X0,Y0,Z0,X1,Y1,Z1;
	GetHashIndices( Location - FVector(Radius,Radius,Radius), X0, Y0, Z0 );
	GetHashIndices( Location + FVector(Radius,Radius,Radius), X1, Y1, Z1 );
	CollisionTag++;
	FLOAT RadiusSq = Radius * Radius;
	for( INT X=X0; X<=X1; X++ ) for( INT Y=Y0; Y<=Y1; Y++ ) for( INT Z=Z0; Z<=Z1; Z++ )
	{
		INT iLocation;
		for( FCollisionLink* Link = GetHashLink( X, Y, Z, iLocation ); Link; Link=Link->Next )
		{
			if
			(	Link->Actor->CollisionTag != CollisionTag
			&&	Link->iLocation           == iLocation )
			{
				Link->Actor->CollisionTag = CollisionTag;
				if( (Link->Actor->Location - Location).SizeSquared() < RadiusSq )
				{
					FCheckResult* New = new(GMem)FCheckResult;
					New->Actor = Link->Actor;
					New->GetNext() = Result;
					Result = New;
				}
			}
		}
	}
	return Result;
	unguard;
}

// The actors an actor would touch somewhere else.
FCheckResult* FCollisionHash::ActorEncroachmentCheck
(
	FMemStack&		Mem,
	AActor*			Actor,
	FVector			Location,
	FRotator		Rotation,
	DWORD			ExtraNodeFlags
)
{
	guard(FCollisionHash::ActorEncroachmentCheck);
	check(Actor!=NULL);

	// Put it there.
	Exchange( Location, Actor->Location );
	Exchange( Rotation, Actor->Rotation );

	INT X0,Y0,Z0,X1,Y1,Z1;
	GetActorExtent( Actor, X0, X1, Y0, Y1, Z0, Z1 );
	FCheckResult *Result, **PrevLink = &Result;
	CollisionTag++;
	for( INT X=X0; X<=X1; X++ ) for( INT Y=Y0; Y<=Y1; Y++ ) for( INT Z=Z0; Z<=Z1; Z++ )
	{
		INT iLocation;
		for( FCollisionLink* Link = GetHashLink( X, Y, Z, iLocation ); Link; Link=Link->Next )
		{
			if
			(	Link->Actor->CollisionTag != CollisionTag
			&&	Link->iLocation           == iLocation )
			{
				Link->Actor->CollisionTag = CollisionTag;
				FCheckResult TestHit(1.f);
				if
				(	!Link->Actor->IsMovingBrush()
				&&	Link->Actor!=Actor
				&&	Actor->GetPrimitive()->PointCheck( TestHit, Actor, Link->Actor->Location, Link->Actor->GetCylinderExtent(), 0 )==0 )
				{
					TestHit.Actor     = Link->Actor;
					TestHit.Primitive = NULL;
					*PrevLink         = new(GMem)FCheckResult;
					**PrevLink        = TestHit;
					PrevLink          = &(*PrevLink)->GetNext();
				}
			}
		}
	}

	// And back.
	Exchange( Location, Actor->Location );
	Exchange( Rotation, Actor->Rotation );

	*PrevLink = NULL;
	return Result;
	unguard;
}

FCheckResult* FCollisionHash::ActorLineCheck
(
	FMemStack&		Mem,
	FVector			End,
	FVector			Start,
	FVector			Size,
	BYTE			ExtraNodeFlags
)
{
	guard(FCollisionHash::ActorLineCheck);
	FCheckResult* Result=NULL;
	CollisionTag++;
	INT X0,Y0,Z0,X1,Y1,Z1,X;
	FBox Box( FBox(0) + Start + End );
	GetHashIndices( Box.Min - Size, X0, Y0, Z0 );
	GetHashIndices( Box.Max + Size, X1, Y1, Z1 );
	for( X=X0; X<=X1; X++ )
	{
		for( INT Y=Y0; Y<=Y1; Y++ )
		{
			for( INT Z=Z0; Z<=Z1; Z++ )
			{
				INT iLocation;
				for( FCollisionLink* Link = GetHashLink( X, Y, Z, iLocation ); Link; Link=Link->Next )
				{
					if
					(	Link->Actor->CollisionTag != CollisionTag
					&&	Link->iLocation           == iLocation )
					{
						FCheckResult Hit(0);
						Link->Actor->CollisionTag = CollisionTag;
						if( Link->Actor->GetPrimitive()->LineCheck( Hit, Link->Actor, End, Start, Size, ExtraNodeFlags )==0 )
						{
							FCheckResult* Link = new(Mem)FCheckResult(Hit);
							Link->GetNext() = Result;
							Result = Link;
						}
					}
				}
			}
		}
	}
	return Result;
	unguard;
}

void FCollisionHash::CheckActorNotReferenced( AActor* Actor )
{
	guardSlow(FCollisionHash::CheckActorNotReferenced);
	if( DO_GUARD_SLOW )
		for( INT i=0; i<NUM_BUCKETS; i++ )
			for( FCollisionLink* Link=Hash[i]; Link; Link=Link->Next )
				if( Link->Actor == Actor )
					appErrorf( TEXT("%s has collision hash fragments"), Actor->GetFullName() );
	unguardfSlow(( TEXT("(%s)"), Actor->GetFullName() ));
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
