/*=============================================================================
	C3DString.cpp: the C3D library's string, and its memory accounting.
=============================================================================*/

#include "C3DPrivate.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <typeinfo>
#include "C3DString.h"
#include "C3DFile.h"

#define C3DTOUPPER(c) ((c)>='a' && (c)<='z' ? (c)-('a'-'A') : (c))
#define C3DTOLOWER(c) ((c)>='A' && (c)<='Z' ? (c)+('a'-'A') : (c))

// What an empty string's text is set to.
static char NullChar;

/*-----------------------------------------------------------------------------
	Construction.
-----------------------------------------------------------------------------*/

C3DSTRING::C3DSTRING()
:	Pos( 0 )
{
	Data = new char[1];
	Data[0] = NullChar;
}

C3DSTRING::C3DSTRING( const char* S )
:	Pos( 0 )
{
	int Length;
	if( S && (Length = (int)strlen(S)) > 0 )
	{
		Data = new char[Length+1];
		strcpy( Data, S );
	}
	else
	{
		Data = new char[1];
		Data[0] = NullChar;
	}
}

C3DSTRING::C3DSTRING( const C3DSTRING& S )
:	Pos( 0 )
{
	int Length = (int)strlen( S.Data );
	Data = new char[Length+1];
	if( Length )
		strcpy( Data, S.Data );
	else
		Data[0] = NullChar;
}

// Formats the text printf style (at most 1023 characters). A plain char
// array or literal picks this constructor too, so it's the usual one.
C3DSTRING::C3DSTRING( char* Fmt, ... )
:	Pos( 0 )
{
	char Buffer[1024];
	va_list Args;
	va_start( Args, Fmt );
	vsprintf( Buffer, Fmt, Args );
	int Length = (int)strlen( Buffer );
	Data = new char[Length+1];
	if( Length )
		strcpy( Data, Buffer );
	else
		Data[0] = NullChar;
}

/*-----------------------------------------------------------------------------
	Assignment and concatenation.
-----------------------------------------------------------------------------*/

char& C3DSTRING::operator[]( int i )
{
	return Data[i];
}

C3DSTRING& C3DSTRING::operator=( const C3DSTRING& S )
{
	char* NewData = new char[strlen(S.Data)+1];
	if( NewData )
	{
		strcpy( NewData, S.Data );
		delete[] Data;
		Data = NewData;
		Pos = 0;
	}
	return *this;
}

C3DSTRING& C3DSTRING::operator=( const char* S )
{
	if( S )
	{
		char* NewData = new char[strlen(S)+1];
		if( NewData )
		{
			strcpy( NewData, S );
			delete[] Data;
			Data = NewData;
			Pos = 0;
		}
	}
	return *this;
}

C3DSTRING& C3DSTRING::operator+=( const C3DSTRING& S )
{
	char* NewData = new char[strlen(S.Data)+strlen(Data)+1];
	if( !NewData )
		return *this;
	strcpy( NewData, Data );
	strcat( NewData, S.Data );
	delete[] Data;
	Data = NewData;
	return *this;
}

// Appends the one character C points at.
C3DSTRING& C3DSTRING::AddChar( const char* C )
{
	int Length = Len();
	char* NewData = new char[Length+2];
	if( !NewData )
		return *this;
	strcpy( NewData, Data );
	NewData[Length] = *C;
	NewData[Length+1] = 0;
	delete[] Data;
	Data = NewData;
	return *this;
}

C3DSTRING C3DSTRING::operator+( const C3DSTRING& S ) const
{
	C3DSTRING Result( *this );
	Result += S;
	return Result;
}

/*-----------------------------------------------------------------------------
	Comparison.
-----------------------------------------------------------------------------*/

int C3DSTRING::operator==( const char* S ) const
{
	return strcmp( Data, S ) == 0;
}

int C3DSTRING::operator==( const C3DSTRING& S ) const
{
	return strcmp( Data, S.Data ) == 0;
}

int C3DSTRING::operator<( const C3DSTRING& S ) const
{
	return strcmp( Data, S.Data ) < 0;
}

int C3DSTRING::operator<=( const C3DSTRING& S ) const
{
	return strcmp( Data, S.Data ) <= 0;
}

int C3DSTRING::operator>( const C3DSTRING& S ) const
{
	return strcmp( Data, S.Data ) > 0;
}

int C3DSTRING::operator>=( const C3DSTRING& S ) const
{
	return strcmp( Data, S.Data ) >= 0;
}

int C3DSTRING::EqualsNoCase( const C3DSTRING& S ) const
{
	int Length = Len();
	for( int i=0; i<Length; i++ )
	{
		if( (char)C3DTOLOWER(Data[i]) != (char)C3DTOLOWER(S.Data[i]) )
			return 0;
	}
	return Data[Length] == S.Data[Length];
}

/*-----------------------------------------------------------------------------
	Editing.
-----------------------------------------------------------------------------*/

void C3DSTRING::Empty()
{
	delete[] Data;
	Pos = 0;
	Data = new char[1];
	Data[0] = NullChar;
}

// Cuts the text to NewLen characters, or pads it with spaces to that length.
void C3DSTRING::SetLength( int NewLen )
{
	if( NewLen == (int)strlen(Data) )
		return;
	char* NewData = new char[NewLen+1];
	if( !NewData )
		return;
	if( NewLen > (int)strlen(Data) )
	{
		memset( NewData, ' ', NewLen );
		NewData[NewLen] = 0;
		for( int i=0; i<(int)strlen(Data); i++ )
			NewData[i] = Data[i];
	}
	else
	{
		for( int i=0; i<NewLen; i++ )
			NewData[i] = Data[i];
		NewData[NewLen] = 0;
	}
	delete[] Data;
	Data = NewData;
}

int C3DSTRING::Len() const
{
	return (int)strlen( Data );
}

C3DSTRING& C3DSTRING::Resize( int NewLen )
{
	SetLength( NewLen );
	return *this;
}

// Count characters from Start, padded with spaces past the end. Empty if
// Start is past the end.
C3DSTRING C3DSTRING::Mid( int Start, int Count ) const
{
	C3DSTRING Result;
	if( Start > (int)strlen(Data) - 1 )
		return Result;
	char* Buffer = new char[Count+1];
	if( !Buffer )
		return Result;
	for( int i=0; i<Count; i++ )
	{
		if( Start+i >= (int)strlen(Data) )
			Buffer[i] = ' ';
		else
			Buffer[i] = Data[Start+i];
	}
	Buffer[Count] = 0;
	delete[] Result.Data;
	Result.Data = Buffer;
	return Result;
}

int C3DSTRING::InStr( const C3DSTRING& Sub ) const
{
	C3DSTRING Str( *this );
	C3DSTRING Find( Sub );
	char* Found = strstr( Str.Data, Find.Data );
	if( Found )
		return Found - Str.Data;
	return -1;
}

int C3DSTRING::FindChar( char C ) const
{
	int Length = Len();
	for( int i=0; i<Length; i++ )
		if( C == Data[i] )
			return i;
	return -1;
}

int C3DSTRING::FindCharReverse( char C ) const
{
	for( int i=Len()-1; i>=0; i-- )
		if( C == Data[i] )
			return i;
	return -1;
}

void C3DSTRING::ToUpper()
{
	int Length = Len();
	for( int i=0; i<Length; i++ )
		Data[i] = C3DTOUPPER(Data[i]);
}

void C3DSTRING::ToLower()
{
	int Length = Len();
	for( int i=0; i<Length; i++ )
		Data[i] = C3DTOLOWER(Data[i]);
}

int C3DSTRING::Printf( const char* Fmt, ... )
{
	char Buffer[512];
	va_list Args;
	va_start( Args, Fmt );
	int Result = vsnprintf( Buffer, 512, Fmt, Args );
	va_end( Args );
	*this = Buffer;
	return Result>=512 ? -1 : Result;
}

/*-----------------------------------------------------------------------------
	Parsing from the cursor.
-----------------------------------------------------------------------------*/

void C3DSTRING::ResetPos()
{
	Pos = 0;
}

char C3DSTRING::CurChar() const
{
	return Data[Pos];
}

// Index of the next control character after the cursor, or -1.
int C3DSTRING::NextCntrl() const
{
	for( int i=Pos+1; i<(int)strlen(Data); i++ )
		if( iscntrl(Data[i]) )
			return i;
	return -1;
}

// Index of the next visible character after the cursor, or -1.
int C3DSTRING::NextGraph() const
{
	for( int i=Pos+1; i<(int)strlen(Data); i++ )
		if( isgraph(Data[i]) )
			return i;
	return -1;
}

// Index of the first non-space at or after the cursor; -1 at the end.
int C3DSTRING::SkipSpace() const
{
	int i = Pos;
	while( isspace(Data[i]) )
		i++;
	if( Data[i] == 0 )
		return -1;
	return i;
}

// Copies the next run of visible characters into Word and moves the cursor
// to its start. Returns the index just past it, or -1.
int C3DSTRING::GetWord( C3DSTRING& Word )
{
	Word = "";
	int i = SkipSpace();
	if( i == -1 )
		return -1;
	Pos = i;
	if( !isgraph(Data[i]) )
		return -1;
	int Start = Pos;
	int End = Pos;
	while( isgraph(Data[End]) && End < Len() )
		End++;
	Word = Mid( Start, End-Start );
	return End;
}

// Copies the printable run at the cursor (spaces included) into Out.
int C3DSTRING::GetPrintable( C3DSTRING& Out )
{
	Out = "";
	int Start = Pos;
	int End = Pos;
	while( isprint(Data[End]) && End < Len() )
		End++;
	Out = Mid( Start, End-Start );
	return End;
}

/*-----------------------------------------------------------------------------
	File names.
-----------------------------------------------------------------------------*/

// The text up to its first '.'.
C3DSTRING C3DSTRING::StripExtension() const
{
	int Dot = FindChar( '.' );
	if( Dot == -1 )
		return *this;
	return Mid( 0, Dot );
}

// Dir gets the drive and directory, Name the file name, Ext the extension
// with its dot.
void C3DSTRING::SplitPath( C3DSTRING& Dir, C3DSTRING& Name, C3DSTRING& Ext ) const
{
	// As Windows' _splitpath: the directory runs to the last separator,
	// either '\\' or '/', and the extension from the last dot after it.
	const char* Start = Data;
	const char* Slash = NULL;
	const char* Dot = NULL;
	for( const char* c=Start; *c; c++ )
	{
		if( *c=='\\' || *c=='/' )
			Slash = c, Dot = NULL;
		else if( *c=='.' )
			Dot = c;
	}
	int NameStart = Slash ? (int)(Slash+1-Start) : 0;
	int NameEnd = Dot ? (int)(Dot-Start) : (int)strlen(Start);
	Dir  = Mid( 0, NameStart );
	Name = Mid( NameStart, NameEnd-NameStart );
	Ext  = Mid( NameEnd, (int)strlen(Start)-NameEnd );
}

C3DSTRING C3DSTRING::SpacesToUnderscores() const
{
	C3DSTRING Result;
	Result = *this;
	int Length = Result.Len();
	for( int i=0; i<Length; i++ )
		if( Result.Data[i] == ' ' )
			Result.Data[i] = '_';
	return Result;
}

/*-----------------------------------------------------------------------------
	Files.
-----------------------------------------------------------------------------*/

void C3DSTRING::Load( C3DFILE& File )
{
	char* S = File.ReadString();
	*this = S;
	delete[] S;
}

void C3DSTRING::Save( C3DFILE& File ) const
{
	File.WriteString( Data );
}

// strcmp's result, ignoring case.
int C3DSTRING::CompareNoCase( const C3DSTRING& S ) const
{
	C3DSTRING A( *this );
	C3DSTRING B( S );
	A.ToLower();
	B.ToLower();
	return strcmp( A.Data, B.Data );
}

// A tagged length (16 bits) and the characters, without a terminator.
FArchive& operator<<( FArchive& Ar, C3DSTRING& S )
{
	Ar.TagStart( C3DSTRING(typeid(C3DSTRING).name()) );
	short Length = 0;
	if( Ar.IsLoading() )
	{
		Ar.Serialize( &Length, sizeof(Length) );
		S.SetLength( Length );
		Ar.Serialize( S.Data, Length );
	}
	else if( Ar.IsSaving() )
	{
		Length = S.Len();
		Ar.Serialize( &Length, sizeof(Length) );
		Ar.Serialize( S.Data, S.Len() );
	}
	Ar.TagEnd();
	return Ar;
}

/*-----------------------------------------------------------------------------
	Memory accounting.
-----------------------------------------------------------------------------*/

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSTRING& S )
{
	Mem.AddType( C3DSTRING(typeid(C3DSTRING).name()), sizeof(C3DSTRING) );
	Mem.AddType( C3DSTRING(typeid(void*).name()), sizeof(void*) );
	Mem.Total += sizeof(void*);
	if( S.Data )
		Mem.Total += S.Len() + 1;
	Mem.AddType( C3DSTRING(typeid(int).name()), sizeof(int) );
	Mem.Total += sizeof(int);
	return Mem;
}

/*-----------------------------------------------------------------------------
	Key/value lines.
-----------------------------------------------------------------------------*/

// Looks along Line for "Key = value" or "Key=value" and puts the rest of the
// line after the '=' into Value. Returns the index past the value, or -1.
// Line's cursor is left where it was.
// The loop has no condition of its own: running out of words returns from
// inside it. (With the test in the for statement the code is the same but
// the compiler hands out the scratch registers of the exits in another order.)
int C3DGetKeyValue( C3DSTRING& Line, const C3DSTRING& Key, C3DSTRING& Value )
{
	Value = "";
	C3DSTRING Word;
	int SavedPos = Line.Pos;
	int End;
	for( End=Line.GetWord(Word); ; End=Line.GetWord(Word) )
	{
		if( !Word.Len() )
		{
			Line.Pos = SavedPos;
			return -1;
		}
		int Start = Line.Pos;
		if( Word == Key )
		{
			Line.Pos = End;
			Line.Pos = Line.SkipSpace();
			if( Line.CurChar() == '=' )
			{
				int Next = Line.Pos + 1;
				Line.Pos = Next;
				goto Found;
			}
			Line.Pos = Start;
		}
		C3DSTRING Prefix( Word );
		Prefix.Resize( Key.Len() );
		if( Prefix == Key && Word[Key.Len()] == '=' )
		{
			Line.Pos = Line.NextGraph() + Key.Len();
			goto Found;
		}
		Line.Pos = End;
	}
Found:
	End = Line.GetPrintable( Value );
	Line.Pos = SavedPos;
	return End;
}

// How many words the value of Key holds.
int C3DCountKeyValues( C3DSTRING& Line, const C3DSTRING& Key )
{
	int Count = 0;
	C3DSTRING Value;
	C3DSTRING Word;
	C3DGetKeyValue( Line, Key, Value );
	if( Value == "" )
		return 0;
	while( 1 )
	{
		int End = Value.GetWord( Word );
		if( End == -1 )
			break;
		Value.Pos = End;
		Count++;
	}
	return Count;
}
