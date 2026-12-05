/*=============================================================================
	FFileManagerStd.cpp: the file manager on the C++ standard library
	(FFileManagerStd.h).

	Reading and writing keep the buffering of Windows' file manager, which
	this replaces: reads through a 1 KB buffer, writes through a 4 KB one
	that goes to the file when full, on a seek and on close.
=============================================================================*/

// The standard library first, so that Core's macros can't reach into it.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>
#include "CorePrivate.h"
#include "FFileManagerStd.h"

namespace fs = std::filesystem;

/*-----------------------------------------------------------------------------
	Names.
-----------------------------------------------------------------------------*/

#if !_WIN32
//
// A name folded to lower case, A to Z only, as Windows' file systems compare
// names (the disc's names are ASCII).
//
static std::string FoldCase( std::string Name )
{
	for( char& c : Name )
		if( c>='A' && c<='Z' )
			c += 'a'-'A';
	return Name;
}

//
// What a directory holds, by folded name, as of its modification time: a
// file added or removed since then changes the time, and the directory is
// read again.
//
struct FDirectoryNames
{
	fs::file_time_type Stamp;
	std::unordered_map<std::string,std::string> Names;
};
static std::mutex GDirectoryLock;
static std::unordered_map<std::string,FDirectoryNames> GDirectories;

//
// The name of the entry of Dir that is Name but for case, or "" if there is
// none.
//
static std::string FindIgnoringCase( const fs::path& Dir, const std::string& Name )
{
	std::error_code Error;
	fs::file_time_type Stamp = fs::last_write_time( Dir, Error );
	if( Error )
		return std::string();
	std::lock_guard<std::mutex> Lock( GDirectoryLock );
	FDirectoryNames& Entry = GDirectories[Dir.string()];
	if( Entry.Names.empty() || Entry.Stamp!=Stamp )
	{
		Entry.Stamp = Stamp;
		Entry.Names.clear();
		for( fs::directory_iterator It( Dir, Error ), End; !Error && It!=End; It.increment(Error) )
		{
			std::string Found = It->path().filename().string();
			Entry.Names.emplace( FoldCase(Found), Found );
		}
	}
	auto Found = Entry.Names.find( FoldCase(Name) );
	return Found!=Entry.Names.end() ? Found->second : std::string();
}

//
// The path as it is on disk, where it differs from the game's only by case
// (PLAN.md M41): the game names its files as Windows let it
// ("..\System\Engine.u", "..\maps\M01_Station.dsm"), whatever case the
// files were installed in. Each part of the path that isn't there as named
// is looked for in its directory, ignoring case. From the first part that
// isn't found either way, the rest is kept as named: a file to be made.
//
static fs::path ResolveCase( const fs::path& Path )
{
	std::error_code Error;
	if( Path.empty() || fs::exists( fs::symlink_status( Path, Error ) ) )
		return Path;
	fs::path Result = Path.root_path();
	bool Found = true;
	for( const fs::path& Part : Path.relative_path() )
	{
		fs::path Next = Result / Part;
		if( Found && Part!=".." && Part!="." && !fs::exists( fs::symlink_status( Next, Error ) ) )
		{
			std::string Name = FindIgnoringCase( Result.empty() ? fs::path(".") : Result, Part.string() );
			Found = !Name.empty();
			if( Found )
				Next = Result / Name;
		}
		Result = Next;
	}
	return Result;
}
#endif

//
// A file name of the game's as a path of the system's: UTF-8, and with '/'
// for a separator, which Windows takes as well as '\'. Elsewhere, the path
// is the one on disk that matches the name but for case.
//
static fs::path ToPath( const TCHAR* Filename )
{
	INT Size = appStrlen(Filename)*3 + 1;
	std::string Utf8( Size, '\0' );
	appToUtf8( Filename, &Utf8[0], Size );
	Utf8.resize( strlen(Utf8.c_str()) );
	std::replace( Utf8.begin(), Utf8.end(), '\\', '/' );
	fs::path Path( std::u8string( Utf8.begin(), Utf8.end() ) );
#if _WIN32
	return Path;
#else
	return ResolveCase( Path );
#endif
}

//
// A path of the system's as the game's text.
//
static FString FromPath( const fs::path& Path )
{
	std::u8string Utf8 = Path.u8string();
	std::vector<TCHAR> Text( Utf8.size() + 1 );
	appFromUtf8( (const char*)Utf8.c_str(), &Text[0], (INT)Text.size() );
	return FString( &Text[0] );
}

//
// Whether a name matches a wildcard pattern: '*' for any run of characters,
// '?' for any one. Case is ignored.
//
static UBOOL MatchesWildcard( const TCHAR* Pattern, const TCHAR* Name )
{
	for( ; *Pattern; Pattern++, Name++ )
	{
		if( *Pattern=='*' )
		{
			for( const TCHAR* Rest=Name; ; Rest++ )
			{
				if( MatchesWildcard( Pattern+1, Rest ) )
					return 1;
				if( !*Rest )
					return 0;
			}
		}
		if( !*Name || (*Pattern!='?' && appToUpper(*Pattern)!=appToUpper(*Name)) )
			return 0;
	}
	return *Name==0;
}

//
// What a search lists: a name, and when it was last written to.
//
struct FFoundFile
{
	FString			Name;
	fs::file_time_type	WriteTime;
};

//
// The files or directories (or both) that a search pattern matches, in
// alphabetical order. The pattern's last part may have wildcards, as
// Windows' FindFirstFile took them; "*.*" matches every name.
//
static std::vector<FFoundFile> Find( const TCHAR* Filename, UBOOL Files, UBOOL Directories )
{
	// The directory, and the pattern within it.
	FString Spec( Filename );
	INT Separator = Max( Spec.InStr(TEXT("\\"),1), Spec.InStr(TEXT("/"),1) );
	FString Dir     = Separator>0 ? Spec.Left(Separator) : Separator==0 ? FString(TEXT("/")) : FString(TEXT("."));
	FString Pattern = Spec.Mid( Separator+1 );
	if( Pattern==TEXT("*.*") )
		Pattern = TEXT("*");

	std::vector<FFoundFile> Result;
	std::error_code Error;
	for( fs::directory_iterator It( ToPath(*Dir), Error ), End; !Error && It!=End; It.increment(Error) )
	{
		FString Name = FromPath( It->path().filename() );
		if( !MatchesWildcard( *Pattern, *Name ) )
			continue;
		std::error_code StatusError;
		UBOOL IsDirectory = It->is_directory( StatusError );
		if( IsDirectory ? Directories : Files )
		{
			FFoundFile Found;
			Found.Name      = Name;
			Found.WriteTime = It->last_write_time( StatusError );
			Result.push_back( Found );
		}
	}
	std::sort( Result.begin(), Result.end(), []( const FFoundFile& A, const FFoundFile& B )
	{
		return appStricmp( *A.Name, *B.Name )<0;
	});
	return Result;
}

/*-----------------------------------------------------------------------------
	Reading.
-----------------------------------------------------------------------------*/

class FArchiveStdReader : public FArchive
{
public:
	FArchiveStdReader( std::ifstream* InFile, FOutputDevice* InError, INT InSize )
	:	File			( InFile )
	,	Error			( InError )
	,	Size			( InSize )
	,	Pos				( 0 )
	,	BufferBase		( 0 )
	,	BufferCount		( 0 )
	{
		ArIsLoading = ArIsPersistent = 1;
	}
	~FArchiveStdReader()
	{
		if( File )
			Close();
	}
	void Precache( INT HintCount )
	{
		guardSlow(FArchiveStdReader::Precache);
		checkSlow(Pos==BufferBase+BufferCount);
		BufferBase = Pos;
		BufferCount = Min( Min( HintCount, (INT)(ARRAY_COUNT(Buffer) - (Pos&(ARRAY_COUNT(Buffer)-1))) ), Size-Pos );
		INT Count = Read( Buffer, BufferCount );
		if( Count!=BufferCount )
		{
			ArIsError = 1;
			Error->Logf( TEXT("ReadFile failed: Count=%i BufferCount=%i"), Count, BufferCount );
		}
		unguardSlow;
	}
	void Seek( INT InPos )
	{
		guard(FArchiveStdReader::Seek);
		check(InPos>=0);
		check(InPos<=Size);
		File->clear();
		if( !File->seekg( InPos ) )
		{
			ArIsError = 1;
			Error->Logf( TEXT("SetFilePointer Failed %i/%i: %i"), InPos, Size, Pos );
		}
		Pos         = InPos;
		BufferBase  = Pos;
		BufferCount = 0;
		unguard;
	}
	INT Tell()
	{
		return Pos;
	}
	INT TotalSize()
	{
		return Size;
	}
	UBOOL Close()
	{
		delete File;
		File = NULL;
		return !ArIsError;
	}
	void Serialize( void* V, INT Length )
	{
		guardSlow(FArchiveStdReader::Serialize);
		while( Length>0 )
		{
			INT Copy = Min( Length, BufferBase+BufferCount-Pos );
			if( Copy==0 )
			{
				// A long read skips the buffer.
				if( Length >= ARRAY_COUNT(Buffer) )
				{
					INT Count = Read( V, Length );
					if( Count!=Length )
					{
						ArIsError = 1;
						Error->Logf( TEXT("ReadFile failed: Count=%i Length=%i"), Count, Length );
					}
					Pos += Length;
					BufferBase += Length;
					return;
				}
				Precache( MAXINT );
				Copy = Min( Length, BufferBase+BufferCount-Pos );
				if( Copy<=0 )
				{
					ArIsError = 1;
					Error->Logf( TEXT("ReadFile beyond EOF %i+%i/%i"), Pos, Length, Size );
				}
				if( ArIsError )
					return;
			}
			appMemcpy( V, Buffer+Pos-BufferBase, Copy );
			Pos       += Copy;
			Length    -= Copy;
			V          = (BYTE*)V + Copy;
		}
		unguardSlow;
	}
protected:
	// Reads from the file, returning how much was read.
	INT Read( void* V, INT Length )
	{
		File->read( (char*)V, Length );
		return (INT)File->gcount();
	}

	std::ifstream*	File;
	FOutputDevice*	Error;
	INT				Size;
	INT				Pos;
	INT				BufferBase;
	INT				BufferCount;
	BYTE			Buffer[1024];
};

/*-----------------------------------------------------------------------------
	Writing.
-----------------------------------------------------------------------------*/

class FArchiveStdWriter : public FArchive
{
public:
	FArchiveStdWriter( std::fstream* InFile, FOutputDevice* InError, INT InPos )
	:	File		( InFile )
	,	Error		( InError )
	,	Pos			( InPos )
	,	BufferCount	( 0 )
	{}
	~FArchiveStdWriter()
	{
		if( File )
			Close();
	}
	void Seek( INT InPos )
	{
		Flush();
		if( !File->seekp( InPos ) )
		{
			ArIsError = 1;
			Error->Logf( LocalizeError("SeekFailed",TEXT("Core")) );
		}
		Pos = InPos;
	}
	INT Tell()
	{
		return Pos;
	}
	UBOOL Close()
	{
		guardSlow(FArchiveStdWriter::Close);
		if( File )
		{
			Flush();
			File->close();
			if( File->fail() )
			{
				ArIsError = 1;
				Error->Logf( LocalizeError("WriteFailed",TEXT("Core")) );
			}
			delete File;
			File = NULL;
		}
		return !ArIsError;
		unguardSlow;
	}
	void Serialize( void* V, INT Length )
	{
		Pos += Length;
		INT Copy;
		while( Length > (Copy=ARRAY_COUNT(Buffer)-BufferCount) )
		{
			appMemcpy( Buffer+BufferCount, V, Copy );
			BufferCount += Copy;
			Length      -= Copy;
			V            = (BYTE*)V + Copy;
			Flush();
		}
		if( Length )
		{
			appMemcpy( Buffer+BufferCount, V, Length );
			BufferCount += Length;
		}
	}
	void Flush()
	{
		if( BufferCount && !File->write( (const char*)Buffer, BufferCount ) )
		{
			ArIsError = 1;
			Error->Logf( LocalizeError("WriteFailed",TEXT("Core")) );
		}
		BufferCount = 0;
	}
protected:
	std::fstream*	File;
	FOutputDevice*	Error;
	INT				Pos;
	INT				BufferCount;
	BYTE			Buffer[4096];
};

/*-----------------------------------------------------------------------------
	FFileManagerStd.
-----------------------------------------------------------------------------*/

// Makes a file writable, as clearing its attributes did on Windows.
static void MakeWritable( const fs::path& Path )
{
	std::error_code Error;
	fs::permissions( Path, fs::perms::owner_write, fs::perm_options::add, Error );
}

FArchive* FFileManagerStd::CreateFileReader( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
{
	guard(FFileManagerStd::CreateFileReader);
	INT Size = FileSize( Filename );
	std::ifstream* File = Size>=0 ? new std::ifstream( ToPath(Filename), std::ios::in | std::ios::binary ) : NULL;
	if( !File || !File->is_open() )
	{
		delete File;
		if( Flags & FILEREAD_NoFail )
			appErrorf( TEXT("Failed to read file: %s"), Filename );
		return NULL;
	}
	return new(TEXT("StdFileReader"))FArchiveStdReader( File, Error, Size );
	unguard;
}

FArchive* FFileManagerStd::CreateFileWriter( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
{
	guard(FFileManagerStd::CreateFileWriter);
	fs::path Path = ToPath( Filename );
	std::error_code StatusError;
	UBOOL Exists = fs::exists( Path, StatusError );
	if( Flags & FILEWRITE_EvenIfReadOnly )
		MakeWritable( Path );

	// Appending keeps what is there; otherwise the file starts empty.
	// FILEWRITE_AllowRead needs nothing: others may always read.
	std::fstream* File = NULL;
	if( !(Exists && (Flags & FILEWRITE_NoReplaceExisting)) )
	{
		File = new std::fstream;
		File->rdbuf()->pubsetbuf( NULL, 0 );
		if( Exists && (Flags & FILEWRITE_Append) )
			File->open( Path, std::ios::in | std::ios::out | std::ios::binary );
		else
			File->open( Path, std::ios::out | std::ios::trunc | std::ios::binary );
	}
	if( !File || !File->is_open() )
	{
		delete File;
		if( Flags & FILEWRITE_NoFail )
			appErrorf( TEXT("Failed to create file: %s"), Filename );
		return NULL;
	}
	INT Pos = 0;
	if( Flags & FILEWRITE_Append )
	{
		File->seekp( 0, std::ios::end );
		Pos = (INT)File->tellp();
	}
	return new(TEXT("StdFileWriter"))FArchiveStdWriter( File, Error, Pos );
	unguard;
}

INT FFileManagerStd::FileSize( const TCHAR* Filename )
{
	guard(FFileManagerStd::FileSize);
	fs::path Path = ToPath( Filename );
	std::error_code Error;
	if( !fs::is_regular_file( Path, Error ) )
		return -1;
	std::uintmax_t Size = fs::file_size( Path, Error );
	return Error ? -1 : (INT)Size;
	unguard;
}

UBOOL FFileManagerStd::Copy( const TCHAR* DestFile, const TCHAR* SrcFile, UBOOL ReplaceExisting, UBOOL EvenIfReadOnly, UBOOL Attributes, void (*Progress)(FLOAT Fraction) )
{
	guard(FFileManagerStd::Copy);
	fs::path Dest = ToPath( DestFile );
	if( EvenIfReadOnly )
		MakeWritable( Dest );
	UBOOL Result;
	if( Progress )
		Result = FFileManagerGeneric::Copy( DestFile, SrcFile, ReplaceExisting, EvenIfReadOnly, Attributes, Progress );
	else
	{
		std::error_code Error;
		Result = fs::copy_file( ToPath(SrcFile), Dest, ReplaceExisting ? fs::copy_options::overwrite_existing : fs::copy_options::none, Error );
	}
	if( Result && !Attributes )
		MakeWritable( Dest );
	return Result;
	unguard;
}

UBOOL FFileManagerStd::Delete( const TCHAR* Filename, UBOOL RequireExists, UBOOL EvenReadOnly )
{
	guard(FFileManagerStd::Delete);
	fs::path Path = ToPath( Filename );
	std::error_code Error;
	fs::file_status Status = fs::symlink_status( Path, Error );
	if( !fs::exists(Status) )
		return !RequireExists;
	if( fs::is_directory(Status) )
		return 0;
	if( EvenReadOnly )
		MakeWritable( Path );
	return fs::remove( Path, Error );
	unguard;
}

UBOOL FFileManagerStd::Move( const TCHAR* Dest, const TCHAR* Src, UBOOL Replace, UBOOL EvenIfReadOnly, UBOOL Attributes )
{
	guard(FFileManagerStd::Move);
	// Like Windows' file manager, this always replaces the destination.
	Delete( Dest, 0, 1 );
	std::error_code Error;
	fs::rename( ToPath(Src), ToPath(Dest), Error );

	// Across file systems, a copy.
	UBOOL Result = !Error || FFileManagerGeneric::Move( Dest, Src, 1, EvenIfReadOnly, Attributes );
	if( !Result )
		debugf( NAME_Warning, TEXT("Error moving file '%s' to '%s'"), Src, Dest );
	return Result;
	unguard;
}

// Neither of these was ever used, and Windows' did nothing.
SQWORD FFileManagerStd::GetGlobalTime( const TCHAR* Filename )
{
	return 0;
}
UBOOL FFileManagerStd::SetGlobalTime( const TCHAR* Filename )
{
	return 0;
}

UBOOL FFileManagerStd::MakeDirectory( const TCHAR* Path, UBOOL Tree )
{
	guard(FFileManagerStd::MakeDirectory);
	fs::path Dir = ToPath( Path );
	std::error_code Error;
	if( Tree )
		fs::create_directories( Dir, Error );
	else
		fs::create_directory( Dir, Error );
	return fs::is_directory( Dir, Error );
	unguard;
}

UBOOL FFileManagerStd::DeleteDirectory( const TCHAR* Path, UBOOL RequireExists, UBOOL Tree )
{
	guard(FFileManagerStd::DeleteDirectory);
	if( Tree )
		return FFileManagerGeneric::DeleteDirectory( Path, RequireExists, Tree );
	fs::path Dir = ToPath( Path );
	std::error_code Error;
	fs::file_status Status = fs::status( Dir, Error );
	if( !fs::exists(Status) )
		return !RequireExists;
	if( !fs::is_directory(Status) )
		return 0;
	return fs::remove( Dir, Error );
	unguard;
}

TArray<FString> FFileManagerStd::FindFiles( const TCHAR* Filename, UBOOL Files, UBOOL Directories )
{
	guard(FFileManagerStd::FindFiles);
	TArray<FString> Result;
	std::vector<FFoundFile> Found = Find( Filename, Files, Directories );
	for( size_t i=0; i<Found.size(); i++ )
		new(Result)FString( Found[i].Name );
	return Result;
	unguard;
}

// Newest first; files written at the same time stay in alphabetical order.
TArray<FString> FFileManagerStd::FindFilesSortedByDate( const TCHAR* Filename, UBOOL Files, UBOOL Directories )
{
	guard(FFileManagerStd::FindFilesSortedByDate);
	std::vector<FFoundFile> Found = Find( Filename, Files, Directories );
	std::stable_sort( Found.begin(), Found.end(), []( const FFoundFile& A, const FFoundFile& B )
	{
		return A.WriteTime > B.WriteTime;
	});
	TArray<FString> Result;
	for( size_t i=0; i<Found.size(); i++ )
		new(Result)FString( Found[i].Name );
	return Result;
	unguard;
}

UBOOL FFileManagerStd::SetDefaultDirectory( const TCHAR* Filename )
{
	guard(FFileManagerStd::SetDefaultDirectory);
	std::error_code Error;
	fs::current_path( ToPath(Filename), Error );
	return !Error;
	unguard;
}

FString FFileManagerStd::GetDefaultDirectory()
{
	guard(FFileManagerStd::GetDefaultDirectory);
	std::error_code Error;
	fs::path Path = fs::current_path( Error );
	return Error ? FString() : FromPath( Path );
	unguard;
}

/*-----------------------------------------------------------------------------
	Paths for code outside the file manager.
-----------------------------------------------------------------------------*/

//
// A file name of the game's as the system's path, in UTF-8, for code that
// opens files itself (the music streams): '/' for a separator, and on Linux
// the case of the file on disk.
//
CORE_API char* appSystemPath( const TCHAR* Filename, char* Out, INT OutSize )
{
	guard(appSystemPath);
	std::u8string Utf8 = ToPath( Filename ).u8string();
	INT Size = Min<INT>( (INT)Utf8.size(), OutSize-1 );
	appMemcpy( Out, Utf8.c_str(), Size );
	Out[Size] = 0;
	return Out;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
