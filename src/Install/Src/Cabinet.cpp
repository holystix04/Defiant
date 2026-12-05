/*=============================================================================
	Cabinet.cpp: the cabinets, through libunshield (Cabinet.h).

	libunshield does its reading and writing through callbacks it is given
	(UnshieldIoCallbacks), shaped after the C library's: fopen, fseek,
	fread, and opendir and readdir, with which it finds the other cabinet
	files beside the header whatever their case. Here they read from the
	install source, and the one file libunshield writes at a time goes to
	the sink Extract was given.
=============================================================================*/

// The installer shares no layouts with the engine: the default packing,
// not the engine's /Zp4.
#pragma pack(push, 8)

#include <stdio.h>
#include <string.h>
#include <memory>
// libunshield and the directory entries its callbacks return (on Windows,
// from the header vendor/unshield/win32_msvc supplies, whose functions go
// unused here).
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "libunshield.h"
#include <dirent.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#include "Cabinet.h"

// What the callbacks work with: the source, and where the file being
// extracted goes.
struct FCabinetIo
{
	FInstallSource* Source;
	const FCabinet::FSink* Sink;
};

/*-----------------------------------------------------------------------------
	The callbacks.
-----------------------------------------------------------------------------*/

// A file libunshield has open: one of the source's, or its output.
struct FIoFile
{
	bool Output;
	std::unique_ptr<FSourceFile> File;
	uint64_t Position;
};

// A directory libunshield is reading.
struct FIoDirectory
{
	std::vector<FSourceEntry> Entries;
	size_t Next;
	struct dirent Entry;
};

//
// A path libunshield made, as a path of the source: "./data1.hdr" is
// "data1.hdr".
//
static std::string SourcePath( const char* Name )
{
	std::string Path( Name );
	for( char& C : Path )
		if( C=='\\' )
			C = '/';
	while( Path.compare( 0, 2, "./" )==0 )
		Path.erase( 0, 2 );
	if( Path=="." )
		Path.clear();
	return Path;
}

static void* IoOpen( const char* Name, const char* Modes, void* User )
{
	FCabinetIo* Io = (FCabinetIo*)User;
	if( strchr( Modes, 'w' ) )
		return Io->Sink ? new FIoFile{ true, NULL, 0 } : NULL;
	std::unique_ptr<FSourceFile> File = Io->Source->Open( SourcePath( Name ) );
	if( !File )
		return NULL;
	return new FIoFile{ false, std::move(File), 0 };
}

static int IoSeek( void* Handle, long Offset, int Whence, void* )
{
	FIoFile* File = (FIoFile*)Handle;
	if( File->Output )
		return -1;
	int64_t Base = Whence==SEEK_SET ? 0 : Whence==SEEK_CUR ? (int64_t)File->Position : (int64_t)File->File->Size();
	if( Base+Offset<0 )
		return -1;
	File->Position = (uint64_t)(Base + Offset);
	return 0;
}

static long IoTell( void* Handle, void* )
{
	return (long)((FIoFile*)Handle)->Position;
}

static size_t IoRead( void* Dest, size_t Size, size_t Count, void* Handle, void* )
{
	FIoFile* File = (FIoFile*)Handle;
	if( File->Output || !Size )
		return 0;
	size_t Got = File->File->Read( File->Position, Dest, Size*Count );
	File->Position += Got;
	return Got / Size;
}

static size_t IoWrite( const void* Data, size_t Size, size_t Count, void* Handle, void* User )
{
	FCabinetIo* Io = (FCabinetIo*)User;
	FIoFile* File = (FIoFile*)Handle;
	if( !File->Output || !Io->Sink || !(*Io->Sink)( Data, Size*Count ) )
		return 0;
	return Count;
}

static int IoClose( void* Handle, void* )
{
	delete (FIoFile*)Handle;
	return 0;
}

static void* IoOpenDirectory( const char* Name, void* User )
{
	FCabinetIo* Io = (FCabinetIo*)User;
	FIoDirectory* Dir = new FIoDirectory;
	Dir->Next = 0;
	if( !Io->Source->List( SourcePath( Name ), Dir->Entries ) )
	{
		delete Dir;
		return NULL;
	}
	return Dir;
}

static struct dirent* IoReadDirectory( void* Handle, void* )
{
	FIoDirectory* Dir = (FIoDirectory*)Handle;
	if( Dir->Next>=Dir->Entries.size() )
		return NULL;
	const std::string& Name = Dir->Entries[Dir->Next++].Name;
	memset( &Dir->Entry, 0, sizeof(Dir->Entry) );
	strncpy( Dir->Entry.d_name, Name.c_str(), sizeof(Dir->Entry.d_name)-1 );
	return &Dir->Entry;
}

static int IoCloseDirectory( void* Handle, void* )
{
	delete (FIoDirectory*)Handle;
	return 0;
}

static const UnshieldIoCallbacks Callbacks =
{
	IoOpen, IoSeek, IoTell, IoRead, IoWrite, IoClose, IoOpenDirectory, IoCloseDirectory, IoReadDirectory,
};

/*-----------------------------------------------------------------------------
	FCabinet.
-----------------------------------------------------------------------------*/

FCabinet::FCabinet()
:	Handle( NULL )
,	Io( new FCabinetIo{ NULL, NULL } )
{}

FCabinet::~FCabinet()
{
	if( Handle )
		unshield_close( Handle );
	delete Io;
}

bool FCabinet::Open( FInstallSource& Source, const std::string& HeaderPath, std::string& Error )
{
	unshield_set_log_level( UNSHIELD_LOG_LEVEL_ERROR );
	Io->Source = &Source;
	Handle = unshield_open2( HeaderPath.c_str(), &Callbacks, Io );
	if( !Handle )
	{
		Error = "its InstallShield cabinets (" + HeaderPath + ") can't be read";
		return false;
	}
	// The files go by their file group, which on this disc is where they
	// are installed ("system", "mp3"; the installer's own are groups such as
	// "<Support>English Files"), then by their directory, if they have one.
	for( int g=0; g<unshield_file_group_count( Handle ); g++ )
	{
		UnshieldFileGroup* Group = unshield_file_group_get( Handle, g );
		if( !Group || !Group->name )
			continue;
		for( unsigned i=Group->first_file; i<=Group->last_file; i++ )
		{
			if( !unshield_file_is_valid( Handle, i ) )
				continue;
			const char* Dir  = unshield_directory_name( Handle, unshield_file_directory( Handle, i ) );
			const char* Name = unshield_file_name( Handle, i );
			if( !Name )
				continue;
			std::string Path = std::string(Group->name) + "/";
			if( Dir && *Dir )
				Path += std::string(Dir) + "/";
			Path += Name;
			for( char& C : Path )
				if( C=='\\' )
					C = '/';
			AllFiles.push_back( FFile{ Path, (uint64_t)unshield_file_size( Handle, i ), (int)i } );
		}
	}
	return true;
}

bool FCabinet::Extract( const FFile& File, const FSink& Sink )
{
	// The name only has to reach IoOpen, which sends the bytes to Sink; it
	// can't be a real file's.
	Io->Sink = &Sink;
	bool Result = unshield_file_save( Handle, File.Index, "<sink>" );
	Io->Sink = NULL;
	return Result;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/

#pragma pack(pop)
