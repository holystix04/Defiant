/*=============================================================================
	Source.h: where the installer reads the retail disc's files from: an
	ISO 9660 image (with Joliet's long names, when it has them) or a
	directory, a mounted disc or a copy of one (PLAN.md M28, M29). Both look
	the same to the installer.

	Paths use '/', start from the disc's root ("Maps/Entry.dsm", "data1.hdr")
	and are looked up regardless of case. Names are UTF-8.

	The installer runs before the engine has started, so this uses the
	standard library, not the engine's containers.
=============================================================================*/

#ifndef _INC_INSTALL_SOURCE
#define _INC_INSTALL_SOURCE

#include <filesystem>
#include <memory>
#include <stdint.h>
#include <string>
#include <vector>

//
// A file of the source, read at any offset.
//
class FSourceFile
{
public:
	virtual ~FSourceFile() {}
	virtual uint64_t Size() const = 0;

	// Reads up to Count bytes at Offset; returns how many it read, fewer at
	// the end of the file or on an error.
	virtual size_t Read( uint64_t Offset, void* Dest, size_t Count ) = 0;
};

//
// A directory entry: its name as the source spells it.
//
struct FSourceEntry
{
	std::string Name;
	bool Directory;
	uint64_t Size;
};

class FInstallSource
{
public:
	virtual ~FInstallSource() {}

	// The entries of a directory ("" for the root); false if there is none.
	virtual bool List( const std::string& Dir, std::vector<FSourceEntry>& Entries ) = 0;

	// A file, or NULL if there is none.
	virtual std::unique_ptr<FSourceFile> Open( const std::string& Path ) = 0;

	// What the source is, for messages.
	virtual std::string Describe() const = 0;

	// A source for an ISO image or a directory. NULL, with Error saying
	// why, if it is neither or can't be read.
	static std::unique_ptr<FInstallSource> Create( const std::filesystem::path& Path, std::string& Error );
};

//
// Whether two names are the same, regardless of ASCII case.
//
bool SameName( const std::string& A, const std::string& B );

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
