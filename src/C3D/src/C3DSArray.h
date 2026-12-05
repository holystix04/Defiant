/*=============================================================================
	C3DSArray.h: the C3D library's growable arrays.
=============================================================================*/

#ifndef _INC_C3DSARRAY
#define _INC_C3DSARRAY

// sizeof 16. The elements live in a block allocated with new[]; when it is
// full, Add makes it Grow elements larger and copies the old ones across.
template< class T > class C3DSARRAY
{
public:
	int Num;
	int Max;
	int Grow;
	T* Data;

	C3DSARRAY( int InGrow=64 )
	{
		checkSlow(InGrow>0);
		Data = NULL;
		Init( InGrow, 0 );
	}
	~C3DSARRAY()
	{
		Empty();
	}

	// Frees the elements. (How Empty and operator= are spelt sets what VC6
	// counts as their inline cost; the deleting destructors expanded through
	// them decide where the archive operators number their unwind states.)
	void Empty()
	{
		Max = Num = 0;
		if( Data )
		{
			delete[] Data;
			Data = NULL;
		}
	}

	// Frees the elements, then makes InNum new ones.
	void Init( int InGrow, int InNum )
	{
		checkSlow(InNum>=0);
		Empty();
		Grow = InGrow;
		if( InNum )
		{
			Data = new T[InNum];
			Max = InNum;
			Num = InNum;
		}
	}

	T& operator[]( int i )
	{
		return Data[i];
	}
	const T& operator[]( int i ) const
	{
		return Data[i];
	}

	// The copy's block is exactly as large as the elements it holds.
	C3DSARRAY<T>& operator=( const C3DSARRAY<T>& A )
	{
		Max = Num = A.Num;
		Grow = A.Grow;
		if( Data )
		{
			delete[] Data;
		}
		Data = new T[Max];
		int i;
		for( i=0; i<Num; i++ )
		{
			Data[i] = A[i];
		}
		return *this;
	}

	// Appends a copy of Item, storing it before the old elements are copied
	// into a grown block. Returns the new index.
	int Add( const T& Item )
	{
		if( Max <= Num )
		{
			Max += Grow;
			T* NewData = new T[Max];
			NewData[Num] = Item;
			if( Data )
			{
				for( int i=0; i<Num; i++ )
					NewData[i] = Data[i];
				delete[] Data;
			}
			Data = NewData;
		}
		else Data[Num] = Item;
		Num++;
		return Num-1;
	}

	// Appends a default element.
	int Add()
	{
		if( Max <= Num )
		{
			Max += Grow;
			T* NewData = new T[Max];
			if( Data )
			{
				for( int i=0; i<Num; i++ )
					NewData[i] = Data[i];
				delete[] Data;
			}
			Data = NewData;
		}
		Num++;
		return Num-1;
	}

	// Closes the gap the element leaves.
	void Remove( int Index )
	{
		if( Index > -1 )
			for( int i=Index; i<Num-1; i++ )
				Data[i] = Data[i+1];
		Num--;
	}
};

// sizeof 20. Like C3DSARRAY, but it can keep its elements unique: Add
// then returns the index of an equal element instead of adding another.
template< class T > class C3DTARRAY
{
public:
	int Num;
	int Max;
	int Grow;
	int Unique;
	T* Data;

	C3DTARRAY()
	{
		Data = NULL;
		Empty();
		Unique = 1;
		Grow = 64;
	}
	~C3DTARRAY()
	{
		Empty();
	}

	void Empty()
	{
		Num = 0;
		Max = 0;
		if( Data )
		{
			delete[] Data;
			Data = NULL;
		}
	}

	T& operator[]( int i )
	{
		return Data[i];
	}

	// Index of the first element equal to Item, or -1.
	int Find( const T& Item )
	{
		for( int i=0; i<Num; i++ )
			if( Data[i] == Item )
				return i;
		return -1;
	}

	// InUnique -1 means this array's own setting.
	int Add( const T& Item, int InUnique=-1 )
	{
		if( InUnique == -1 )
			InUnique = Unique;
		if( InUnique )
		{
			int i = Find( Item );
			if( i >= 0 )
				return i;
		}
		if( Max <= Num )
		{
			Max += Grow;
			T* NewData = new T[Max];
			if( Data )
			{
				for( int i=0; i<Num; i++ )
					NewData[i] = Data[i];
				delete[] Data;
			}
			Data = NewData;
		}
		Data[Num] = Item;
		Num++;
		return Num-1;
	}

	C3DTARRAY<T>& operator=( const C3DTARRAY<T>& A )
	{
		Empty();
		Unique = A.Unique;
		Grow = A.Grow;
		for( int i=0; i<A.Num; i++ )
			Add( A.Data[i] );
		return *this;
	}
};

#endif
