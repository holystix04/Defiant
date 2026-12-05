/*=============================================================================
	UnCache.cpp: FMemCache, the memory cache for textures, lighting and the
	like. Items live in one block of memory, kept as a list in address
	order; free space is an item with Id 0. Locked items cost "infinitely"
	much to throw out.
=============================================================================*/

#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	Starting up and shutting down.
-----------------------------------------------------------------------------*/

// Sets the cache up over BytesToAllocate bytes (at Start, or allocated),
// tracking at most MaxItems items; with SegmentSize, no item crosses a
// SegmentSize boundary.
void FMemCache::Init( INT BytesToAllocate, INT MaxItems, void* Start, INT SegmentSize )
{
	guard(FMemCache::Init);
	check( Initialized==0 );

	MemTotal   = BytesToAllocate;
	ItemsTotal = MaxItems;
	MruId      = 0;
	MruItem    = NULL;

	CacheMemory = Start ? (BYTE*)Start : new(TEXT("CacheMemory"))BYTE[BytesToAllocate];
	ItemMemory  = new(TEXT("CacheItems"))FCacheItem[MaxItems];

	// Every item starts out unused.
	FCacheItem** PrevLink = &UnusedItems;
	{for( INT i=0; i<MaxItems; i++ )
	{
		*PrevLink = &ItemMemory[i];
		PrevLink  = &ItemMemory[i].LinearNext;
	}}
	*PrevLink = NULL;

	// One free item per segment.
	FCacheItem* Prev    = NULL;
	INT         Segment = 0;
	if( SegmentSize==0 )
	{
		FCacheItem* ThisItem = UnusedItems;
		CreateNewFreeSpace( CacheMemory, CacheMemory + BytesToAllocate, NULL, NULL, Segment );
		Prev = ThisItem;
		Segment++;
	}
	else
	{
		for( Segment=0; Segment*SegmentSize<BytesToAllocate; Segment++ )
		{
			FCacheItem* ThisItem = UnusedItems;
			CreateNewFreeSpace
			(
				CacheMemory + Segment * SegmentSize,
				CacheMemory + Segment * SegmentSize + Min(SegmentSize,BytesToAllocate - Segment * SegmentSize),
				Prev,
				NULL,
				Segment
			);
			Prev = ThisItem;
		}
	}

	// An empty item marks the end.
	LastItem = UnusedItems;
	CreateNewFreeSpace( CacheMemory + BytesToAllocate, CacheMemory + BytesToAllocate, Prev, NULL, Segment );

	{for( INT i=0; i<HASH_COUNT; i++ )
		HashItems[i] = NULL;}

	Initialized=1;
	CheckState();
	unguard;
}

void FMemCache::Exit( UBOOL FreeMemory )
{
	guard(FMemCache::Exit);
	if( Initialized )
	{
		CheckState();
		delete ItemMemory;
		if( FreeMemory )
			appFree( CacheMemory );
		Initialized = 0;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Items.
-----------------------------------------------------------------------------*/

// Joins First's next item into First, and returns First.
FMemCache::FCacheItem* FMemCache::MergeWithNext( FCacheItem* First )
{
	guardSlow(FMemCache::MergeWithNext);
	FCacheItem* Second = First->LinearNext;
	First->LinearNext             = Second->LinearNext;
	First->LinearNext->LinearPrev = First;
	Second->LinearNext            = UnusedItems;
	UnusedItems                   = Second;
	return First;
	unguardSlow;
}

// Frees an unlocked item, joining it to free neighbours in its segment;
// returns the item after it.
FMemCache::FCacheItem* FMemCache::FlushItem( FCacheItem* Item, UBOOL IgnoreLocked )
{
	guard(FMemCache::FlushItem);
	if( Item->Cost < COST_INFINITE )
	{
		Item->Id   = 0;
		Item->Cost = 0;
		if( Item->LinearPrev && Item->LinearPrev->Id==0 && Item->Segment==Item->LinearPrev->Segment )
			Item = MergeWithNext( Item->LinearPrev );
		if( Item->LinearNext && Item->LinearNext->Id==0 && Item->Segment==Item->LinearNext->Segment )
			Item = MergeWithNext( Item );
	}
	else if( !IgnoreLocked )
	{
		appErrorf( TEXT("Flushed locked cache object %08X.%08X"), (DWORD)(Item->Id>>32), (DWORD)Item->Id );
	}
	return Item->LinearNext;
	unguard;
}

// Checks every list the cache keeps for consistency.
void FMemCache::CheckState()
{
	guard(FMemCache::CheckState);
	check( Initialized == 1 );
	check( CacheItems != NULL );

	INT ItemCount=0, UsedItemCount=0, WasFree=0, HashCount=0, MemoryCount=0, PrevSegment=-1;
	BYTE* ExpectedPointer = CacheMemory;

	guard(1);
	for( FCacheItem* Item=CacheItems; Item!=LastItem; Item=Item->LinearNext )
	{
		check( Item->Data == ExpectedPointer );
		check( Item->LinearNext );
		check( Item->LinearNext->LinearPrev == Item );

		INT Size         = Item->LinearNext->Data - Item->Data;
		MemoryCount     += Size;
		ExpectedPointer += Size;
		ItemCount++;

		// No two free items in a row within a segment.
		if( Item->Id==0 && Item->Segment==PrevSegment )
			check( !WasFree );
		WasFree     = (Item->Id == 0);
		PrevSegment = Item->Segment;

		if( Item != CacheItems )
		{
			check( Item->LinearPrev );
			check( Item->LinearPrev->LinearNext == Item );
		}

		// A used item is in its hash list exactly once.
		if( Item->Id )
		{
			UsedItemCount++;
			INT HashedCount=0;
			for( FCacheItem* HashItem=HashItems[GHash(Item->Id)]; HashItem; HashItem=HashItem->HashNext )
				HashedCount += (HashItem == Item);
			check(HashedCount!=0);
			check(HashedCount==1);
		}
	}
	check( ExpectedPointer == CacheMemory + MemTotal );
	unguard;

	guard(2);
	for( FCacheItem* Item=UnusedItems; Item; Item=Item->LinearNext )
		ItemCount++;
	unguard;
	check( ItemCount+1==ItemsTotal );

	guard(3);
	for( DWORD i=0; i<HASH_COUNT; i++ )
	{
		for( FCacheItem* Item=HashItems[i]; Item; Item=Item->HashNext )
		{
			HashCount++;
			check( GHash(Item->Id) == i );
			for( FCacheItem* Other=Item->HashNext; Other; Other=Other->HashNext )
				check( Other->Id != Item->Id );
		}
	}
	check( HashCount == UsedItemCount );
	unguard;

	unguard;
}

// Makes Start..End free space between Prev and Next: part of a free
// neighbour in the same segment, or a new item.
void FMemCache::CreateNewFreeSpace( BYTE* Start, BYTE* End, FCacheItem* Prev, FCacheItem* Next, INT Segment )
{
	guard(FMemCache::CreateNewFreeSpace);
	if( Prev && Prev->Id==0 && Prev->Segment==Segment )
	{
		// Prev grows to cover it by itself.
	}
	else if( Next && Next->Id==0 && Next->Segment==Segment )
	{
		Next->Data = Start;
	}
	else
	{
		check( UnusedItems != NULL );
		FCacheItem* Item = UnusedItems;
		UnusedItems      = UnusedItems->LinearNext;

		Item->Data       = Start;
		Item->Segment    = Segment;
		Item->Time       = 0;
		Item->Id         = 0;
		Item->Cost       = 0;
		Item->LinearNext = Next;
		Item->LinearPrev = Prev;
		Item->HashNext   = NULL;

		if( Prev )
			Prev->LinearNext = Item;
		else
			CacheItems = Item;
		if( Next )
			Next->LinearPrev = Item;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Flushing.
-----------------------------------------------------------------------------*/

// Flushes the items whose Id matches under Mask (Id 0: everything).
void FMemCache::Flush( QWORD Id, DWORD Mask, UBOOL IgnoreLocked )
{
	guard(FMemCache::Flush);
	MruId     = 0;
	MruItem   = NULL;
	if( !Initialized )
		return;
	if( Id == 0 )
		Mask = 0;

	if( Mask == ~0 )
	{
		// One item: find it by its hash.
		FCacheItem** PrevLink = &HashItems[GHash(Id)];
		while( *PrevLink != NULL )
		{
			FCacheItem *Item = *PrevLink;
			if( Item->Id == Id )
			{
				*PrevLink = Item->HashNext;
				FlushItem( Item, IgnoreLocked );
				break;
			}
			PrevLink = &Item->HashNext;
		}
	}
	else
	{
		FCacheItem* Item=CacheItems;
		while( Item )
		{
			if( Item->Id!=0 && (Item->Id & Mask)==(Id & Mask) )
			{
				if( Item->Cost < COST_INFINITE )
					Unhash( Item->Id );
				Item = FlushItem( Item, IgnoreLocked );
			}
			else Item = Item->LinearNext;
		}

		// Everything unlocked gone: one free item per segment is all that is left.
		if( Mask==0 && !IgnoreLocked )
		{
			check(CacheItems!=NULL);
			INT ExpectSegment=0;
			for( FCacheItem* TestItem=CacheItems; TestItem!=LastItem; TestItem=TestItem->LinearNext )
			{
				check(TestItem->Id==0);
				check(TestItem->Segment==ExpectSegment++);
			}
		}
	}
	ConditionalCheckState();
	unguard;
}

/*-----------------------------------------------------------------------------
	Creating.
-----------------------------------------------------------------------------*/

// Makes room for a new locked item: the cheapest run of items in one
// segment that holds CreateSize bytes (aligned, plus SafetyPad) is thrown
// out. Fails fatally when everything is locked.
BYTE* FMemCache::Create( QWORD Id, FCacheItem*& Item, INT CreateSize, INT Alignment, INT SafetyPad )
{
	guard(FMemCache::Create);
	clock(CreateCycles);
	check(Initialized);
	check(CreateSize > 0);
	check(Id != 0);
	NumCreates++;

	// Slide a window First..Last along the items, keeping its cost.
	SQWORD      BestCost  = COST_INFINITE;
	FCacheItem* BestFirst = NULL;
	FCacheItem* BestLast  = NULL;
	SQWORD      Cost      = 0;
	FCacheItem* First     = CacheItems;
	{for( FCacheItem* Last=CacheItems; Last!=LastItem; Last=Last->LinearNext )
	{
		Cost += Last->Cost;
		while( First && (Last->LinearNext->Data - Align(First->Data,Alignment) >= (CreateSize+SafetyPad)) )
		{
			if( Cost<BestCost && First->Segment==Last->Segment )
			{
				BestCost  = Cost;
				BestFirst = First;
				BestLast  = Last;
			}
			Cost -= First->Cost;
			First = First->LinearNext;
		}
	}}

	if( BestFirst == NULL )
	{
		INT ItemsLocked=0, Bytes=0, BytesLocked=0;
		for( FCacheItem* Last=CacheItems; Last!=LastItem; Last=Last->LinearNext )
		{
			INT Size = (Last->LinearNext->Data - Last->Data);
			Bytes += Size;
			if( Last->Cost >= COST_INFINITE )
			{
				ItemsLocked++;
				BytesLocked += Size;
			}
		}
		Exec( TEXT("DUMPCACHE") );
		appErrorf( TEXT("Create %08x.%08X failed: Size=%i Pad=%i Align=%i NumLocked=%i BytesLocked=%i/%i"), (DWORD)(Id>>32), (DWORD)Id, CreateSize, SafetyPad, Alignment, ItemsLocked, BytesLocked, Bytes );
	}

	// Merge the window into one item.
	while( BestLast != BestFirst )
	{
		if( BestLast->Id != 0 ) Unhash( BestLast->Id );
		BestLast = MergeWithNext( BestLast->LinearPrev );
	}
	if( BestFirst->Id != 0 ) Unhash( BestFirst->Id );
	BYTE* Result = Align( BestFirst->Data, Alignment );

	BestFirst->Time = (FCacheItem::TCacheTime)Time;
	BestFirst->Id   = Id;
	BestFirst->Cost = CreateSize + COST_INFINITE;

	FCacheItem** HashPtr = &HashItems[GHash(Id)];
	BestFirst->HashNext  = *HashPtr;
	*HashPtr             = BestFirst;

	// What is left after it becomes free space.
	if( UnusedItems && (Result + CreateSize < BestFirst->LinearNext->Data ) )
		CreateNewFreeSpace( Result + CreateSize, BestFirst->LinearNext->Data, BestFirst, BestFirst->LinearNext, BestFirst->Segment );

	// So should alignment padding, but it should never be that big.
	if( UnusedItems && (Result - BestFirst->Data) >= IGNORE_SIZE )
	{
		appErrorf(TEXT("Bizarre cache alignment"));
		CreateNewFreeSpace( BestFirst->Data, Result, BestFirst->LinearPrev, BestFirst, BestFirst->Segment );
		BestFirst->Data = Result;
	}

	MruItem = Item = BestFirst;
	MruId          = Id;
	ConditionalCheckState();
	unclock(CreateCycles);
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Each frame.
-----------------------------------------------------------------------------*/

// Ages the items not used since the last tick.
void FMemCache::Tick()
{
	guard(FMemCache::Tick);
	clock(TickCycles);
	ConditionalCheckState();
	MruId     = 0;
	MruItem   = NULL;
	MemFresh = MemStale = 0;
	ItemsFresh = ItemsStale = ItemGaps = 0;
	for( FCacheItem* Item=CacheItems; Item!=LastItem; Item=Item->LinearNext )
		if( Item->Id!=0 && Time>Item->Time )
			Item->Cost -= (Item->Cost >> 5);
	Time++;
	unclock(TickCycles);
	unguard;
}

/*-----------------------------------------------------------------------------
	Commands and statistics.
-----------------------------------------------------------------------------*/

UBOOL FMemCache::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(FMemCache::Exec);
	if( ParseCommand(&Cmd,TEXT("DUMPCACHE")) )
	{
		for( FCacheItem* Item=CacheItems; Item!=LastItem; Item=Item->LinearNext )
		{
			const TCHAR* Descr=NULL;
			if( Item->Cost >= COST_INFINITE )
				Descr=TEXT("Locked");
			else if( Item->Id == 0 )
				Descr=TEXT("Empty");
			else if( Time - Item->Time >= 1)
				Descr=TEXT("Stale");
			else
				Descr=TEXT("Fresh");
			Ar.Logf( TEXT("%02X [%i]: %s"), (BYTE)Item->Id, Item->LinearNext->Data - Item->Data, Descr );
		}
		return 1;
	}
	else return 0;
	unguard;
}

void FMemCache::Status( TCHAR* StatusText )
{
	appSprintf
	(
		StatusText,
		TEXT("Gets=%04i (%04.1f) Crts=%03i (%04.1f) Fresh=%03iK Stale=%03iK Items=%03i Tick=%04.1f"),
		NumGets,
		GetCycles * GSecondsPerCycle*1000,
		NumCreates,
		CreateCycles * GSecondsPerCycle*1000,
		MemFresh/1024,
		MemStale/1024,
		ItemsFresh+ItemsStale+ItemGaps,
		TickCycles * GSecondsPerCycle*1000
	);
	NumGets = GetCycles = NumCreates = CreateCycles = TickCycles = 0;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
