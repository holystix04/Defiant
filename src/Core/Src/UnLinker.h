/*=============================================================================
	UnLinker.h: Unreal object linker.
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.

	Revision history:
		* Created by Tim Sweeney
=============================================================================*/

/*-----------------------------------------------------------------------------
	FObjectExport.
-----------------------------------------------------------------------------*/

//
// Information about an exported object.
//
struct CORE_API FObjectExport
{
	// Variables.
	INT         ClassIndex;		// Persistent.
	INT         SuperIndex;		// Persistent (for UStruct-derived objects only).
	INT			PackageIndex;	// Persistent.
	FName		ObjectName;		// Persistent.
	DWORD		ObjectFlags;	// Persistent.
	INT         SerialSize;		// Persistent.
	INT         SerialOffset;	// Persistent (for checking only).
	UObject*	_Object;		// Internal.
	INT			_iHashNext;		// Internal.

	// Functions.
	FObjectExport();
	FObjectExport( UObject* InObject );
	
	friend FArchive& operator<<( FArchive& Ar, FObjectExport& E )
	{
		guard(FObjectExport<<);

		Ar << AR_INDEX(E.ClassIndex);
		Ar << AR_INDEX(E.SuperIndex);
		Ar << E.PackageIndex;
		Ar << E.ObjectName;
		Ar << E.ObjectFlags;
		Ar << AR_INDEX(E.SerialSize);
		if( E.SerialSize )
			Ar << AR_INDEX(E.SerialOffset);

		return Ar;
		unguard;
	}
};

/*-----------------------------------------------------------------------------
	FObjectImport.
-----------------------------------------------------------------------------*/

//
// Information about an imported object.
//
struct CORE_API FObjectImport
{
	// Variables.
	FName			ClassPackage;	// Persistent.
	FName			ClassName;		// Persistent.
	INT				PackageIndex;	// Persistent.
	FName			ObjectName;		// Persistent.
	UObject*		XObject;		// Internal (only really needed for saving, can easily be gotten rid of for loading).
	ULinkerLoad*	SourceLinker;	// Internal.
	INT             SourceIndex;	// Internal.

	// Functions.
	FObjectImport();
	FObjectImport( UObject* InObject );
	
	friend FArchive& operator<<( FArchive& Ar, FObjectImport& I )
	{
		guard(FObjectImport<<);

		Ar << I.ClassPackage << I.ClassName;
		Ar << I.PackageIndex;
		Ar << I.ObjectName;
		if( Ar.IsLoading() )
		{
			I.SourceIndex = INDEX_NONE;
			I.XObject     = NULL;
		}
		return Ar;

		unguard;
	}
};

/*----------------------------------------------------------------------------
	Items stored in Unrealfiles.
----------------------------------------------------------------------------*/

//
// Unrealfile summary, stored at top of file.
//
struct FGenerationInfo
{
	INT ExportCount, NameCount;
	FGenerationInfo( INT InExportCount, INT InNameCount );
	friend FArchive& operator<<( FArchive& Ar, FGenerationInfo& Info )
	{
		guard(FGenerationInfo<<);
		return Ar << Info.ExportCount << Info.NameCount;
		unguard;
	}
};

struct FPackageFileSummary
{
	// Variables.
	INT		Tag;
#if 0 //LVer added by Legend on 4/12/2000 (not in build 338)
protected:
	INT		FileVersion;
public:
#else
	INT		FileVersion;
#endif
	DWORD	PackageFlags;
	INT		NameCount,		NameOffset;
	INT		ExportCount,	ExportOffset;
	INT     ImportCount,	ImportOffset;
	FGuid	Guid;
	TArray<FGenerationInfo> Generations;

	// Constructor.
	FPackageFileSummary();

#if 0 //LVer added by Legend on 4/12/2000 (not in build 338)
	INT GetFileVersion() const { return (FileVersion & 0xffff); }
	INT GetFileVersionLicensee() const { return ((FileVersion >> 16) & 0xffff); }
	void SetFileVersions(INT Epic, INT Licensee) { if( GSys->LicenseeMode == 0 ) FileVersion = Epic; else FileVersion = ((Licensee << 16) | Epic); }
#endif

	// Serializer.
	friend FArchive& operator<<( FArchive& Ar, FPackageFileSummary& Sum )
	{
		guard(FUnrealfileSummary<<);

		Ar << Sum.Tag;
		Ar << Sum.FileVersion;
		Ar << Sum.PackageFlags;
		Ar << Sum.NameCount     << Sum.NameOffset;
		Ar << Sum.ExportCount   << Sum.ExportOffset;
		Ar << Sum.ImportCount   << Sum.ImportOffset;
		if( Sum.FileVersion>=68 )
		{
			INT GenerationCount = Sum.Generations.Num();
			Ar << Sum.Guid << GenerationCount;
			//!!67 had: return
			if( Ar.IsLoading() )
				Sum.Generations = TArray<FGenerationInfo>( GenerationCount );
			for( INT i=0; i<GenerationCount; i++ )
				Ar << Sum.Generations(i);
		}
		else //oldver
		{
			INT HeritageCount, HeritageOffset;
			Ar << HeritageCount << HeritageOffset;
			INT Saved = Ar.Tell();
			if( HeritageCount )
			{
				Ar.Seek( HeritageOffset );
				for( INT i=0; i<HeritageCount; i++ )
					Ar << Sum.Guid;
			}
			Ar.Seek( Saved );
			if( Ar.IsLoading() )
			{
				Sum.Generations.Empty( 1 );
				new(Sum.Generations)FGenerationInfo(Sum.ExportCount,Sum.NameCount);
			}
		}

		return Ar;
		unguard;
	}
};

inline FGenerationInfo::FGenerationInfo( INT InExportCount, INT InNameCount )
:	ExportCount( InExportCount )
,	NameCount( InNameCount )
{}

inline FPackageFileSummary::FPackageFileSummary()
{
	appMemzero( this, sizeof(*this) );
}

// Hashes an object's name, class and class package for the export hash.
// Build 338 files UnrealShare's classes under UnrealI.
inline INT HashNames( FName A, FName B, FName C )
{
	if( C==NAME_UnrealShare )
		C = NAME_UnrealI;
	return A.GetIndex() + 7 * B.GetIndex() + 31 * C.GetIndex();
}

/*----------------------------------------------------------------------------
	ULinker.
----------------------------------------------------------------------------*/

//
// A file linker.
//
class CORE_API ULinker : public UObject
{
	DECLARE_CLASS(ULinker,UObject,CLASS_Transient,Core)
	NO_DEFAULT_CONSTRUCTOR(ULinker)

	// Variables.
	UObject*				LinkerRoot GCC_BASE(UObject);			// The linker's root object.
	FPackageFileSummary		Summary;			// File summary.
	TArray<FName>			NameMap;			// Maps file name indices to name table indices.
	TArray<FObjectImport>	ImportMap;			// Maps file object indices >=0 to external object names.
	TArray<FObjectExport>	ExportMap;			// Maps file object indices >=0 to external object names.
	INT						Success;			// Whether the object was constructed successfully.
	FString					Filename;			// Filename.
	DWORD					_ContextFlags;		// Load flag mask.

	// Constructors.
	ULinker( UObject* InRoot, const TCHAR* InFilename );
	void Serialize( FArchive& Ar );
	FString GetImportFullName( INT i );
	FString GetExportFullName( INT i, const TCHAR* FakeRoot=NULL );
};

inline FObjectExport::FObjectExport()
:	_Object			( NULL )
,	_iHashNext		( INDEX_NONE )
{}

inline FObjectExport::FObjectExport( UObject* InObject )
:	ClassIndex		( 0 )
,	SuperIndex		( 0 )
,	PackageIndex	( 0 )
,	ObjectName		( InObject ? (InObject->GetFName()) : FName(NAME_None) )
,	ObjectFlags		( InObject ? (InObject->GetFlags() & RF_Load) : 0 )
,	SerialSize		( 0 )
,	SerialOffset	( 0 )
,	_Object			( InObject )
{}

inline FObjectImport::FObjectImport()
{}

inline FObjectImport::FObjectImport( UObject* InObject )
:	ClassPackage	( InObject->GetClass()->GetOuter()->GetFName())
,	ClassName		( InObject->GetClass()->GetFName() )
,	PackageIndex	( 0 )
,	ObjectName		( InObject->GetFName() )
,	XObject			( InObject )
,	SourceLinker	( NULL )
,	SourceIndex		( INDEX_NONE )
{}

inline ULinker::ULinker( UObject* InRoot, const TCHAR* InFilename )
:	LinkerRoot( InRoot )
,	Summary()
,	Success( 123456 )
,	Filename( InFilename )
,	_ContextFlags( 0 )
{
	check(LinkerRoot);
	check(InFilename);

	// Load only what this program needs.
	if( GIsEditor ) _ContextFlags |= RF_LoadForEdit;
	if( GIsClient ) _ContextFlags |= RF_LoadForClient;
	if( GIsServer ) _ContextFlags |= RF_LoadForServer;
}

// Besides the UObject data, keeps the linker's names, root, and the names
// and source linkers of its imports from being collected.
inline void ULinker::Serialize( FArchive& Ar )
{
	guard(ULinker::Serialize);
	Super::Serialize( Ar );

	ImportMap.CountBytes( Ar );
	ExportMap.CountBytes( Ar );

	Ar << NameMap << LinkerRoot;
	{for( INT i=0; i<ExportMap.Num(); i++ )
	{
		FObjectExport& E = ExportMap(i);
		Ar << E.ObjectName;
	}}
	{for( INT i=0; i<ImportMap.Num(); i++ )
	{
		FObjectImport& I = ImportMap(i);
		Ar << *(UObject**)&I.SourceLinker;
		Ar << I.ClassPackage << I.ClassName;
	}}
	unguard;
}

// "Class Package.Group.Name" for import i.
inline FString ULinker::GetImportFullName( INT i )
{
	guard(ULinkerLoad::GetImportFullName);
	FString S;
	for( INT j=-i-1; j!=0; j=ImportMap(-j-1).PackageIndex )
	{
		if( j != -i-1 )
			S = US + TEXT(".") + S;
		S = FString(*ImportMap(-j-1).ObjectName) + S;
	}
	return FString(*ImportMap(i).ClassName) + TEXT(" ") + S;
	unguard;
}

// "Class Root.Group.Name" for export i, with FakeRoot standing in for the
// linker's root package if given.
inline FString ULinker::GetExportFullName( INT i, const TCHAR* FakeRoot )
{
	guard(ULinkerLoad::GetExportFullName);
	FString S;
	for( INT j=i+1; j!=0; j=ExportMap(j-1).PackageIndex )
	{
		if( j != i+1 )
			S = US + TEXT(".") + S;
		S = FString(*ExportMap(j-1).ObjectName) + S;
	}
	INT ClassIndex = ExportMap(i).ClassIndex;
	FName ClassName = ClassIndex>0 ? ExportMap(ClassIndex-1).ObjectName : ClassIndex<0 ? ImportMap(-ClassIndex-1).ObjectName : FName(NAME_Class);
	return FString(*ClassName) + TEXT(" ") + (FakeRoot ? FakeRoot : LinkerRoot->GetPathName()) + TEXT(".") + S;
	unguard;
}

/*----------------------------------------------------------------------------
	ULinkerLoad.
----------------------------------------------------------------------------*/

//
// A file loader.
//
class ULinkerLoad : public ULinker, public FArchive
{
	DECLARE_CLASS(ULinkerLoad,ULinker,CLASS_Transient,Core)
	NO_DEFAULT_CONSTRUCTOR(ULinkerLoad)

	// Friends.
	friend class UObject;
	friend class UPackageMap;

	// Variables.
	DWORD					LoadFlags GCC_BASE(ULinker);
	UBOOL					Verified;
	INT						ExportHash[256];
	TArray<FLazyLoader*>	LazyLoaders;
	FArchive*				Loader;

	ULinkerLoad( UObject* InParent, const TCHAR* InFilename, DWORD InLoadFlags );

	void Verify();
	FName GetExportClassPackage( INT i );
	FName GetExportClassName( INT i );
	void VerifyImport( INT i );
	void LoadAllObjects();
	INT FindExportIndex( FName ClassName, FName ClassPackage, FName ObjectName, INT PackageIndex );
	UObject* Create( UClass* ObjectClass, FName ObjectName, DWORD LoadFlags, UBOOL Checked );
	void Preload( UObject* Object );

private:
	UObject* CreateExport( INT Index );
	UObject* CreateImport( INT Index );

	UObject* IndexToObject( INT Index );
	void DetachExport( INT i );

	// UObject interface.
	void Serialize( FArchive& Ar );
	void Destroy();

	// FArchive interface.
	void AttachLazyLoader( FLazyLoader* LazyLoader );
	void DetachLazyLoader( FLazyLoader* LazyLoader );
	void DetachAllLazyLoaders( UBOOL Load );
	void Seek( INT InPos );
	INT Tell();
	INT TotalSize();
	void Serialize( void* V, INT Length );
	FArchive& operator<<( UObject*& Object )
	{
		guard(ULinkerLoad<<UObject);
		INT Index;
		*Loader << AR_INDEX(Index);
		Object = IndexToObject( Index );

		return *this;
		unguardf(( TEXT("(%s %i))"), GetFullName(), Tell() ));
	}

	FArchive& operator<<( FName& Name )
	{
		guard(ULinkerLoad<<FName);

		NAME_INDEX NameIndex;
		*Loader << AR_INDEX(NameIndex);

		if( !NameMap.IsValidIndex(NameIndex) )
			appErrorf( TEXT("Bad name index %i/%i"), NameIndex, NameMap.Num() );
		Name = NameMap( NameIndex );

		return *this;
		unguardf(( TEXT("(%s %i))"), GetFullName(), Tell() ));
	}
};

/*----------------------------------------------------------------------------
	ULinkerLoad inlines (build 338 keeps the loader's code in this header).
----------------------------------------------------------------------------*/

// Makes (or returns) export Index, its class and outer first.
inline UObject* ULinkerLoad::CreateExport( INT Index )
{
	guard(ULinkerLoad::CreateExport);
	FObjectExport& Export = ExportMap( Index );
	if( !Export._Object && (Export.ObjectFlags & _ContextFlags) )
	{
		check(Export.ObjectName!=NAME_None || !(Export.ObjectFlags&RF_Public));
		UClass* LoadClass = (UClass*)IndexToObject( Export.ClassIndex );
		if( !LoadClass )
			LoadClass = UClass::StaticClass();
		check(LoadClass);
		check(LoadClass->GetClass()==UClass::StaticClass());
		if( LoadClass->GetFName()==NAME_Camera )
			return NULL;
		Preload( LoadClass );

		// Making the outer may have made this object too.
		UObject* ThisParent = Export.PackageIndex ? IndexToObject(Export.PackageIndex) : LinkerRoot;
		if( Export._Object )
			return Export._Object;

		Export._Object = StaticConstructObject
		(
			LoadClass,
			ThisParent,
			Export.ObjectName,
			(Export.ObjectFlags & RF_Load) | RF_NeedLoad | RF_NeedPostLoad
		);
		Export._Object->SetLinker( this, Index );
		GObjLoaded.AddItem( Export._Object );
		debugfSlow( NAME_DevLoad, TEXT("Created %s"), Export._Object->GetFullName() );

		if( Export._Object->IsA(UStruct::StaticClass()) && Export.SuperIndex!=0 )
			((UStruct*)Export._Object)->SuperField = (UStruct*)IndexToObject( Export.SuperIndex );
		if( Export._Object->IsA( UClass::StaticClass() ) )
			((UClass*)Export._Object)->Bind();
	}
	return Export._Object;
	unguardf(( TEXT("(%s %i)"), *ExportMap(Index).ObjectName, Tell() ));
}

// The object import Index stands for, from the linker that exports it.
inline UObject* ULinkerLoad::CreateImport( INT Index )
{
	guard(ULinkerLoad::CreateImport);
	FObjectImport& Import = ImportMap( Index );
	if( !Import.XObject && Import.SourceIndex>=0 )
	{
		check(Import.SourceLinker);
		Import.XObject = Import.SourceLinker->CreateExport( Import.SourceIndex );
	}
	return Import.XObject;
	unguard;
}

// An object reference in the file: exports count up from 1, imports
// down from -1, 0 is none.
inline UObject* ULinkerLoad::IndexToObject( INT Index )
{
	guard(IndexToObject);
	if( Index > 0 )
	{
		if( !ExportMap.IsValidIndex( Index-1 ) )
			appErrorf( LocalizeError("ExportIndex"), Index-1, ExportMap.Num() );
		return CreateExport( Index-1 );
	}
	else if( Index < 0 )
	{
		if( !ImportMap.IsValidIndex( -Index-1 ) )
			appErrorf( LocalizeError("ImportIndex"), -Index-1, ImportMap.Num() );
		return CreateImport( -Index-1 );
	}
	else return NULL;
	unguard;
}

// Opens a package file and reads its summary, names, imports and exports.
inline ULinkerLoad::ULinkerLoad( UObject* InParent, const TCHAR* InFilename, DWORD InLoadFlags )
:	ULinker( InParent, InFilename )
,	LoadFlags( InLoadFlags )
{
	guard(ULinkerLoad::ULinkerLoad);
	debugf( TEXT("Loading: %s"), InParent->GetFullName() );
	Loader = GFileManager->CreateFileReader( InFilename, 0, GError );
	if( !Loader )
		appThrowf( LocalizeError(TEXT("OpenFailed"),GPackage) );

	// A package has only one linker.
	{for( INT i=0; i<GObjLoaders.Num(); i++ )
		if( GetLoader(i)->LinkerRoot==LinkerRoot )
			appThrowf( LocalizeError(TEXT("LinkerExists"),GPackage), LinkerRoot->GetName() );}

	GWarn->StatusUpdatef( 0, 0, LocalizeProgress(TEXT("Loading"),GPackage), *Filename );

	guard(InitAr);
	ArVer       = PACKAGE_FILE_VERSION;
	ArIsLoading = ArIsPersistent = 1;
	ArForEdit   = GIsEditor;
	ArForClient = 1;
	ArForServer = 1;
	unguard;

	guard(LoadSummary);
	*this << Summary;
	ArVer = Summary.FileVersion;
	if( Cast<UPackage>(LinkerRoot) )
		Cast<UPackage>(LinkerRoot)->PackageFlags = Summary.PackageFlags;
	unguard;

	guard(CheckTag);
	if( Summary.Tag!=PACKAGE_FILE_TAG )
	{
		GWarn->Logf( LocalizeError(TEXT("BinaryFormat"),GPackage), *Filename );
		throw( LocalizeError(TEXT("Aborted"),GPackage) );
	}
	unguard;

	guard(CheckVersion);
	if( Summary.FileVersion<PACKAGE_MIN_VERSION )
		if( !GWarn->YesNof( LocalizeQuery(TEXT("OldVersion"),GPackage), *Filename ) )
			throw( LocalizeError(TEXT("Aborted"),GPackage) );
	unguard;

	ImportMap.Empty( Summary.ImportCount );
	ExportMap.Empty( Summary.ExportCount );
	NameMap  .Empty( Summary.NameCount   );

	// Names the current program does not need are loaded as None.
	guard(LoadNames);
	if( Summary.NameCount>0 )
	{
		Seek( Summary.NameOffset );
		for( INT i=0; i<Summary.NameCount; i++ )
		{
			FNameEntry NameEntry;
			*this << NameEntry;
			NameMap.AddItem( (NameEntry.Flags & _ContextFlags) ? FName( NameEntry.Name, FNAME_Add ) : NAME_None );
		}
	}
	unguard;

	guard(LoadImportMap);
	if( Summary.ImportCount>0 )
	{
		Seek( Summary.ImportOffset );
		for( INT i=0; i<Summary.ImportCount; i++ )
			*this << *new(ImportMap)FObjectImport;
	}
	unguard;

	guard(LoadExportMap);
	if( Summary.ExportCount>0 )
	{
		Seek( Summary.ExportOffset );
		for( INT i=0; i<Summary.ExportCount; i++ )
			*this << *new(ExportMap)FObjectExport;
	}
	unguard;

	// Hash the exports by name, class and class package.
	{for( INT i=0; i<ARRAY_COUNT(ExportHash); i++ )
		ExportHash[i] = INDEX_NONE;}
	{for( INT i=0; i<ExportMap.Num(); i++ )
	{
		INT iHash = HashNames( ExportMap(i).ObjectName, GetExportClassName(i), GetExportClassPackage(i) ) & (ARRAY_COUNT(ExportHash)-1);
		ExportMap(i)._iHashNext = ExportHash[iHash];
		ExportHash[iHash] = i;
	}}

	GObjLoaders.AddItem( this );
	if( !(LoadFlags & LOAD_NoVerify) )
		Verify();
	Success = 1;
	unguard;
}

// Checks that every import can be found.
inline void ULinkerLoad::Verify()
{
	guard(ULinkerLoad::Verify);
	if( !Verified )
	{
		if( Cast<UPackage>(LinkerRoot) )
			Cast<UPackage>(LinkerRoot)->PackageFlags &= ~PKG_BrokenLinks;
		try
		{
			guard(ValidateImports);
			for( INT i=0; i<Summary.ImportCount; i++ )
				VerifyImport( i );
			unguard;
		}
		catch( const TCHAR* Error )
		{
			GObjLoaders.RemoveItem( this );
			throw( Error );
		}
	}
	Verified = 1;
	unguard;
}

// The package of export i's class.
inline FName ULinkerLoad::GetExportClassPackage( INT i )
{
	guardSlow(ULinkerLoad::GetExportClassPackage);
	FObjectExport& Export = ExportMap( i );
	if( Export.ClassIndex<0 )
	{
		FObjectImport& Import = ImportMap( -Export.ClassIndex-1 );
		return ImportMap( -Import.PackageIndex-1 ).ObjectName;
	}
	else if( Export.ClassIndex>0 )
	{
		return LinkerRoot->GetFName();
	}
	else
	{
		return NAME_Core;
	}
	unguardSlow;
}

// The name of export i's class.
inline FName ULinkerLoad::GetExportClassName( INT i )
{
	guardSlow(ULinkerLoad::GetExportClassName);
	FObjectExport& Export = ExportMap( i );
	if( Export.ClassIndex<0 )
	{
		return ImportMap( -Export.ClassIndex-1 ).ObjectName;
	}
	else if( Export.ClassIndex>0 )
	{
		return ExportMap( Export.ClassIndex-1 ).ObjectName;
	}
	else
	{
		return NAME_Class;
	}
	unguardSlow;
}

// Finds import i in the linker of the package that exports it. Some
// packages were split or renamed in early builds; the gotos retry under
// the newer names (UnrealI's objects moving to UnrealShare, Mesh becoming
// LodMesh).
inline void ULinkerLoad::VerifyImport( INT i )
{
	guard(ULinkerLoad::VerifyImport);
	SharewareHack:
	FObjectImport& Import = ImportMap(i);
	if
	(	Import.SourceIndex	!= INDEX_NONE
	||	Import.ClassPackage	== NAME_None
	||	Import.ClassName	== NAME_None
	||	Import.ObjectName	== NAME_None )
		return;

	INT Depth=0;
	UObject* Pkg=NULL;
	if( Import.PackageIndex==0 )
	{
		// A top-level package: find or open its linker.
		check(Import.ClassName==NAME_Package);
		check(Import.ClassPackage==NAME_Core);
		UPackage* TmpPkg = CreatePackage( NULL, *Import.ObjectName );
		SharewareKludge:
		try
		{
			Import.SourceLinker = GetPackageLinker( TmpPkg, NULL, LOAD_Throw | (LoadFlags & LOAD_Propagate), NULL, NULL );
		}
		catch( const TCHAR* Error )
		{
			if( TmpPkg->GetFName()==NAME_UnrealI )
			{
				TmpPkg = CreatePackage( NULL, TEXT("UnrealShare") );
				goto SharewareKludge;
			}
			appThrowf( Error );
		}
	}
	else
	{
		// Inside another import: use its linker.
		check(Import.PackageIndex<0);
		VerifyImport( -Import.PackageIndex-1 );
		Import.SourceLinker = ImportMap(-Import.PackageIndex-1).SourceLinker;
		check(Import.SourceLinker);
		FObjectImport* Top;
		for( Top=&Import; Top->PackageIndex<0; Top=&ImportMap(-Top->PackageIndex-1),Depth++ );
		Pkg = CreatePackage( NULL, *Top->ObjectName );
	}

	UBOOL SafeReplace = 0;
	Rehack:
	INT iHash = HashNames( Import.ObjectName, Import.ClassName, Import.ClassPackage ) & (ARRAY_COUNT(ExportHash)-1);
	for( INT j=Import.SourceLinker->ExportHash[iHash]; j!=INDEX_NONE; j=Import.SourceLinker->ExportMap(j)._iHashNext )
	{
		FObjectExport& Source = Import.SourceLinker->ExportMap( j );
		UBOOL ClassHack = Import.ClassPackage==NAME_UnrealI && Import.SourceLinker->GetExportClassPackage(j)==NAME_UnrealShare;
		if
		(	(Source.ObjectName                            ==Import.ObjectName               )
		&&	(Import.SourceLinker->GetExportClassName   (j)==Import.ClassName                )
		&&	(Import.SourceLinker->GetExportClassPackage(j)==Import.ClassPackage || ClassHack) )
		{
			// The export must be inside the same outer as the import.
			if( Import.PackageIndex<0 )
			{
				FObjectImport& ParentImport = ImportMap(-Import.PackageIndex-1);
				if( ParentImport.SourceLinker )
				{
					if( ParentImport.SourceIndex==INDEX_NONE )
					{
						if( Source.PackageIndex!=0 )
							continue;
					}
					else if( ParentImport.SourceIndex+1!=Source.PackageIndex )
					{
						if( Source.PackageIndex!=0 )
							continue;
					}
				}
			}
			if( !(Source.ObjectFlags & RF_Public) )
			{
				if( LoadFlags & LOAD_Forgiving )
				{
					if( Cast<UPackage>(LinkerRoot) )
						Cast<UPackage>(LinkerRoot)->PackageFlags |= PKG_BrokenLinks;
					debugf( TEXT("ERROR: Broken import: %s %s (file %s)"), *Import.ClassName, *GetImportFullName(i), *Import.SourceLinker->Filename );
					return;
				}
				appThrowf( LocalizeError(TEXT("FailedImportPrivate"),GPackage), *Import.ClassName, *GetImportFullName(i) );
			}
			Import.SourceIndex = j;
			break;
		}
	}
	if( appStricmp(*Import.ClassName,TEXT("Mesh"))==0 )
	{
		Import.ClassName = FName( TEXT("LodMesh"), FNAME_Add );
		goto Rehack;
	}

	if( Import.SourceIndex==INDEX_NONE && Pkg!=NULL )
	{
		// Not in the file: a native transient object will do, and a
		// class that may be replaced safely needs nothing.
		UObject* ClassPackage = FindObject<UPackage>( NULL, *Import.ClassPackage );
		if( ClassPackage )
		{
			UClass* FindClass = FindObject<UClass>( ClassPackage, *Import.ClassName );
			if( FindClass )
			{
				UObject* FindObject = StaticFindObject( FindClass, Pkg, *Import.ObjectName );
				if
				(	(FindObject)
				&&	(FindObject->GetFlags() & RF_Public)
				&&	(FindObject->GetFlags() & RF_Native)
				&&	(FindObject->GetFlags() & RF_Transient) )
				{
					Import.XObject = FindObject;
				}
				else if( FindClass->ClassFlags & CLASS_SafeReplace )
				{
					if( GCheckConflicts )
						debugf( TEXT("Missing %s %s"), FindClass->GetName(), *GetImportFullName(i) );
					SafeReplace = 1;
				}
			}
		}
		if( !Import.XObject && Pkg!=NULL && Pkg->GetFName()==NAME_UnrealI && Depth==1 )
		{
			// Try again with the object's group under UnrealShare.
			Import.PackageIndex = -ImportMap.Num()-1;
			FObjectImport& New  = *new(ImportMap)FObjectImport;
			New.ClassPackage	= NAME_Core;
			New.ClassName		= NAME_Package;
			New.PackageIndex	= 0;
			New.ObjectName		= NAME_UnrealShare;
			New.XObject			= NULL;
			New.SourceLinker	= NULL;
			New.SourceIndex		= INDEX_NONE;
			VerifyImport( ImportMap.Num()-1 );
			goto SharewareHack;
		}
		if( !Import.XObject && !SafeReplace )
		{
			if( LoadFlags & LOAD_Forgiving )
			{
				if( Cast<UPackage>(LinkerRoot) )
					Cast<UPackage>(LinkerRoot)->PackageFlags |= PKG_BrokenLinks;
				debugf( TEXT("ERROR: Broken import: %s %s (file %s)"), *Import.ClassName, *GetImportFullName(i), *Import.SourceLinker->Filename );
				return;
			}
			appThrowf( LocalizeError(TEXT("FailedImport"),GPackage), *Import.ClassName, *GetImportFullName(i) );
		}
	}
	unguard;
}

// Makes every export.
inline void ULinkerLoad::LoadAllObjects()
{
	guard(ULinkerLoad::LoadAllObjects);
	for( INT i=0; i<Summary.ExportCount; i++ )
		CreateExport( i );
	unguardobj;
}

// Finds an export by class, class package, name and (unless INDEX_NONE)
// outer. A Mesh that is not found is looked for as a LodMesh.
inline INT ULinkerLoad::FindExportIndex( FName ClassName, FName ClassPackage, FName ObjectName, INT PackageIndex )
{
	guard(ULinkerLoad::FindExportIndex);
	for( ; ; )
	{
		INT iHash = HashNames( ObjectName, ClassName, ClassPackage ) & (ARRAY_COUNT(ExportHash)-1);
		for( INT i=ExportHash[iHash]; i!=INDEX_NONE; i=ExportMap(i)._iHashNext )
		{
			if
			(	(ExportMap(i).ObjectName  ==ObjectName                              )
			&&	(ExportMap(i).PackageIndex==PackageIndex || PackageIndex==INDEX_NONE)
			&&	(GetExportClassPackage(i) ==ClassPackage                            )
			&&	(GetExportClassName   (i) ==ClassName                               ) )
				return i;
		}
		if( appStricmp(*ClassName,TEXT("Mesh"))==0 )
		{
			ClassName = FName( TEXT("LodMesh"), FNAME_Add );
			continue;
		}
		return INDEX_NONE;
	}
	unguard;
}

// Makes a named export of ObjectClass, or with LOAD_Verify only says
// whether there is one.
inline UObject* ULinkerLoad::Create( UClass* ObjectClass, FName ObjectName, DWORD LoadFlags, UBOOL Checked )
{
	guard(ULinkerLoad::Create);
	INT Index = FindExportIndex( ObjectClass->GetFName(), ObjectClass->GetOuter()->GetFName(), ObjectName, INDEX_NONE );
	if( Index!=INDEX_NONE )
		return (LoadFlags & LOAD_Verify) ? (UObject*)-1 : CreateExport(Index);
	if( Checked )
		appThrowf( LocalizeError(TEXT("FailedCreate"),GPackage), ObjectClass->GetName(), *ObjectName );
	return NULL;
	unguard;
}

// Reads an object's data, its super first for a struct.
inline void ULinkerLoad::Preload( UObject* Object )
{
	guard(ULinkerLoad::Preload);
	check(IsValid());
	check(Object);
	if( Object->GetLinker()==this )
	{
		if( Object->GetFlags() & RF_NeedLoad )
		{
			if( Object->IsA(UStruct::StaticClass()) )
				if( ((UStruct*)Object)->SuperField )
					Preload( ((UStruct*)Object)->SuperField );

			guard(LoadObject);
			FObjectExport& Export = ExportMap( Object->_LinkerIndex );
			check(Export._Object==Object);
			INT SavedPos = Loader->Tell();
			Loader->Seek( Export.SerialOffset );
			Loader->Precache( Export.SerialSize );

			Object->ClearFlags ( RF_NeedLoad );
			Object->SetFlags   ( RF_Preloading );
			Object->Serialize  ( *this );
			Object->ClearFlags ( RF_Preloading );

			// The object must read exactly what was written.
			if( Tell()-Export.SerialOffset!=Export.SerialSize )
				appErrorf( LocalizeError(TEXT("SerialSize"),GPackage), Object->GetFullName(), Tell()-Export.SerialOffset, Export.SerialSize );
			Loader->Seek( SavedPos );
			unguardf(( TEXT("(%s %i==%i/%i %i %i)"), Object->GetFullName(), Loader->Tell(), Loader->Tell(), Loader->TotalSize(), ExportMap( Object->_LinkerIndex ).SerialOffset, ExportMap( Object->_LinkerIndex ).SerialSize ));
		}
	}
	else if( Object->GetLinker() )
	{
		// Another linker's object.
		Object->GetLinker()->Preload( Object );
	}
	unguard;
}

// Lets go of export i's object.
inline void ULinkerLoad::DetachExport( INT i )
{
	guard(ULinkerLoad::DetachExport);
	FObjectExport& E = ExportMap( i );
	check(E._Object);
	if( !E._Object->IsValid() )
		appErrorf( TEXT("Linker object %s %s.%s is invalid"), *GetExportClassName(i), LinkerRoot->GetName(), *E.ObjectName );
	if( E._Object->GetLinker()!=this )
		appErrorf( TEXT("Linker object %s %s.%s mislinked"), *GetExportClassName(i), LinkerRoot->GetName(), *E.ObjectName );
	if( E._Object->_LinkerIndex!=i )
		appErrorf( TEXT("Linker object %s %s.%s misindexed"), *GetExportClassName(i), LinkerRoot->GetName(), *E.ObjectName );
	ExportMap(i)._Object->SetLinker( NULL, INDEX_NONE );
	unguard;
}

inline void ULinkerLoad::Serialize( FArchive& Ar )
{
	guard(ULinkerLoad::Serialize);
	ULinker::Serialize( Ar );
	LazyLoaders.CountBytes( Ar );
	unguard;
}

// Closes the file and lets go of everything loaded through this linker.
inline void ULinkerLoad::Destroy()
{
	guard(ULinkerLoad::Destroy);
	debugf( TEXT("Unloading: %s"), LinkerRoot->GetFullName() );
	DetachAllLazyLoaders( 0 );
	for( INT i=0; i<ExportMap.Num(); i++ )
		if( ExportMap(i)._Object )
			DetachExport( i );
	GObjLoaders.RemoveItem( this );
	if( Loader )
		delete Loader;
	Loader = NULL;
	Super::Destroy();
	unguardobj;
}

inline void ULinkerLoad::AttachLazyLoader( FLazyLoader* LazyLoader )
{
	guard(ULinkerLoad::AttachLazyLoader);
	LazyLoaders.AddItem( LazyLoader );
	LazyLoader->SavedAr  = this;
	LazyLoader->SavedPos = Tell();
	unguard;
}

inline void ULinkerLoad::DetachLazyLoader( FLazyLoader* LazyLoader )
{
	guard(ULinkerLoad::DetachLazyLoader);
	INT RemovedCount = LazyLoaders.RemoveItem( LazyLoader );
	if( RemovedCount!=1 )
		appErrorf( TEXT("Detachment inconsistency: %i (%s)"), RemovedCount, *Filename );
	LazyLoader->SavedAr  = NULL;
	LazyLoader->SavedPos = 0;
	unguard;
}

inline void ULinkerLoad::DetachAllLazyLoaders( UBOOL Load )
{
	guard(ULinkerLoad::DetachAllLazyLoaders);
	for( INT i=0; i<LazyLoaders.Num(); i++ )
	{
		FLazyLoader* LazyLoader = LazyLoaders( i );
		if( Load )
			LazyLoader->Load();
		LazyLoader->SavedAr  = NULL;
		LazyLoader->SavedPos = 0;
	}
	LazyLoaders.Empty();
	unguard;
}

inline void ULinkerLoad::Seek( INT InPos )
{
	guard(ULinkerLoad::Seek);
	Loader->Seek( InPos );
	unguard;
}

inline INT ULinkerLoad::Tell()
{
	guard(ULinkerLoad::Tell);
	return Loader->Tell();
	unguard;
}

inline INT ULinkerLoad::TotalSize()
{
	guard(ULinkerLoad::TotalSize);
	return Loader->TotalSize();
	unguard;
}

inline void ULinkerLoad::Serialize( void* V, INT Length )
{
	guard(ULinkerLoad::Serialize);
	Loader->Serialize( V, Length );
	unguard;
}

/*----------------------------------------------------------------------------
	ULinkerSave.
----------------------------------------------------------------------------*/

//
// A file saver.
//
class ULinkerSave : public ULinker, public FArchive
{
	DECLARE_CLASS(ULinkerSave,ULinker,CLASS_Transient,Core);
	NO_DEFAULT_CONSTRUCTOR(ULinkerSave);

	// Variables.
	FArchive* Saver GCC_BASE(ULinker);
	TArray<INT> ObjectIndices;
	TArray<INT> NameIndices;

	// Constructor.
	ULinkerSave( UObject* InParent, const TCHAR* InFilename );
	void Destroy();

	// FArchive interface.
	INT MapName( FName* Name );
	INT MapObject( UObject* Object );
	FArchive& operator<<( FName& Name )
	{
		guardSlow(ULinkerSave<<FName);
		INT Save = NameIndices(Name.GetIndex());
		return *this << AR_INDEX(Save);
		unguardobjSlow;
	}
	FArchive& operator<<( UObject*& Obj )
	{
		guardSlow(ULinkerSave<<UObject);
		INT Save = Obj ? ObjectIndices(Obj->GetIndex()) : 0;
		return *this << AR_INDEX(Save);
		unguardobjSlow;
	}
	void Seek( INT InPos );
	INT Tell();
	void Serialize( void* V, INT Length );
};

// Opens the file a package is saved to.
inline ULinkerSave::ULinkerSave( UObject* InParent, const TCHAR* InFilename )
:	ULinker( InParent, InFilename )
,	Saver( NULL )
{
	Saver = GFileManager->CreateFileWriter( InFilename, 0, GThrow );
	if( !Saver )
		appThrowf( LocalizeError(TEXT("OpenFailed"),GPackage) );

	Summary.Tag          = PACKAGE_FILE_TAG;
	Summary.FileVersion  = PACKAGE_FILE_VERSION;
	Summary.PackageFlags = Cast<UPackage>(LinkerRoot) ? Cast<UPackage>(LinkerRoot)->PackageFlags : 0;

	ArIsSaving     = 1;
	ArIsPersistent = 1;
	ArForEdit      = GIsEditor;
	ArForClient    = 1;
	ArForServer    = 1;

	// Index maps for every object and name there is.
	ObjectIndices.AddZeroed( UObject::GObjObjects.Num() );
	NameIndices  .AddZeroed( FName::GetMaxNames() );
	Success = 1;
}

inline void ULinkerSave::Destroy()
{
	guard(ULinkerSave::Destroy);
	if( Saver )
		delete Saver;
	Saver = NULL;
	Super::Destroy();
	unguard;
}

inline INT ULinkerSave::MapName( FName* Name )
{
	return NameIndices(Name->GetIndex());
}

inline INT ULinkerSave::MapObject( UObject* Object )
{
	return Object ? ObjectIndices(Object->GetIndex()) : 0;
}

inline void ULinkerSave::Seek( INT InPos )
{
	Saver->Seek( InPos );
}

inline INT ULinkerSave::Tell()
{
	return Saver->Tell();
}

inline void ULinkerSave::Serialize( void* V, INT Length )
{
	Saver->Serialize( V, Length );
}

/*----------------------------------------------------------------------------
	The End.
----------------------------------------------------------------------------*/
