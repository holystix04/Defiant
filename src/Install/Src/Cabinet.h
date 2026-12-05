/*=============================================================================
	Cabinet.h: the disc's InstallShield 6 cabinets (data1.hdr, data1.cab,
	data2.cab), read through libunshield (vendor/unshield) straight from an
	install source (Source.h): nothing is copied out of an image first.
=============================================================================*/

#ifndef _INC_INSTALL_CABINET
#define _INC_INSTALL_CABINET

#include <functional>
#include <stdint.h>
#include <string>
#include <vector>
#include "Source.h"

struct FCabinetIo;

class FCabinet
{
public:
	struct FFile
	{
		std::string Path;	// "system/Core.u": its file group, directory and name, as the cabinet has them.
		uint64_t Size;
		int Index;
	};

	// Takes some bytes of a file; returns false to stop.
	typedef std::function<bool( const void* Data, size_t Size )> FSink;

	FCabinet();
	~FCabinet();

	// Opens the cabinets whose header is at HeaderPath in Source. Returns
	// false, with Error saying why, if it can't.
	bool Open( FInstallSource& Source, const std::string& HeaderPath, std::string& Error );

	// The files the cabinets hold.
	const std::vector<FFile>& Files() const { return AllFiles; }

	// Unpacks a file, giving its bytes to Sink in order. Returns false if
	// the cabinet is damaged (its own MD5 doesn't match, say) or Sink
	// stopped it.
	bool Extract( const FFile& File, const FSink& Sink );

private:
	struct _Unshield* Handle;	// libunshield's.
	FCabinetIo* Io;
	std::vector<FFile> AllFiles;
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
