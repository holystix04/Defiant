/*=============================================================================
	Install.cpp: installing the game's data from the retail disc (Install.h,
	PLAN.md §7).

	A manifest (config/disc-*.sha1, built into the executable) lists every
	file the installer writes from one pressing of the disc, with its SHA-1.
	It decides what is taken: a file of the disc that it doesn't list (a
	Windows binary, the installer's own files) is left on the disc. Maps/,
	Textures/ and Sounds/ are plain files on the disc; the rest comes out of
	its cabinets (Cabinet.h). Each file is written beside its place, hashed
	as it goes, and put in its place only if its hash is the manifest's. The
	mark that says the data is installed, System/Installed.sha1, is written
	last, and names the manifest.

	There is a manifest per pressing (M90): the European disc v1.0 and the
	US one, which differ in a few files. The install starts with every
	pressing whose files are all on the disc, and each file it writes keeps
	those whose hash it has; a file that none of them has stops it. So the
	files installed all come from one pressing, which the mark names.

	A few files the game can do without, the intro movie, are optional: a
	disc without them, or with other files by their names, installs the
	rest (M89).

	The engine hasn't started yet, so this uses the standard library and
	SDL, not the engine's containers or log.
=============================================================================*/

// The installer shares no layouts with the engine: the default packing,
// not the engine's /Zp4.
#pragma pack(push, 8)

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <stdio.h>
#include <string.h>
#include <string>
#include <thread>
#include <vector>
#include <SDL3/SDL.h>
#include "Cabinet.h"
#include "Hash.h"
#include "Install.h"
#include "Source.h"

namespace fs = std::filesystem;

// The manifests, from config/disc-v1.0.sha1 and config/disc-v1.0-us.sha1
// (cmake/embed_lines.cmake): each one's name, and its lines,
// "<sha1>  <path>", up to a NULL.
extern const char* const GInstallManifestName;
extern const char* const GInstallManifest[];
extern const char* const GInstallManifestUsName;
extern const char* const GInstallManifestUs[];

struct FManifest
{
	const char* Name;
	const char* const* Lines;
};

//
// The pressings the installer knows, in the order a disc is tried against
// them; the first is the disc the decompilation was built against.
//
static std::vector<FManifest> Manifests()
{
	return { { GInstallManifestName, GInstallManifest }, { GInstallManifestUsName, GInstallManifestUs } };
}

static const char* const Title = "Star Trek: Deep Space Nine - The Fallen";

//
// Files of the manifest the game runs without, in lower case. The intro
// movie is one: the launcher plays it only if it is there. A disc that lacks
// one of these, or has another file by its name, installs without it.
//
static const char* const OptionalFiles[] = { "movies/intro.avi" };

static bool IsOptional( const std::string& LowerPath )
{
	for( const char* Optional : OptionalFiles )
		if( LowerPath==Optional )
			return true;
	return false;
}

/*-----------------------------------------------------------------------------
	Paths and messages.
-----------------------------------------------------------------------------*/

static fs::path PathFromUtf8( const std::string& S )
{
	return fs::path( std::u8string( (const char8_t*)S.data(), S.size() ) );
}

static std::string Utf8FromPath( const fs::path& P )
{
	std::u8string S = P.u8string();
	return std::string( (const char*)S.data(), S.size() );
}

static std::string Lower( std::string S )
{
	for( char& C : S )
		if( C>='A' && C<='Z' )
			C += 'a'-'A';
	return S;
}

//
// The install's log, System/Install.log, and standard output.
//
static FILE* LogFile = NULL;

static void Log( const std::string& Line )
{
	printf( "Install: %s\n", Line.c_str() );
	fflush( stdout );
	if( LogFile )
	{
		fprintf( LogFile, "%s\n", Line.c_str() );
		fflush( LogFile );
	}
}

static void Tell( SDL_MessageBoxFlags Flags, const std::string& Text )
{
	Log( Text );
	SDL_ShowSimpleMessageBox( Flags, Title, Text.c_str(), NULL );
}

//
// Where a path of the install goes under Root. Its directories are the
// ones already there whose names match regardless of case ("system" is the
// System that holds the executable), else made as the manifest spells
// them; so is the file.
//
static fs::path PlaceOf( const fs::path& Root, const std::string& Path )
{
	fs::path Result = Root;
	std::error_code Code;
	size_t Start = 0;
	while( Start<Path.size() )
	{
		size_t Slash = Path.find( '/', Start );
		std::string Part = Path.substr( Start, Slash==std::string::npos ? std::string::npos : Slash-Start );
		Start = Slash==std::string::npos ? Path.size() : Slash+1;
		// The entry's own spelling, even where the file system would take
		// any (Windows'), so that the mark names files as they are.
		fs::path Next = Result / PathFromUtf8( Part );
		if( fs::is_directory( Result, Code ) )
			for( const fs::directory_entry& Entry : fs::directory_iterator( Result, Code ) )
				if( SameName( Utf8FromPath( Entry.path().filename() ), Part ) )
				{
					Next = Entry.path();
					break;
				}
		Result = Next;
	}
	return Result;
}

/*-----------------------------------------------------------------------------
	The mark.
-----------------------------------------------------------------------------*/

//
// Whether the mark is there and names one of this executable's manifests.
//
static bool IsInstalled( const fs::path& Mark )
{
	std::ifstream File( Mark );
	std::string First;
	if( !std::getline( File, First ) )
		return false;
	while( !First.empty() && (First.back()=='\r' || First.back()==' ') )
		First.pop_back();
	for( const FManifest& Manifest : Manifests() )
		if( First==Manifest.Name )
			return true;
	return false;
}

//
// The mark: the name of the disc's manifest, then the files the install wrote, where
// it wrote them, and their hashes, which a player can check again with
// "sha1sum -c" from the game's folder.
//
static bool WriteMark( const fs::path& Mark, const std::string& Name, const std::vector<std::string>& Lines )
{
	std::ofstream File( Mark, std::ios::binary | std::ios::trunc );
	File << Name << "\n";
	for( const std::string& Line : Lines )
		File << Line << "\n";
	return (bool)File;
}

/*-----------------------------------------------------------------------------
	Installing.
-----------------------------------------------------------------------------*/

//
// A file to install: where it is on the disc, where it goes, and the hash
// each manifest gives it.
//
struct FInstallItem
{
	std::string Path;		// As the first manifest that lists it spells it.
	std::vector<std::string> Sha1;	// By manifest; empty where one doesn't list it.
	uint64_t Size;
	const FCabinet::FFile* CabinetFile;	// NULL for a plain file of the source.
	bool Optional;
};

//
// What the installer's thread does, and what the window shows of it.
//
struct FInstall
{
	FInstallSource* Source;
	fs::path Root;
	std::vector<FManifest> Known = Manifests();
	std::vector<bool> Possible;	// By manifest: whether the disc may still be that pressing.
	std::string Pressing;		// The manifest the files installed are from, once done.

	std::atomic<uint64_t> Done{ 0 }, Total{ 0 };
	std::atomic<bool> Finished{ false }, Cancel{ false };
	std::mutex Mutex;
	char Current[256] = "";	// The file being installed.
	bool Succeeded = false;
	std::string Error;
	std::vector<std::string> Written;	// "<sha1>  <path>" of each file written, as placed.

	// The window's thread reads the file's name into a buffer of its own:
	// the engine's allocator, which C++'s new and delete go to, takes one
	// thread at a time, and the installer's thread has it.
	void SetCurrent( const std::string& Path )
	{
		std::lock_guard<std::mutex> Lock( Mutex );
		snprintf( Current, sizeof(Current), "%s", Path.c_str() );
	}
	void GetCurrent( char* Out, size_t Size )
	{
		std::lock_guard<std::mutex> Lock( Mutex );
		snprintf( Out, Size, "%s", Current );
	}

	void Run()
	{
		Succeeded = Install();
		if( !Succeeded && Error.empty() )
			Error = "The installation was stopped.";
		Finished = true;
	}

	//
	// Writes one file through Fill, which gives its bytes to the function
	// it is passed, and checks it.
	//
	template<typename FFill> bool WriteFile( const FInstallItem& Item, FFill Fill )
	{
		SetCurrent( Item.Path );
		fs::path Place = PlaceOf( Root, Item.Path );
		fs::path Part  = Place;
		Part += ".part";
		std::error_code Code;
		fs::create_directories( Place.parent_path(), Code );
		std::ofstream Out( Part, std::ios::binary | std::ios::trunc );
		if( !Out )
		{
			Error = "Can't write " + Utf8FromPath( Part ) + ".";
			return false;
		}
		FSha1 Hash;
		bool Filled = Fill( [&]( const void* Data, size_t Size ) -> bool
		{
			if( Cancel )
				return false;
			Out.write( (const char*)Data, (std::streamsize)Size );
			Hash.Update( Data, Size );
			Done += Size;
			return (bool)Out;
		});
		Out.close();
		if( !Filled || !Out )
		{
			fs::remove( Part, Code );
			if( Error.empty() && !Cancel )
				Error = "Can't read " + Item.Path + " from " + Source->Describe() + ": the disc or its image is damaged.";
			return false;
		}
		// The pressings it may still be from that have this file.
		std::string Digest = Hash.HexDigest();
		std::vector<bool> Still( Known.size() );
		bool Any = false;
		for( size_t i=0; i<Known.size(); i++ )
			Any |= Still[i] = Possible[i] && Item.Sha1[i]==Digest;
		if( !Any )
		{
			fs::remove( Part, Code );
			std::string Names, Expected;
			for( size_t i=0; i<Known.size(); i++ )
				if( Possible[i] && Item.Sha1[i].size() )
				{
					Names += (Names.size() ? " or " : "") + std::string(Known[i].Name);
					if( Expected.find( Item.Sha1[i] )==std::string::npos )
						Expected += (Expected.size() ? " or " : "") + Item.Sha1[i];
				}
			Error = Item.Path + " on " + Source->Describe() + " is not the file of retail disc " + Names
				+ " (its SHA-1 is " + Digest + ", not " + Expected + "). The image may be damaged, or of another version of the disc, which isn't supported yet.";
			return false;
		}
		if( Still!=Possible )
		{
			std::string Names;
			for( size_t i=0; i<Known.size(); i++ )
				if( Still[i] )
					Names += (Names.size() ? " or " : "") + std::string(Known[i].Name);
			Log( Item.Path + " is the file of " + Names );
			Possible = Still;
		}
		fs::rename( Part, Place, Code );
		if( Code )
		{
			fs::remove( Part, Code );
			Error = "Can't write " + Utf8FromPath( Place ) + ".";
			return false;
		}
		std::u8string Relative = Place.lexically_relative( Root ).generic_u8string();
		Written.push_back( Digest + "  " + std::string( (const char*)Relative.data(), Relative.size() ) );
		return true;
	}

	bool Install()
	{
		// Every manifest's paths regardless of case, with each one's hash.
		const size_t Count = Known.size();
		std::map<std::string, std::pair<std::string,std::vector<std::string>>> Manifest;
		for( size_t i=0; i<Count; i++ )
			for( const char* const* Line=Known[i].Lines; *Line; Line++ )
			{
				std::string Text( *Line );
				size_t Space = Text.find( "  " );
				if( Space==std::string::npos )
					continue;
				std::string Path = Text.substr( Space+2 );
				auto& Entry = Manifest[Lower(Path)];
				if( Entry.first.empty() )
					Entry = std::make_pair( Path, std::vector<std::string>( Count ) );
				Entry.second[i] = Text.substr( 0, Space );
			}

		// The plain files, then the cabinets' for the rest.
		std::vector<FInstallItem> Items;
		std::map<std::string, bool> Found;
		for( const auto& Entry : Manifest )
		{
			std::unique_ptr<FSourceFile> File = Source->Open( Entry.second.first );
			if( File )
			{
				Items.push_back( FInstallItem{ Entry.second.first, Entry.second.second, File->Size(), NULL, IsOptional( Entry.first ) } );
				Found[Entry.first] = true;
			}
		}
		FCabinet Cabinet;
		if( Found.size()<Manifest.size() )
		{
			if( !Cabinet.Open( *Source, "data1.hdr", Error ) )
			{
				Error = Source->Describe() + ": " + Error + ". Is it the game's disc?";
				return false;
			}
			Log( "The cabinets hold " + std::to_string(Cabinet.Files().size()) + " files" );
			std::map<const FCabinet::FFile*, bool> Taken;
			for( const FCabinet::FFile& File : Cabinet.Files() )
			{
				auto Entry = Manifest.find( Lower(File.Path) );
				if( Entry!=Manifest.end() && !Found[Entry->first] )
				{
					Items.push_back( FInstallItem{ Entry->second.first, Entry->second.second, File.Size, &File, IsOptional( Entry->first ) } );
					Found[Entry->first] = true;
					Taken[&File] = true;
				}
			}

			// A file whose path isn't on this disc may be in another of its
			// groups or directories: it is taken if it is the only file of
			// the cabinets with its name that nothing else took. Its hash
			// still decides whether it is installed.
			for( const auto& Entry : Manifest )
			{
				if( Found[Entry.first] )
					continue;
				std::string Name = Entry.first.substr( Entry.first.rfind( '/' )+1 );
				const FCabinet::FFile* Match = NULL;
				int Matches = 0;
				for( const FCabinet::FFile& File : Cabinet.Files() )
					if( !Taken[&File] && Lower( File.Path.substr( File.Path.rfind( '/' )+1 ) )==Name )
					{
						Match = &File;
						Matches++;
					}
				if( Matches==1 )
				{
					Log( "No " + Entry.second.first + " in the cabinets; taking " + Match->Path + " for it" );
					Items.push_back( FInstallItem{ Entry.second.first, Entry.second.second, Match->Size, Match, IsOptional( Entry.first ) } );
					Found[Entry.first] = true;
					Taken[Match] = true;
				}
			}
		}

		// What isn't there. The game does without an optional file. The
		// disc may be any pressing that has the rest of its files; if
		// there is none, the one it comes closest to names what's missing,
		// in the log with what the cabinets hold, so that a report says
		// how this disc differs.
		for( const auto& Entry : Manifest )
			if( !Found[Entry.first] && IsOptional( Entry.first ) )
				Log( Source->Describe() + " has no " + Entry.second.first + "; the game will start without it" );
		std::vector<std::vector<std::string>> Missing( Count );
		size_t Closest = 0;
		Possible.assign( Count, false );
		for( size_t i=0; i<Count; i++ )
		{
			for( const auto& Entry : Manifest )
				if( Entry.second.second[i].size() && !Found[Entry.first] && !IsOptional( Entry.first ) )
					Missing[i].push_back( Entry.second.first );
			Possible[i] = Missing[i].empty();
			if( Missing[i].size()<Missing[Closest].size() )
				Closest = i;
		}
		if( Missing[Closest].size() )
		{
			for( const FCabinet::FFile& File : Cabinet.Files() )
				Log( "  In the cabinets: " + File.Path + " (" + std::to_string(File.Size) + " bytes)" );
			for( const std::string& Path : Missing[Closest] )
				Log( "Missing: " + Path );
			Error = Source->Describe() + " has no ";
			const size_t Shown = 5;
			for( size_t i=0; i<Missing[Closest].size() && i<Shown; i++ )
				Error += (i ? ", " : "") + Missing[Closest][i];
			if( Missing[Closest].size()>Shown )
				Error += " or " + std::to_string(Missing[Closest].size()-Shown) + " other files (System/Install.log lists them all)";
			Error += ". Is it the game's disc, version " + std::string(Known[Closest].Name) + "?";
			return false;
		}

		// Only the files of a pressing it may be, and the optional ones
		// last, so that the files the game needs decide the pressing.
		Items.erase( std::remove_if( Items.begin(), Items.end(), [&]( const FInstallItem& Item )
		{
			for( size_t i=0; i<Count; i++ )
				if( Possible[i] && Item.Sha1[i].size() )
					return false;
			return true;
		}), Items.end() );
		std::stable_partition( Items.begin(), Items.end(), []( const FInstallItem& Item ) { return !Item.Optional; } );
		uint64_t Bytes = 0;
		for( const FInstallItem& Item : Items )
			Bytes += Item.Size;
		Total = Bytes;
		Log( "Installing " + std::to_string(Items.size()) + " files (" + std::to_string(Bytes>>20) + " MB) from " + Source->Describe() );

		// Each file.
		for( const FInstallItem& Item : Items )
		{
			if( Cancel )
				return false;
			bool Ok;
			if( Item.CabinetFile )
			{
				Ok = WriteFile( Item, [&]( const FCabinet::FSink& Sink ) -> bool
				{
					return Cabinet.Extract( *Item.CabinetFile, Sink );
				});
			}
			else
			{
				Ok = WriteFile( Item, [&]( const FCabinet::FSink& Sink ) -> bool
				{
					std::unique_ptr<FSourceFile> File = Source->Open( Item.Path );
					std::vector<uint8_t> Buffer( 1<<20 );
					uint64_t Offset = 0;
					while( File && Offset<File->Size() )
					{
						size_t Got = File->Read( Offset, Buffer.data(), Buffer.size() );
						if( !Got || !Sink( Buffer.data(), Got ) )
							return false;
						Offset += Got;
					}
					return File!=NULL;
				});
			}
			if( !Ok && Item.Optional && !Cancel )
			{
				// Another file by its name, or one that can't be read: the
				// game does without it.
				Log( "Skipped " + Item.Path + ": " + Error );
				Error.clear();
				continue;
			}
			if( !Ok )
				return false;
		}
		for( size_t i=0; i<Count && Pressing.empty(); i++ )
			if( Possible[i] )
				Pressing = Known[i].Name;
		Log( "Installed and checked " + std::to_string(Written.size()) + " files of retail disc " + Pressing );
		return true;
	}
};

/*-----------------------------------------------------------------------------
	The window.
-----------------------------------------------------------------------------*/

//
// Runs the install on a thread of its own and shows how far it has got,
// until it ends. Closing the window stops it. Nothing here may use new or
// delete while the installer's thread runs (FInstall::SetCurrent).
//
static void RunWithWindow( FInstall& Install )
{
	SDL_Window* Window = NULL;
	SDL_Renderer* Renderer = NULL;
	if( SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		Window = SDL_CreateWindow( "Installing The Fallen", 560, 120, 0 );
		if( Window )
		{
			// In the middle of the screen: the system's own choice can be
			// off it.
			SDL_SetWindowPosition( Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED );
			Renderer = SDL_CreateRenderer( Window, "vulkan" );
			if( !Renderer )
				Renderer = SDL_CreateRenderer( Window, NULL );
		}
		if( Renderer )
			SDL_SetRenderVSync( Renderer, 1 );
		else
			Log( std::string("No progress window: ") + SDL_GetError() );
	}

	// The window is up before the work starts, short as it may be.
	const Uint64 Start = SDL_GetTicks();
	std::thread Worker( [&Install]() { Install.Run(); } );
	for( bool First=true; First || !Install.Finished; First=false )
	{
		SDL_Event Event;
		while( SDL_PollEvent( &Event ) )
			if( Event.type==SDL_EVENT_QUIT || Event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED )
				Install.Cancel = true;
		if( Renderer )
		{
			uint64_t Done = Install.Done, Total = Install.Total;
			float Fraction = Total ? (float)((double)Done/Total) : 0.f;
			char Line[256];
			SDL_SetRenderDrawColor( Renderer, 16, 20, 32, 255 );
			SDL_RenderClear( Renderer );
			SDL_SetRenderDrawColor( Renderer, 230, 230, 230, 255 );
			SDL_RenderDebugText( Renderer, 20, 16, "Installing Star Trek: Deep Space Nine - The Fallen" );
			SDL_RenderDebugText( Renderer, 20, 32, "from your disc. This takes a minute or two." );
			char Current[256];
			Install.GetCurrent( Current, sizeof(Current) );
			snprintf( Line, sizeof(Line), "%-40.40s %4u of %u MB", Current, (unsigned)(Done>>20), (unsigned)(Total>>20) );
			SDL_RenderDebugText( Renderer, 20, 88, Line );
			SDL_FRect Bar = { 20, 56, 520, 20 };
			SDL_SetRenderDrawColor( Renderer, 60, 66, 84, 255 );
			SDL_RenderFillRect( Renderer, &Bar );
			Bar.w *= Fraction;
			SDL_SetRenderDrawColor( Renderer, 232, 170, 60, 255 );
			SDL_RenderFillRect( Renderer, &Bar );
			SDL_RenderPresent( Renderer );
		}
		SDL_Delay( 15 );
	}
	Worker.join();
	Log( "The install took " + std::to_string( (SDL_GetTicks()-Start)/1000.0 ) + " seconds" );
	if( Renderer )
		SDL_DestroyRenderer( Renderer );
	if( Window )
		SDL_DestroyWindow( Window );
	SDL_QuitSubSystem( SDL_INIT_VIDEO );
}

/*-----------------------------------------------------------------------------
	appInstallData.
-----------------------------------------------------------------------------*/

bool appInstallData( int argc, char** argv )
{
	// The game's folder holds System/, where the executable is.
	const char* Base = SDL_GetBasePath();
	if( !Base )
		return true;
	fs::path SystemDir = PathFromUtf8( Base );
	if( !SystemDir.has_filename() )
		SystemDir = SystemDir.parent_path();
	fs::path Root = SystemDir.parent_path();
	fs::path Mark = SystemDir / "Installed.sha1";

	// -install=<path> installs again from there; without it, an install
	// that is done stays as it is. (SDL gives main its arguments in UTF-8.)
	std::string Named;
	for( int i=1; i<argc; i++ )
		if( !SDL_strncasecmp( argv[i], "-install=", 9 ) )
			Named = argv[i] + 9;
	if( Named.empty() && IsInstalled( Mark ) )
		return true;

	std::error_code Code;
	LogFile = fopen( Utf8FromPath( SystemDir / "Install.log" ).c_str(), "w" );

	// The source: the one named, or else the folder's disc images.
	std::vector<fs::path> Candidates;
	if( !Named.empty() )
	{
		if( Named.size()>=2 && Named.front()=='"' && Named.back()=='"' )
			Named = Named.substr( 1, Named.size()-2 );
		Candidates.push_back( PathFromUtf8( Named ) );
	}
	else
	{
		for( const fs::directory_entry& Entry : fs::directory_iterator( Root, Code ) )
			if( Entry.is_regular_file( Code ) && SameName( Utf8FromPath( Entry.path().extension() ), ".iso" ) )
				Candidates.push_back( Entry.path() );
		std::sort( Candidates.begin(), Candidates.end() );
	}
	if( Candidates.empty() )
	{
		Tell( SDL_MESSAGEBOX_INFORMATION,
			"The game's data has to be installed from your retail CD-ROM first.\n\n"
			"Put an image of the disc (a .iso file) in " + Utf8FromPath( Root ) + " and start the game again, "
			"or start it with -install=<path>, the path of the image, of the disc's drive, or of a copy of its files." );
		if( LogFile )
			fclose( LogFile );
		return false;
	}
	std::unique_ptr<FInstallSource> Source;
	std::string Errors;
	for( const fs::path& Candidate : Candidates )
	{
		std::string Error;
		Source = FInstallSource::Create( Candidate, Error );
		if( Source )
			break;
		Errors += Error + "\n";
	}
	if( !Source )
	{
		Tell( SDL_MESSAGEBOX_ERROR, "The game's data can't be installed:\n\n" + Errors );
		if( LogFile )
			fclose( LogFile );
		return false;
	}

	// The install. The mark goes first, so that a stopped install isn't
	// taken for a finished one, and comes back last.
	fs::remove( Mark, Code );
	FInstall Install;
	Install.Source = Source.get();
	Install.Root   = Root;
	RunWithWindow( Install );
	bool Result = Install.Succeeded && WriteMark( Mark, Install.Pressing, Install.Written );
	if( !Result )
		Tell( SDL_MESSAGEBOX_ERROR, "The game's data could not be installed.\n\n" + (Install.Error.empty() ? "Can't write " + Utf8FromPath( Mark ) + "." : Install.Error) );
	if( LogFile )
		fclose( LogFile );
	LogFile = NULL;
	return Result;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/

#pragma pack(pop)
