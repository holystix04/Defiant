/*=============================================================================
	C3DString.h: the C3D library's string, and its memory accounting.
=============================================================================*/

#ifndef _INC_C3DSTRING
#define _INC_C3DSTRING

#include <typeinfo>
#include "C3DSArray.h"

class C3DFILE;
class FArchive;

/*-----------------------------------------------------------------------------
	C3DSTRING.
-----------------------------------------------------------------------------*/

// sizeof 8. The text always has its own heap block (operator new, so
// GMalloc tagged "new"), even when empty. Pos is a read cursor for the
// parsing helpers (GetWord and friends); assigning a new text resets it.
class C3DSTRING
{
public:
	char* Data;
	int Pos;

	// Construction.
	C3DSTRING();
	C3DSTRING( const char* S );
	C3DSTRING( const C3DSTRING& S );
	C3DSTRING( char* Fmt, ... );
	~C3DSTRING()
	{
		delete[] Data;
	}
	char* operator*()
	{
		return Data;
	}

	// Assignment and concatenation.
	char& operator[]( int i );
	C3DSTRING& operator=( const C3DSTRING& S );
	C3DSTRING& operator=( const char* S );
	C3DSTRING& operator+=( const C3DSTRING& S );
	C3DSTRING& AddChar( const char* C );
	C3DSTRING operator+( const C3DSTRING& S ) const;

	// Comparison.
	int operator==( const char* S ) const;
	int operator==( const C3DSTRING& S ) const;
	int operator!=( const char* S ) const
	{
		return !(*this == S);
	}
	int operator!=( const C3DSTRING& S ) const
	{
		return !(*this == S);
	}
	int operator<( const C3DSTRING& S ) const;
	int operator<=( const C3DSTRING& S ) const;
	int operator>( const C3DSTRING& S ) const;
	int operator>=( const C3DSTRING& S ) const;
	int EqualsNoCase( const C3DSTRING& S ) const;

	// Editing.
	void Empty();
	void SetLength( int NewLen );
	int Len() const;
	C3DSTRING& Resize( int NewLen );
	C3DSTRING Mid( int Start, int Count ) const;
	int InStr( const C3DSTRING& Sub ) const;
	int FindChar( char C ) const;
	int FindCharReverse( char C ) const;
	void ToUpper();
	void ToLower();
	int Printf( const char* Fmt, ... );

	// Parsing from the cursor.
	void ResetPos();
	char CurChar() const;
	int NextCntrl() const;
	int NextGraph() const;
	int SkipSpace() const;
	int GetWord( C3DSTRING& Word );
	int GetPrintable( C3DSTRING& Out );

	// File names.
	C3DSTRING StripExtension() const;
	void SplitPath( C3DSTRING& Dir, C3DSTRING& Name, C3DSTRING& Ext ) const;
	C3DSTRING SpacesToUnderscores() const;

	// Files.
	void Load( C3DFILE& File );
	void Save( C3DFILE& File ) const;

	int CompareNoCase( const C3DSTRING& S ) const;
};

FArchive& operator<<( FArchive& Ar, C3DSTRING& S );

/*-----------------------------------------------------------------------------
	C3DMEMORY.
-----------------------------------------------------------------------------*/

// Memory accounting. Each class has an operator<< that records its own
// type with AddType (the name from typeid, the size from sizeof) and adds
// what its members hold to Total, recursing into members that are C3D
// classes. AddType keeps one entry per type name: how many were seen and
// their size.
class C3DMEMORY
{
public:
	int Total;
	int Unknown04;
	C3DSARRAY<C3DSTRING> TypeNames;
	C3DSARRAY<int> TypeCounts;
	C3DSARRAY<int> TypeSizes;

	C3DMEMORY()
	{
		Total = 0;
		Unknown04 = 0;
	}

	// Forgets everything counted.
	void Empty()
	{
		Total = 0;
		TypeNames.Empty();
		TypeCounts.Empty();
		TypeSizes.Empty();
	}

	void AddType( C3DSTRING Name, int Size );

	// The plain members: their type, and their size added to Total.
	C3DMEMORY& operator<<( int& I )
	{
		AddType( C3DSTRING(typeid(int).name()), sizeof(int) );
		Total += sizeof(int);
		return *this;
	}
	C3DMEMORY& operator<<( float& F )
	{
		AddType( C3DSTRING(typeid(float).name()), sizeof(float) );
		Total += sizeof(float);
		return *this;
	}
	C3DMEMORY& operator<<( void* P )
	{
		AddType( C3DSTRING(typeid(void*).name()), sizeof(void*) );
		Total += sizeof(void*);
		return *this;
	}
};

inline void C3DMEMORY::AddType( C3DSTRING Name, int Size )
{
	int i;
	for( i=0; i<TypeNames.Num; i++ )
		if( TypeNames.Data[i] == Name )
			break;
	if( i == TypeNames.Num )
	{
		TypeNames.Add( Name );
		TypeCounts[TypeCounts.Add()] = 1;
		TypeSizes[TypeSizes.Add()] = Size;
	}
	else TypeCounts.Data[i]++;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSTRING& S );

// Plain values count their type and add their size.
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, const int& I )
{
	Mem.AddType( C3DSTRING(typeid(int).name()), sizeof(int) );
	Mem.Total += sizeof(int);
	return Mem;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, const float& F )
{
	Mem.AddType( C3DSTRING(typeid(float).name()), sizeof(float) );
	Mem.Total += sizeof(float);
	return Mem;
}

/*-----------------------------------------------------------------------------
	Array serialization and memory accounting.
-----------------------------------------------------------------------------*/

// The tag names the element type. A saved array's Max is its Num, so it
// loads with no spare room.
template< class T > FArchive& operator<<( FArchive& Ar, C3DSARRAY<T>& A )
{
	Ar.TagStart( C3DSTRING(typeid(T).name()) );
	Ar << A.Num;
	if( Ar.IsSaving() )
	{
		int Max = A.Num;
		Ar << Max;
	}
	else Ar << A.Max;
	Ar << A.Grow;
	if( !A.Grow )
		A.Grow = 1;
	if( Ar.IsLoading() )
	{
		if( A.Data )
		{
			delete[] A.Data;
			A.Data = NULL;
		}
		if( A.Max > 0 )
			A.Data = new T[A.Max];
	}
	for( int i=0; i<A.Num; i++ )
		Ar << A.Data[i];
	Ar.TagEnd();
	return Ar;
}

template< class T > FArchive& operator<<( FArchive& Ar, C3DTARRAY<T>& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DTARRAY<T>).name()) );
	Ar << A.Unique;
	Ar << A.Num;
	if( Ar.IsSaving() )
	{
		int Max = A.Num;
		Ar << Max;
	}
	else Ar << A.Max;
	Ar << A.Grow;
	if( Ar.IsLoading() )
	{
		if( A.Data )
			delete[] A.Data;
		A.Data = new T[A.Max];
	}
	for( int i=0; i<A.Num; i++ )
		Ar << A.Data[i];
	Ar.TagEnd();
	return Ar;
}

// With Unknown04 set, the array is first shrunk to fit.
template< class T > C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSARRAY<T>& A )
{
	checkSlow(A.Num<=A.Max);
	Mem.AddType( C3DSTRING(typeid(C3DSARRAY<T>).name()), sizeof(C3DSARRAY<T>) );
	if( Mem.Unknown04 && A.Max > A.Num )
	{
		T* NewData = new T[A.Num];
		for( int i=0; i<A.Num; i++ )
			NewData[i] = A.Data[i];
		if( A.Data )
			delete[] A.Data;
		A.Data = NewData;
		A.Max = A.Num;
	}
	Mem << A.Num;
	Mem << A.Max;
	Mem << A.Grow;
	Mem << (void*)A.Data;
	for( int j=0; j<A.Max; j++ )
		Mem << A.Data[j];
	return Mem;
}

template< class T > C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTARRAY<T>& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DTARRAY<T>).name()), sizeof(C3DTARRAY<T>) );
	if( Mem.Unknown04 && A.Max > A.Num )
	{
		T* NewData = new T[A.Num];
		for( int i=0; i<A.Num; i++ )
			NewData[i] = A.Data[i];
		if( A.Data )
			delete[] A.Data;
		A.Data = NewData;
		A.Max = A.Num;
	}
	Mem << A.Num;
	Mem << A.Max;
	Mem << A.Grow;
	Mem << A.Unique;
	Mem << (void*)A.Data;
	for( int j=0; j<A.Max; j++ )
		Mem << A.Data[j];
	return Mem;
}

/*-----------------------------------------------------------------------------
	Key/value lines.
-----------------------------------------------------------------------------*/

int C3DGetKeyValue( C3DSTRING& Line, const C3DSTRING& Key, C3DSTRING& Value );
int C3DCountKeyValues( C3DSTRING& Line, const C3DSTRING& Key );

#endif
