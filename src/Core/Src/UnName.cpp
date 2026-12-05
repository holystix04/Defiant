/*=============================================================================
	UnName.cpp: FName, the global table of case-insensitive names.
=============================================================================*/

#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	FName's tables.
-----------------------------------------------------------------------------*/

UBOOL				FName::Initialized;
FNameEntry*			FName::NameHash[4096];
TArray<FNameEntry*>	FName::Names;
TArray<INT>			FName::Available;

/*-----------------------------------------------------------------------------
	FName.
-----------------------------------------------------------------------------*/

// Enters one of the names Core defines at its fixed index.
void FName::Hardcode( FNameEntry* AutoName )
{
	guard(FName::Hardcode);

	INT iHash          = appStrihash(AutoName->Name) & (ARRAY_COUNT(NameHash)-1);
	AutoName->HashNext = NameHash[iHash];
	NameHash[iHash]    = AutoName;

	for( INT i=Names.Num(); i<=AutoName->Index; i++ )
		Names.AddItem( NULL );

	if( Names(AutoName->Index) )
		appErrorf( TEXT("Hardcoded name %i was duplicated"), AutoName->Index );
	Names(AutoName->Index) = AutoName;

	unguard;
}

// Looks a name up, adding it to the table unless FindType is FNAME_Find.
FName::FName( const TCHAR* Name, EFindName FindType )
{
	guard(FName::FName);
	check(Name);
	if( !Initialized )
		appErrorf( TEXT("FName constructed before FName::StaticInit") );

	// An empty name is NAME_None.
	if( !Name[0] )
	{
		Index = NAME_None;
		return;
	}

	INT iHash = appStrihash(Name) & (ARRAY_COUNT(NameHash)-1);
	for( FNameEntry* Hash=NameHash[iHash]; Hash; Hash=Hash->HashNext )
	{
		if( appStricmp( Name, Hash->Name )==0 )
		{
			Index = Hash->Index;
			return;
		}
	}

	if( FindType==FNAME_Find )
	{
		Index = NAME_None;
		return;
	}

	// A free slot, or a new one.
	if( Available.Num() )
	{
		Index = Available( Available.Num()-1 );
		Available.Remove( Available.Num()-1 );
	}
	else
	{
		Index = Names.Add();
	}

	Names(Index) = NameHash[iHash] = AllocateNameEntry( Name, Index, 0, NameHash[iHash] );
	if( FindType==FNAME_Intrinsic )
		Names(Index)->Flags |= RF_Native;
	unguard;
}

/*-----------------------------------------------------------------------------
	Starting up and shutting down.
-----------------------------------------------------------------------------*/

void FName::StaticInit()
{
	guard(FName::StaticInit);
	check(Initialized==0);
	check((ARRAY_COUNT(NameHash)&(ARRAY_COUNT(NameHash)-1)) == 0);
	Initialized = 1;

	{for( INT i=0; i<ARRAY_COUNT(FName::NameHash); i++ )
		NameHash[i] = NULL;}

	// Every name Core defines, at its index.
	#define REGISTER_NAME(num,namestr) Hardcode( AllocateNameEntry( TEXT(#namestr), num, RF_Native, NULL ) );
	#define REG_NAME_HIGH(num,namestr) Hardcode( AllocateNameEntry( TEXT(#namestr), num, RF_Native|RF_HighlightedName, NULL ) );
	#include "UnNames.h"

	// No name may be in the table twice.
	{for( INT i=0; i<ARRAY_COUNT(NameHash); i++ )
		for( FNameEntry* Hash=NameHash[i]; Hash; Hash=Hash->HashNext )
			for( FNameEntry* Other=Hash->HashNext; Other; Other=Other->HashNext )
				if( appStricmp(Hash->Name,Other->Name)==0 )
					appErrorf( TEXT("Name '%s' was duplicated"), Hash->Name );}

	debugf( NAME_Init, TEXT("Name subsystem initialized") );
	unguard;
}

void FName::StaticExit()
{
	guard(FName::StaticExit);
	check(Initialized);

	for( INT i=0; i<Names.Num(); i++ )
		if( Names(i) )
			delete Names(i);

	Names.Empty();
	Available.Empty();
	Initialized = 0;

	debugf( NAME_Exit, TEXT("Name subsystem shut down") );
	unguard;
}

void FName::DisplayHash( FOutputDevice& Ar )
{
	guard(FName::DisplayHash);
	INT UsedBins=0, NameCount=0;
	for( INT i=0; i<ARRAY_COUNT(NameHash); i++ )
	{
		if( NameHash[i] != NULL ) UsedBins++;
		for( FNameEntry *Hash = NameHash[i]; Hash; Hash=Hash->HashNext )
			NameCount++;
	}
	Ar.Logf( TEXT("Hash: %i names, %i/%i hash bins"), NameCount, UsedBins, ARRAY_COUNT(NameHash) );
	unguard;
}

// Removes a name for good (the garbage collector found no use of it).
void FName::DeleteEntry( INT i )
{
	guard(FName::DeleteEntry);

	FNameEntry* NameEntry = Names(i);
	check(NameEntry);
	check(!(NameEntry->Flags & RF_Native));
	INT iHash = appStrihash(NameEntry->Name) & (ARRAY_COUNT(NameHash)-1);
	FNameEntry** HashLink;
	for( HashLink=&NameHash[iHash]; *HashLink && *HashLink!=NameEntry; HashLink=&(*HashLink)->HashNext );
	if( !*HashLink )
		appErrorf( TEXT("Unhashed name '%s'"), NameEntry->Name );
	*HashLink = (*HashLink)->HashNext;

	delete NameEntry;
	Names(i) = NULL;
	Available.AddItem( i );

	unguard;
}

/*-----------------------------------------------------------------------------
	FNameEntry.
-----------------------------------------------------------------------------*/

CORE_API FArchive& operator<<( FArchive& Ar, FNameEntry& E )
{
	guard(FNameEntry<<);
	if( Ar.Ver()<64 )
	{
		// Old packages: a zero-terminated 8-bit string.
		check(Ar.IsLoading());
		for( INT Count=0; ; Count++ )
		{
			BYTE ACh;
			Ar << ACh;
			E.Name[Count] = FromAnsi(ACh);
			if( ACh == 0 )
			{
				E.Name[Count] = 0;
				break;
			}
		}
	}
	else
	{
		FString Str( E.Name );
		Ar << Str;
		appStrcpy( E.Name, *Str );
	}
	return Ar << E.Flags;
	unguard;
}

CORE_API FNameEntry* AllocateNameEntry( const TCHAR* Name, DWORD Index, DWORD Flags, FNameEntry* HashNext )
{
	guard(AllocateNameEntry);
	FNameEntry* NameEntry = (FNameEntry*)appMalloc( sizeof(FNameEntry) - (NAME_SIZE - appStrlen(Name) - 1)*sizeof(TCHAR), TEXT("NameEntry") );
	NameEntry->Index      = Index;
	NameEntry->Flags      = Flags;
	NameEntry->HashNext   = HashNext;
	appStrcpy( NameEntry->Name, Name );
	return NameEntry;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
