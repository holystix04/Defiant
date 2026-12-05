/*=============================================================================
	Source.cpp: the installer's sources, an ISO image or a directory
	(Source.h).

	An ISO 9660 image is read with our own reader, from the standard (ECMA-119)
	and Microsoft's Joliet extension:

	- 2048-byte sectors; the volume descriptors start at sector 16 and end
	  with one of type 255. Type 1 is the primary volume, with short
	  upper-case names; type 2 with the escape sequence %/@, %/C or %/E is
	  Joliet's, with the same files under UCS-2 names in their own case.
	- Each descriptor has its root directory's record at byte 156.
	- A directory is a run of records, none across a sector's end (a zero
	  length means the rest of the sector is empty). A record has its length
	  (byte 0), its extent's first sector (2, little-endian), its size (10),
	  its flags (25: 2 a directory, 0x80 not the last extent of the file),
	  and its name (its length at 32, the name from 33). Names end in ";1",
	  the version; the first two records are the directory itself and its
	  parent.
=============================================================================*/

// The installer shares no layouts with the engine: the default packing,
// not the engine's /Zp4.
#pragma pack(push, 8)

#include <algorithm>
#include <fstream>
#include <mutex>
#include <string.h>
#include "Source.h"

namespace fs = std::filesystem;

bool SameName( const std::string& A, const std::string& B )
{
	if( A.size()!=B.size() )
		return false;
	for( size_t i=0; i<A.size(); i++ )
	{
		char a = A[i], b = B[i];
		if( a>='A' && a<='Z' ) a += 'a'-'A';
		if( b>='A' && b<='Z' ) b += 'a'-'A';
		if( a!=b )
			return false;
	}
	return true;
}

//
// A path's parts, between its slashes.
//
static std::vector<std::string> SplitPath( const std::string& Path )
{
	std::vector<std::string> Parts;
	std::string Part;
	for( char C : Path )
	{
		if( C=='/' || C=='\\' )
		{
			if( !Part.empty() )
				Parts.push_back( Part );
			Part.clear();
		}
		else Part += C;
	}
	if( !Part.empty() )
		Parts.push_back( Part );
	return Parts;
}

static fs::path PathFromUtf8( const std::string& S )
{
	return fs::path( std::u8string( (const char8_t*)S.data(), S.size() ) );
}

static std::string Utf8FromPath( const fs::path& P )
{
	std::u8string S = P.u8string();
	return std::string( (const char*)S.data(), S.size() );
}

/*-----------------------------------------------------------------------------
	An ISO image.
-----------------------------------------------------------------------------*/

class FIsoImage : public FInstallSource
{
public:
	enum { SECTOR = 2048 };

	struct FExtent { uint32_t Sector, Size; };
	struct FNode
	{
		std::string Name;
		bool Directory = false;
		uint64_t Size = 0;
		std::vector<FExtent> Extents;
		std::vector<FNode> Children;
	};

	class FIsoFile : public FSourceFile
	{
	public:
		FIsoFile( FIsoImage& InImage, const FNode& InNode ) : Image( InImage ), Node( InNode ) {}
		uint64_t Size() const { return Node.Size; }
		size_t Read( uint64_t Offset, void* Dest, size_t Count )
		{
			size_t Done = 0;
			uint64_t Start = 0;
			for( const FExtent& Extent : Node.Extents )
			{
				uint64_t End = Start + Extent.Size;
				while( Done<Count && Offset+Done>=Start && Offset+Done<End )
				{
					uint64_t Within = Offset + Done - Start;
					size_t Take = (size_t)std::min<uint64_t>( Count-Done, End-(Offset+Done) );
					size_t Got  = Image.ReadAt( (uint64_t)Extent.Sector*SECTOR + Within, (char*)Dest+Done, Take );
					Done += Got;
					if( Got<Take )
						return Done;
				}
				Start = End;
			}
			return Done;
		}
	private:
		FIsoImage& Image;
		const FNode& Node;
	};

	FIsoImage( const fs::path& InPath )
	:	Path( InPath )
	,	Stream( InPath, std::ios::binary )
	{}

	//
	// Reads the volume descriptors and the directory tree, Joliet's if the
	// image has it. Returns false, with Error saying why, if it isn't an
	// image this can read.
	//
	bool Load( std::string& Error )
	{
		if( !Stream )
		{
			Error = "can't be opened";
			return false;
		}
		std::vector<uint8_t> Primary, Joliet, Descriptor( SECTOR );
		for( uint32_t Sector=16; Sector<16+64; Sector++ )
		{
			if( ReadAt( (uint64_t)Sector*SECTOR, Descriptor.data(), SECTOR )!=SECTOR || memcmp( &Descriptor[1], "CD001", 5 )!=0 )
				break;
			uint8_t Type = Descriptor[0];
			if( Type==255 )
				break;
			if( Type==1 && Primary.empty() )
				Primary = Descriptor;
			else if
			(	Type==2 && Joliet.empty() && Descriptor[88]=='%' && Descriptor[89]=='/'
			&&	(Descriptor[90]=='@' || Descriptor[90]=='C' || Descriptor[90]=='E') )
				Joliet = Descriptor;
		}
		if( Primary.empty() )
		{
			Error = "is not an ISO 9660 image (a .bin, .mdf or .nrg image has to be made into a .iso first)";
			return false;
		}
		UsesJoliet = !Joliet.empty();
		const uint8_t* RootRecord = &(UsesJoliet ? Joliet : Primary)[156];
		Root.Directory = true;
		Root.Extents.push_back( FExtent{ Read32(RootRecord+2), Read32(RootRecord+10) } );
		Root.Size = Root.Extents[0].Size;
		NodeCount = 0;
		if( !LoadDirectory( Root, 0 ) )
		{
			Error = "has a damaged directory";
			return false;
		}
		return true;
	}

	bool List( const std::string& Dir, std::vector<FSourceEntry>& Entries )
	{
		const FNode* Node = Find( Dir );
		if( !Node || !Node->Directory )
			return false;
		Entries.clear();
		for( const FNode& Child : Node->Children )
			Entries.push_back( FSourceEntry{ Child.Name, Child.Directory, Child.Size } );
		return true;
	}

	std::unique_ptr<FSourceFile> Open( const std::string& FilePath )
	{
		const FNode* Node = Find( FilePath );
		if( !Node || Node->Directory )
			return NULL;
		return std::make_unique<FIsoFile>( *this, *Node );
	}

	std::string Describe() const
	{
		return Utf8FromPath( Path ) + (UsesJoliet ? " (ISO 9660 image, Joliet names)" : " (ISO 9660 image)");
	}

	size_t ReadAt( uint64_t Offset, void* Dest, size_t Count )
	{
		std::lock_guard<std::mutex> Lock( Mutex );
		Stream.clear();
		Stream.seekg( (std::streamoff)Offset );
		Stream.read( (char*)Dest, (std::streamsize)Count );
		return (size_t)Stream.gcount();
	}

private:
	static uint32_t Read32( const uint8_t* P ) { return P[0] | (P[1]<<8) | (P[2]<<16) | ((uint32_t)P[3]<<24); }

	//
	// A record's name: UCS-2 (big-endian) to UTF-8 for Joliet, as it is
	// otherwise; without the version, and without the dot a primary name
	// with no extension ends in.
	//
	std::string RecordName( const uint8_t* Name, size_t Length ) const
	{
		std::string Result;
		if( UsesJoliet )
		{
			for( size_t i=0; i+1<Length; i+=2 )
			{
				unsigned C = (Name[i]<<8) | Name[i+1];
				if( C<0x80 )
					Result += (char)C;
				else if( C<0x800 )
				{
					Result += (char)(0xC0 | (C>>6));
					Result += (char)(0x80 | (C & 0x3F));
				}
				else
				{
					Result += (char)(0xE0 | (C>>12));
					Result += (char)(0x80 | ((C>>6) & 0x3F));
					Result += (char)(0x80 | (C & 0x3F));
				}
			}
		}
		else Result.assign( (const char*)Name, Length );
		size_t Semicolon = Result.find( ';' );
		if( Semicolon!=std::string::npos )
			Result.resize( Semicolon );
		if( !UsesJoliet && !Result.empty() && Result.back()=='.' )
			Result.pop_back();
		return Result;
	}

	bool LoadDirectory( FNode& Dir, int Depth )
	{
		// A real disc nests a few levels and has a few thousand files; more
		// means a damaged or looping directory.
		if( Depth>32 || Dir.Size>16*1024*1024 )
			return false;
		std::vector<uint8_t> Data( (size_t)Dir.Size );
		if( ReadAt( (uint64_t)Dir.Extents[0].Sector*SECTOR, Data.data(), Data.size() )!=Data.size() )
			return false;
		size_t P = 0;
		bool ContinuesLast = false;
		while( P<Data.size() )
		{
			size_t Length = Data[P];
			if( Length==0 )
			{
				// The rest of the sector is empty.
				P = (P/SECTOR + 1) * SECTOR;
				continue;
			}
			if( Length<34 || P+Length>Data.size() || 33+(size_t)Data[P+32]>Length )
				return false;
			const uint8_t* Record = &Data[P];
			P += Length;
			size_t NameLength = Record[32];
			if( NameLength==1 && (Record[33]==0 || Record[33]==1) )
				continue;
			if( ++NodeCount>100000 )
				return false;
			FExtent Extent{ Read32(Record+2), Read32(Record+10) };
			bool IsDirectory = (Record[25] & 2)!=0;
			std::string Name = RecordName( Record+33, NameLength );

			// The next extent of a file whose record said there would be one.
			if( !Dir.Children.empty() && Dir.Children.back().Name==Name && ContinuesLast )
			{
				Dir.Children.back().Extents.push_back( Extent );
				Dir.Children.back().Size += Extent.Size;
			}
			else
			{
				FNode Node;
				Node.Name = Name;
				Node.Directory = IsDirectory;
				Node.Size = Extent.Size;
				Node.Extents.push_back( Extent );
				Dir.Children.push_back( std::move(Node) );
			}
			ContinuesLast = (Record[25] & 0x80)!=0;
		}
		for( FNode& Child : Dir.Children )
			if( Child.Directory && !LoadDirectory( Child, Depth+1 ) )
				return false;
		return true;
	}

	const FNode* Find( const std::string& FilePath ) const
	{
		const FNode* Node = &Root;
		for( const std::string& Part : SplitPath( FilePath ) )
		{
			const FNode* Next = NULL;
			for( const FNode& Child : Node->Children )
				if( SameName( Child.Name, Part ) )
				{
					Next = &Child;
					break;
				}
			if( !Next )
				return NULL;
			Node = Next;
		}
		return Node;
	}

	fs::path Path;
	std::ifstream Stream;
	std::mutex Mutex;
	FNode Root;
	bool UsesJoliet = false;
	size_t NodeCount = 0;
};

/*-----------------------------------------------------------------------------
	A directory.
-----------------------------------------------------------------------------*/

class FDirectorySource : public FInstallSource
{
public:
	class FDiskFile : public FSourceFile
	{
	public:
		FDiskFile( const fs::path& Path, uint64_t InSize ) : Stream( Path, std::ios::binary ), FileSize( InSize ) {}
		uint64_t Size() const { return FileSize; }
		size_t Read( uint64_t Offset, void* Dest, size_t Count )
		{
			Stream.clear();
			Stream.seekg( (std::streamoff)Offset );
			Stream.read( (char*)Dest, (std::streamsize)Count );
			return (size_t)Stream.gcount();
		}
		bool IsOpen() const { return (bool)Stream; }
	private:
		std::ifstream Stream;
		uint64_t FileSize;
	};

	FDirectorySource( const fs::path& InRoot ) : Root( InRoot ) {}

	bool List( const std::string& Dir, std::vector<FSourceEntry>& Entries )
	{
		fs::path Path;
		std::error_code Code;
		if( !Resolve( Dir, Path ) || !fs::is_directory( Path, Code ) )
			return false;
		Entries.clear();
		for( const fs::directory_entry& Entry : fs::directory_iterator( Path, Code ) )
		{
			bool IsDirectory = Entry.is_directory( Code );
			Entries.push_back( FSourceEntry{ Utf8FromPath( Entry.path().filename() ), IsDirectory, IsDirectory ? 0 : (uint64_t)Entry.file_size( Code ) } );
		}
		return !Code;
	}

	std::unique_ptr<FSourceFile> Open( const std::string& FilePath )
	{
		fs::path Path;
		std::error_code Code;
		if( !Resolve( FilePath, Path ) || !fs::is_regular_file( Path, Code ) )
			return NULL;
		uint64_t Size = fs::file_size( Path, Code );
		if( Code )
			return NULL;
		auto File = std::make_unique<FDiskFile>( Path, Size );
		if( !File->IsOpen() )
			return NULL;
		return File;
	}

	std::string Describe() const
	{
		return Utf8FromPath( Root ) + " (directory)";
	}

private:
	//
	// The real path of a path of the source, its parts matched regardless
	// of case.
	//
	bool Resolve( const std::string& FilePath, fs::path& Out ) const
	{
		Out = Root;
		std::error_code Code;
		for( const std::string& Part : SplitPath( FilePath ) )
		{
			fs::path Exact = Out / PathFromUtf8( Part );
			if( fs::exists( Exact, Code ) )
			{
				Out = Exact;
				continue;
			}
			bool Found = false;
			for( const fs::directory_entry& Entry : fs::directory_iterator( Out, Code ) )
				if( SameName( Utf8FromPath( Entry.path().filename() ), Part ) )
				{
					Out = Entry.path();
					Found = true;
					break;
				}
			if( !Found )
				return false;
		}
		return true;
	}

	fs::path Root;
};

/*-----------------------------------------------------------------------------
	Making a source.
-----------------------------------------------------------------------------*/

std::unique_ptr<FInstallSource> FInstallSource::Create( const fs::path& Path, std::string& Error )
{
	std::error_code Code;
	if( fs::is_directory( Path, Code ) )
		return std::make_unique<FDirectorySource>( Path );
	if( !fs::is_regular_file( Path, Code ) )
	{
		Error = Utf8FromPath( Path ) + " is not there";
		return NULL;
	}
	auto Image = std::make_unique<FIsoImage>( Path );
	std::string Why;
	if( !Image->Load( Why ) )
	{
		Error = Utf8FromPath( Path ) + " " + Why;
		return NULL;
	}
	return Image;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/

#pragma pack(pop)
