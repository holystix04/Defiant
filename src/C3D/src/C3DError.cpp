/*=============================================================================
	C3DError.cpp: error reporting and logging.
=============================================================================*/

#include "C3DPrivate.h"
#include <stdio.h>
#include <stdarg.h>
#include <typeinfo>
#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DError.h"

void C3DError( const char* File, int Line, const char* Msg )
{
	GError->Logf( appFromAnsi(*C3DSTRING((char*)"ERROR: %s", Msg)) );
}

// Formats at most 1023 characters.
void C3DLogf( const char* Fmt, ... )
{
	char Buffer[1024];
	va_list Args;
	va_start( Args, Fmt );
	vsprintf( Buffer, Fmt, Args );
	GLog->Logf( appFromAnsi(Buffer) );
}

void C3DLog( C3DSTRING& S )
{
	C3DLogf( "%s", S.Data );
}

void C3DLog( C3DVECT3& V )
{
	C3DLogf( "%f %f %f", V.x, V.y, V.z );
}

// A matrix's four rows (three axes and the origin), one line each.
void C3DLog( C3DTRMATRIX& M )
{
	C3DVECT3* Rows = (C3DVECT3*)&M;
	C3DLog( Rows[0] );
	C3DLog( Rows[1] );
	C3DLog( Rows[2] );
	C3DLog( Rows[3] );
}
