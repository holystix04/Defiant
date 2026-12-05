/*=============================================================================
	FMallocWindows.h: Windows optimized memory allocator.
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.

	Revision history:
		* Created by Tim Sweeney
		* Its memory comes from the system's virtual memory on Unix too
		  (mmap), in 64 KB-aligned pieces as VirtualAlloc gives them. The
		  includer brings in windows.h, or sys/mman.h and unistd.h.
=============================================================================*/

#define MEM_TIME(st)

//
// Optimized Windows virtual memory allocator.
//
class FMallocWindows : public FMalloc
{
private:
	// Counts.
	enum {POOL_COUNT = 49     };
	enum {POOL_MAX   = 32768+1};
	enum {BLOCK_ALIGNMENT = 2*sizeof(void*)};

	// Forward declares.
	struct FFreeMem;
	struct FPoolTable;

	// Memory pool info. 32 bytes.
	struct FPoolInfoBase
	{
		DWORD	    Bytes;		// Bytes allocated for pool.
		DWORD		OsBytes;	// Bytes aligned to page size.
		DWORD       Taken;      // Number of allocated elements in this pool, when counts down to zero can free the entire pool.
		BYTE*       Mem;		// Memory base.
		FPoolTable* Table;		// Index of pool.
		FFreeMem*   FirstMem;   // Pointer to first free memory in this pool.
	};
	typedef TDoubleLinkedList<FPoolInfoBase> FPoolInfo;

	// Information about a piece of free memory: 8 bytes, 16 on 64-bit.
	struct FFreeMem
	{
		FFreeMem*	Next;		// Next or MemLastPool[], always in order by pool.
		DWORD		Blocks;		// Number of consecutive free blocks here, at least 1.
	};

	// The pools of one region of the address space, 16MB. Every pool, and
	// every allocation from the OS, starts a 64KB chunk of its own (Windows
	// hands out memory in chunks that size), so the chunk an address is in
	// names its pool: the region's table, then the chunk's place in it.
	enum {CHUNK_SHIFT = 16, REGION_SHIFT = 24, REGION_CHUNKS = 1 << (REGION_SHIFT-CHUNK_SHIFT)};
	struct FPoolRegion
	{
		UPTRINT		Region;		// The address >> REGION_SHIFT.
		FPoolInfo*	Pools;		// REGION_CHUNKS of them; NULL for an empty slot.
	};

	// Pool table.
	struct FPoolTable
	{
		FPoolInfo* FirstPool;
		FPoolInfo* ExaustedPool;
		DWORD      BlockSize;
	};

	// Variables.
	FPoolTable  PoolTable[POOL_COUNT], OsTable;
	FPoolRegion* Regions;		// A hash table of the regions with pools in them.
	INT			RegionCount, RegionMax;
	FPoolTable* MemSizeToPoolTable[POOL_MAX];
	INT         MemInit;
	INT			OsCurrent,OsPeak,UsedCurrent,UsedPeak,CurrentAllocs,TotalAllocs;
	FTime		MemTime;

	// Implementation.
	void OutOfMemory()
	{
		guardSlow(OutOfMemory);
		appErrorf( LocalizeError("OutOfMemory",TEXT("Core")) );
		unguardSlow;
	}
	// Memory from the system, on a 64 KB boundary, which FindPool needs:
	// Windows' VirtualAlloc always gives that, and mmap is asked for 64 KB
	// more than it is to give, of which the parts outside the boundary go
	// back.
	void* OsAlloc( SIZE_T Bytes )
	{
#if _WIN32
		void* Result = VirtualAlloc( NULL, Bytes, MEM_COMMIT, PAGE_READWRITE );
#else
		SIZE_T Size = Align( Bytes, (SIZE_T)GPageSize );
		BYTE* Mapped = (BYTE*)mmap( NULL, Size+65536, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0 );
		void* Result = NULL;
		if( Mapped!=MAP_FAILED )
		{
			BYTE* Start = (BYTE*)Align( (UPTRINT)Mapped, (UPTRINT)65536 );
			if( Start>Mapped )
				munmap( Mapped, Start-Mapped );
			if( Mapped+Size+65536>Start+Size )
				munmap( Start+Size, Mapped+Size+65536-(Start+Size) );
			Result = Start;
		}
#endif
		if( !Result )
			OutOfMemory();
		return Result;
	}
	// Gives back what OsAlloc gave, of Bytes bytes.
	void OsFree( void* Ptr, SIZE_T Bytes )
	{
#if _WIN32
		verify( VirtualFree( Ptr, 0, MEM_RELEASE )!=0 );
#else
		verify( munmap( Ptr, Align( Bytes, (SIZE_T)GPageSize ) )==0 );
#endif
	}
	// Where a region goes in the table, or is: a hash of its number, then
	// the slots that follow.
	FPoolRegion* FindRegion( FPoolRegion* Table, INT Max, UPTRINT Region )
	{
		INT i = (INT)((Region * 0x9E3779B1u) >> 8) & (Max-1);
		while( Table[i].Pools && Table[i].Region!=Region )
			i = (i+1) & (Max-1);
		return &Table[i];
	}
	// The pool an address belongs to; its region must have one.
	FPoolInfo* FindPool( void* Ptr )
	{
		UPTRINT Chunk = (UPTRINT)Ptr >> CHUNK_SHIFT;
		FPoolRegion* Entry = FindRegion( Regions, RegionMax, Chunk >> (REGION_SHIFT-CHUNK_SHIFT) );
		checkSlow(Entry->Pools);
		return &Entry->Pools[Chunk & (REGION_CHUNKS-1)];
	}
	// The pool for memory just taken from the OS, with its region's table
	// made if this is the region's first.
	FPoolInfo* CreatePool( void* Ptr )
	{
		guardSlow(FMallocWindows::CreatePool);
		UPTRINT Chunk = (UPTRINT)Ptr >> CHUNK_SHIFT;
		UPTRINT Region = Chunk >> (REGION_SHIFT-CHUNK_SHIFT);

		// Keep the table at most half full, growing it first if need be.
		if( 2*(RegionCount+1) > RegionMax )
		{
			INT NewMax = RegionMax ? 2*RegionMax : 256;
			FPoolRegion* NewRegions = (FPoolRegion*)OsAlloc( NewMax*sizeof(FPoolRegion) );
			for( INT i=0; i<RegionMax; i++ )
				if( Regions[i].Pools )
					*FindRegion( NewRegions, NewMax, Regions[i].Region ) = Regions[i];
			if( Regions )
				OsFree( Regions, RegionMax*sizeof(FPoolRegion) );
			Regions   = NewRegions;
			RegionMax = NewMax;
		}
		FPoolRegion* Entry = FindRegion( Regions, RegionMax, Region );
		if( !Entry->Pools )
		{
			Entry->Region = Region;
			Entry->Pools  = (FPoolInfo*)OsAlloc( REGION_CHUNKS*sizeof(FPoolInfo) );
			RegionCount++;
		}
		return &Entry->Pools[Chunk & (REGION_CHUNKS-1)];
		unguardSlow;
	}

public:
	// FMalloc interface.
	FMallocWindows()
	:	Regions( NULL )
	,	RegionCount( 0 )
	,	RegionMax( 0 )
	,	MemInit( 0 )
	,	OsCurrent		( 0 )
	,	OsPeak			( 0 )
	,	UsedCurrent		( 0 )
	,	UsedPeak		( 0 )
	,	CurrentAllocs	( 0 )
	,	TotalAllocs		( 0 )
	,	MemTime			( 0.0 )
	{}
	void* Malloc( DWORD Size, const TCHAR* Tag )
	{
		guard(FMallocWindows::Malloc);
		if( !Size )
			return NULL;
		checkSlow(Size>0);
		checkSlow(MemInit);
		MEM_TIME(MemTime -= appSeconds());
		STAT(CurrentAllocs++);
		STAT(TotalAllocs++);
		FFreeMem* Free;
		if( Size<POOL_MAX )
		{
			// Allocate from pool.
			FPoolTable* Table = MemSizeToPoolTable[Size];
			checkSlow(Size<=Table->BlockSize);
			FPoolInfo* Pool = Table->FirstPool;
			if( !Pool )
			{
				// Must create a new pool.
				DWORD Blocks  = 65536 / Table->BlockSize;
				DWORD Bytes   = Blocks * Table->BlockSize;
				checkSlow(Blocks>=1);
				checkSlow(Blocks*Table->BlockSize<=Bytes);

				// Allocate memory, and the pool for it.
				Free = (FFreeMem*)OsAlloc( Bytes );
				Pool = CreatePool( Free );

				// Init pool.
				Pool->Link( Table->FirstPool );
				Pool->Mem            = (BYTE*)Free;
				Pool->Bytes		     = Bytes;
				Pool->OsBytes		 = Align(Bytes,GPageSize);
				STAT(OsPeak = Max(OsPeak,OsCurrent+=Pool->OsBytes));
				Pool->Table		     = Table;
				Pool->Taken			 = 0;
				Pool->FirstMem       = Free;

				// Create first free item.
				Free->Blocks         = Blocks;
				Free->Next           = NULL;
			}

			// Pick first available block and unlink it.
			Pool->Taken++;
			checkSlow(Pool->FirstMem);
			checkSlow(Pool->FirstMem->Blocks>0);
			Free = (FFreeMem*)((BYTE*)Pool->FirstMem + --Pool->FirstMem->Blocks * Table->BlockSize);
			if( Pool->FirstMem->Blocks==0 )
			{
				Pool->FirstMem = Pool->FirstMem->Next;
				if( !Pool->FirstMem )
				{
					// Move to exausted list.
					Pool->Unlink();
					Pool->Link( Table->ExaustedPool );
				}
			}
			STAT(UsedPeak = Max(UsedPeak,UsedCurrent+=Table->BlockSize));
		}
		else
		{
			// Use OS for large allocations.
			INT AlignedSize = Align(Size,GPageSize);
			Free = (FFreeMem*)OsAlloc( AlignedSize );
			checkSlow(!((UPTRINT)Free&65535));

			// Init pool.
			FPoolInfo* Pool = CreatePool( Free );
			Pool->Mem		= (BYTE*)Free;
			Pool->Bytes		= Size;
			Pool->OsBytes	= AlignedSize;
			Pool->Table		= &OsTable;
			STAT(OsPeak   = Max(OsPeak,  OsCurrent+=AlignedSize));
			STAT(UsedPeak = Max(UsedPeak,UsedCurrent+=Size));
		}
		MEM_TIME(MemTime += appSeconds());
		return Free;
		unguard;
	}
	void* Realloc( void* Ptr, DWORD NewSize, const TCHAR* Tag )
	{
		guard(FMallocWindows::Realloc);
		checkSlow(MemInit);
		MEM_TIME(MemTime -= appSeconds());
		check(NewSize>=0);
		void* NewPtr = Ptr;
		if( Ptr && NewSize )
		{
			checkSlow(MemInit);
			FPoolInfo* Pool = FindPool( Ptr );
			if( Pool->Table!=&OsTable )
			{
				// Allocated from pool, so grow or shrink if necessary.
				if( NewSize>Pool->Table->BlockSize || MemSizeToPoolTable[NewSize]!=Pool->Table )
				{
					NewPtr = Malloc( NewSize, Tag );
					appMemcpy( NewPtr, Ptr, Min(NewSize,Pool->Table->BlockSize) );
					Free( Ptr );
				}
			}
			else
			{
				// Allocated from OS.
				checkSlow(!((UPTRINT)Ptr&65535));
				if( NewSize>Pool->OsBytes || NewSize*3<Pool->OsBytes*2 )
				{
					// Grow or shrink.
					NewPtr = Malloc( NewSize, Tag );
					appMemcpy( NewPtr, Ptr, Min(NewSize,Pool->Bytes) );
					Free( Ptr );
				}
				else
				{
					// Keep as-is, reallocation isn't worth the overhead.
					Pool->Bytes = NewSize;
				}
			}
		}
		else if( NewSize )
		{
			NewPtr = Malloc( NewSize, Tag );
		}
		else
		{
			if( Ptr )
				Free( Ptr );
			NewPtr = NULL;
		}
		MEM_TIME(MemTime += appSeconds());
		return NewPtr;
		unguardf(( TEXT("%08X %i %s"), (INT)(UPTRINT)Ptr, NewSize, Tag ));
	}
	void Free( void* Ptr )
	{
		guard(FMallocWindows::Free);
		if( !Ptr )
			return;
		checkSlow(MemInit);
		MEM_TIME(MemTime -= appSeconds());
		STAT(CurrentAllocs--);

		// Windows version.
		FPoolInfo* Pool = FindPool( Ptr );
		checkSlow(Pool->Bytes!=0);
		if( Pool->Table!=&OsTable )
		{
			// If this pool was exausted, move to available list.
			if( !Pool->FirstMem )
			{
				Pool->Unlink();
				Pool->Link( Pool->Table->FirstPool );
			}

			// Free a pooled allocation.
			FFreeMem* Free		= (FFreeMem *)Ptr;
			Free->Blocks		= 1;
			Free->Next			= Pool->FirstMem;
			Pool->FirstMem		= Free;
			STAT(UsedCurrent   -= Pool->Table->BlockSize);

			// Free this pool.
			checkSlow(Pool->Taken>=1);
			if( --Pool->Taken == 0 )
			{
				// Free the OS memory.
				Pool->Unlink();
				OsFree( Pool->Mem, Pool->OsBytes );
				STAT(OsCurrent -= Pool->OsBytes);
			}
		}
		else
		{
			// Free an OS allocation.
			checkSlow(!((UPTRINT)Ptr&65535));
			STAT(UsedCurrent -= Pool->Bytes);
			STAT(OsCurrent   -= Pool->OsBytes);
			OsFree( Ptr, Pool->OsBytes );
		}
		MEM_TIME(MemTime += appSeconds());
		unguard;
	}
	void DumpAllocs()
	{
		guard(FMallocWindows::DumpAllocs);
		FMallocWindows::HeapCheck();

		STAT(debugf( TEXT("Memory Allocation Status") ));
		STAT(debugf( TEXT("Curr Memory % 5.3fM / % 5.3fM"), UsedCurrent/1024.0/1024.0, OsCurrent/1024.0/1024.0 ));
		STAT(debugf( TEXT("Peak Memory % 5.3fM / % 5.3fM"), UsedPeak   /1024.0/1024.0, OsPeak   /1024.0/1024.0 ));
		STAT(debugf( TEXT("Allocs      % 6i Current / % 6i Total"), CurrentAllocs, TotalAllocs ));
		MEM_TIME(debugf( "Seconds     % 5.3f", MemTime ));
		MEM_TIME(debugf( "MSec/Allc   % 5.5f", 1000.0 * MemTime / MemAllocs ));

#if STATS
		if( ParseParam(appCmdLine(), TEXT("MEMSTAT")) )
		{
			debugf( TEXT("Block Size Num Pools Cur Allocs Total Allocs Mem Used Mem Waste Efficiency") );
			debugf( TEXT("---------- --------- ---------- ------------ -------- --------- ----------") );
			INT TotalPoolCount  = 0;
			INT TotalAllocCount = 0;
			INT TotalMemUsed    = 0;
			INT TotalMemWaste   = 0;
			for( INT i=0; i<POOL_COUNT; i++ )
			{
				FPoolTable* Table = &PoolTable[i];
				INT PoolCount=0;
				INT AllocCount=0;
				INT MemUsed=0;
				for( INT i=0; i<2; i++ )
				{
					for( FPoolInfo* Pool=(i?Table->FirstPool:Table->ExaustedPool); Pool; Pool=Pool->Next )
					{
						PoolCount++;
						AllocCount += Pool->Taken;
						MemUsed += Pool->Bytes;
						INT FreeCount=0;
						for( FFreeMem* Free=Pool->FirstMem; Free; Free=Free->Next )
							FreeCount += Free->Blocks;
					}
				}
				INT MemWaste = MemUsed - AllocCount*Table->BlockSize;
				debugf
				(
					TEXT("% 10i % 9i % 10i % 11iK % 7iK % 8iK % 9.2f%%"),
					Table->BlockSize,
					PoolCount,
					AllocCount,
					0,
					MemUsed /1024,
					MemWaste/1024,
					MemUsed ? 100.0 * MemUsed / (MemUsed+MemWaste) : 100.0
				);
				TotalPoolCount  += PoolCount;
				TotalAllocCount += AllocCount;
				TotalMemUsed    += MemUsed;
				TotalMemWaste   += MemWaste;
			}
			debugf
			(
				TEXT("BlkOverall % 9i % 10i % 11iK % 7iK % 8iK % 9.2f%%"),
				TotalPoolCount,
				TotalAllocCount,
				0,
				TotalMemUsed /1024,
				TotalMemWaste/1024,
				TotalMemUsed ? 100.0 * TotalMemUsed / (TotalMemUsed+TotalMemWaste) : 100.0
			);
		}
#endif
		unguard;
	}
	void HeapCheck()
	{
		guard(FMallocWindows::HeapCheck);
		for( INT i=0; i<POOL_COUNT; i++ )
		{
			FPoolTable* Table = &PoolTable[i];
			FPoolInfo** PoolPtr;
			for( PoolPtr=&Table->FirstPool ; *PoolPtr; PoolPtr=&(*PoolPtr)->Next )
			{
				FPoolInfo* Pool=*PoolPtr;
				check(Pool->PrevLink==PoolPtr);
				check(Pool->FirstMem);
				for( FFreeMem* Free=Pool->FirstMem; Free; Free=Free->Next )
					check(Free->Blocks>0);
			}
			for( PoolPtr=&Table->ExaustedPool; *PoolPtr; PoolPtr=&(*PoolPtr)->Next )
			{
				FPoolInfo* Pool=*PoolPtr;
				check(Pool->PrevLink==PoolPtr);
				check(!Pool->FirstMem);
			}
		}
		unguard;
	}
	void Init()
	{
		guard(FMallocWindows::Init);
		check(!MemInit);
		MemInit = 1;

		// Get OS page size.
#if _WIN32
		SYSTEM_INFO SI;
		GetSystemInfo( &SI );
		GPageSize = SI.dwPageSize;
#else
		GPageSize = (DWORD)sysconf( _SC_PAGESIZE );
#endif
		check(!(GPageSize&(GPageSize-1)));

		// Init tables.
		OsTable.FirstPool    = NULL;
		OsTable.ExaustedPool = NULL;
		OsTable.BlockSize    = 0;
		DWORD i;
		for( i=0 ; i<POOL_COUNT; i++ )
		{
			PoolTable[i].FirstPool    = NULL;
			PoolTable[i].ExaustedPool = NULL;
			// Each block holds an FFreeMem when it is free, and lies on
			// its boundary: 8 bytes on 32-bit, 16 on 64-bit, as the C
			// runtime's allocations do there.
			PoolTable[i].BlockSize    = Align( (4+(i&3)) << (1+(i>>2)), BLOCK_ALIGNMENT );
		}
		for( i=0; i<POOL_MAX; i++ )
		{
			DWORD Index;
			for( Index=0 ; PoolTable[Index].BlockSize<i; Index++ );
			checkSlow(Index<POOL_COUNT);
			MemSizeToPoolTable[i] = &PoolTable[Index];
		}
		check(POOL_MAX-1==PoolTable[POOL_COUNT-1].BlockSize);
		unguard;
	}
	void Exit()
	{}
	INT GetCurrentUsed()
	{
		guard(FMallocWindows::GetCurrentUsed);
		return OsCurrent;
		unguard;
	}
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
