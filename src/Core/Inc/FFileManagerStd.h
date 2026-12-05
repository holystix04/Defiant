/*=============================================================================
	FFileManagerStd.h: the file manager, on the C++ standard library
	(std::filesystem and file streams). It takes the place of Windows' own
	(FFileManagerWindows.h) on every platform.

	File names are the game's text (Windows-1252, PLAN.md M17) with either
	separator; they reach the system as UTF-8. Found names are listed in
	alphabetical order, ignoring case, as Windows' NTFS listed them.
=============================================================================*/

#include "FFileManagerGeneric.h"

class CORE_API FFileManagerStd : public FFileManagerGeneric
{
public:
	FArchive* CreateFileReader( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error );
	FArchive* CreateFileWriter( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error );
	INT FileSize( const TCHAR* Filename );
	UBOOL Copy( const TCHAR* DestFile, const TCHAR* SrcFile, UBOOL ReplaceExisting, UBOOL EvenIfReadOnly, UBOOL Attributes, void (*Progress)(FLOAT Fraction) );
	UBOOL Delete( const TCHAR* Filename, UBOOL RequireExists=0, UBOOL EvenReadOnly=0 );
	UBOOL Move( const TCHAR* Dest, const TCHAR* Src, UBOOL Replace=1, UBOOL EvenIfReadOnly=0, UBOOL Attributes=0 );
	SQWORD GetGlobalTime( const TCHAR* Filename );
	UBOOL SetGlobalTime( const TCHAR* Filename );
	UBOOL MakeDirectory( const TCHAR* Path, UBOOL Tree=0 );
	UBOOL DeleteDirectory( const TCHAR* Path, UBOOL RequireExists=0, UBOOL Tree=0 );
	TArray<FString> FindFiles( const TCHAR* Filename, UBOOL Files, UBOOL Directories );
	TArray<FString> FindFilesSortedByDate( const TCHAR* Filename, UBOOL Files, UBOOL Directories );
	UBOOL SetDefaultDirectory( const TCHAR* Filename );
	FString GetDefaultDirectory();
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
