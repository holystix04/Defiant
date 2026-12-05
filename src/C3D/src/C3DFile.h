/*=============================================================================
	C3DFile.h: the C3D library's binary file, a thin layer over stdio.
=============================================================================*/

#ifndef _INC_C3DFILE
#define _INC_C3DFILE

#include <stdio.h>
#include "C3DString.h"

// Open's modes.
enum
{
	C3DFILE_Read	= 0,
	C3DFILE_Write	= 1,
};

// Status after a read past the end.
#define C3DFILE_EOF -2

// sizeof 20. Read, Write and Seek report failures through C3DError, naming
// the file; a read past the end only sets Status.
class C3DFILE
{
public:
	FILE* Handle;
	C3DSTRING Name;
	int Mode;
	int Status;

	C3DFILE();
	C3DFILE( char* FileName, int InMode );
	~C3DFILE();
	void Reset();
	int Open( char* FileName, int InMode, int Fatal );
	void Close();
	void Read( void* Dest, int Size );
	void Write( void* Src, int Size );
	void Seek( int Offset, int Origin );
	void ReadLine( C3DSTRING& Line );
	char* ReadString();
	void WriteString( char* S );
	void SkipInt( int Unused );
	int Tell();
	int Size();
};

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DFILE& File );

#endif
