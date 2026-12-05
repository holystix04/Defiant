/*=============================================================================
	C3DAnim.cpp: animation keys and the animations made of them.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DAnim.h"
#include "C3DMesh.h"
#include "C3DMeshState.h"

/*-----------------------------------------------------------------------------
	Sampling.
-----------------------------------------------------------------------------*/

// The rotation and position at Frame. A track with one key, or marked
// constant, keeps its first key. Before the first key the first one is
// used; past the last one a held animation keeps the last key and any
// other goes back to the first. In between the two neighbouring keys are
// blended; a looping animation's last key blends towards the first.
// Scale is left alone.
void C3DBONEANIM::GetKey( C3DANIMINFO& Info, float Frame, C3DVECT3& Scale, C3DQUAT& Rot, C3DVECT3& Pos )
{
	float Alpha;
	if( RotKeys.Num < 1 && PosKeys.Num < 1 )
		return;

	if( !ConstRot && RotKeys.Num != 1 )
	{
		if( RotKeys.Num > 1 )
		{
			if( Frame < RotKeys[0].Time )
				Rot = RotKeys[0].Rot;
			else if( Frame >= RotKeys[RotKeys.Num-1].Time )
			{
				if( Info.Type == C3DANIM_Hold )
					Rot = RotKeys[RotKeys.Num-1].Rot;
				else
					Rot = RotKeys[0].Rot;
			}
			else
			{
				int Next = 1;
				while( RotKeys[Next].Time <= Frame )
					Next++;
				int Prev = Next - 1;
				float Span = RotKeys[Next].Time - RotKeys[Prev].Time;
				C3DQUAT A;
				A = RotKeys[Prev].Rot;
				if( Info.Type == C3DANIM_Loop && Next == RotKeys.Num-1 )
					Next = 0;
				C3DQUAT B;
				B = RotKeys[Next].Rot;
				B.MakeClosest( A );
				Alpha = (Frame - RotKeys[Prev].Time) / Span;
				Rot = C3DSlerp( A, B, Alpha );
			}
		}
	}
	else Rot = RotKeys[0].Rot;

	if( !ConstPos && PosKeys.Num != 1 )
	{
		if( PosKeys.Num > 1 )
		{
			if( Frame < PosKeys[0].Time )
				Pos = PosKeys[0].Pos;
			else if( Frame >= PosKeys[PosKeys.Num-1].Time )
			{
				if( Info.Type == C3DANIM_Hold )
					Pos = PosKeys[PosKeys.Num-1].Pos;
				else
					Pos = PosKeys[0].Pos;
			}
			else
			{
				int Next = 0;
				while( PosKeys[Next].Time <= Frame )
					Next++;
				int Prev = Next - 1;
				float Span = PosKeys[Next].Time - PosKeys[Prev].Time;
				C3DVECT3 A = PosKeys[Prev].Pos;
				if( Info.Type == C3DANIM_Loop && Next == PosKeys.Num-1 )
					Next = 0;
				C3DVECT3 B = PosKeys[Next].Pos;
				Alpha = (Frame - PosKeys[Prev].Time) / Span;
				Pos = A * (1.f - Alpha) + B * Alpha;
			}
		}
	}
	else Pos = PosKeys[0].Pos;
}

// A packed vertex in the mesh's fixed-point units.
inline void C3DUnpack( C3DVECT3& V, const C3DCOMPVECT3& P )
{
	V.x = P.x;
	V.y = P.y;
	V.z = P.z;
}

// A packed vertex, unpacked and scaled.
inline C3DVECT3 operator*( const C3DCOMPVECT3& P, float F )
{
	return C3DVECT3( P.x*F, P.y*F, P.z*F );
}

// Poses State's vertices (First to NumVerts-1) and effect vertices from
// the key at Group's frame, and sets Box around them. While Group blends
// in (modes 2, 4 and 5) the pose already in State is blended towards it.
// Packed vertices stay in fixed-point units; Box is converted to them
// (eighths, eighths, quarters of 1/Scale) before it is blended.
//
// Each block declares its own counter, used by its vertex loop and then
// by its effect-vertex loop. The frame layout depends on that: the stack
// packer shares slots between variables, so one function-level counter
// would move several other locals. For the same reason the pointer into
// the earlier key's vertices is advanced in place, and the last block
// wraps its effect-vertex part in a block of its own (its KeyBox must
// stay alive over that block's loop).
void C3DMESHANIM::Sample( C3DANIMINFO& Info, C3DANIMGROUPSTATE& Group, C3DMESHSTATE& State, C3DBOX3& Box, int& NumVerts, BYTE DoFx )
{
	int Blend = 0;
	float Alpha = 0.f;
	if( Group.Mode == 2 || Group.Mode == 4 || Group.Mode == 5 )
	{
		Blend = 1;
		Alpha = (Group.BlendFrame - Group.BlendStart) / (Group.BlendEnd - Group.BlendStart);
		if( Alpha < 0.0 )
			Alpha = 0.f;
	}
	if( NumVerts > State.Verts.Num )
		NumVerts = State.Verts.Num;
	if( Blend && NumVerts > State.Unknown0CC )
		NumVerts = State.Unknown0CC;
	int Last = NumVerts - 1;
	int First = State.Unknown0D0;
	if( First > Last )
		First = Last;
	State.Unknown0D0 = Last + 1;

	if( Keys.Num <= 0 )
		return;
	if( Keys.Num == 1 )
	{
		if( !Blend )
		{
			int i;
			for( i=First; i<=Last; i++ )
				C3DUnpack( State.Verts[i], Keys[0].Packed[i] );
			if( !DoFx )
				return;
			for( i=0; i<Keys[0].FxVerts.Num; i++ )
				State.FxVerts[i] = Keys[0].FxVerts[i];
			Box = Keys[0].Bounds;
		}
		else
		{
			int i;
			for( i=First; i<=Last; i++ )
				State.Verts[i] = (1.0 - Alpha) * State.Verts[i] + Keys[0].Packed[i] * Alpha;
			if( !DoFx )
				return;
			for( i=0; i<Keys[0].FxVerts.Num; i++ )
				State.FxVerts[i] = (1.0 - Alpha) * State.FxVerts[i] + Alpha * Keys[0].FxVerts[i];
			Box.Scale( 8.0 / State.Mesh->Scale, 8.0 / State.Mesh->Scale, 4.0 / State.Mesh->Scale );
			Box.Lerp( Box, Keys[0].Bounds, Alpha );
		}
	}
	else if( Group.Frame < Keys[0].Time )
	{
		if( !Blend )
		{
			int i;
			for( i=First; i<=Last; i++ )
				C3DUnpack( State.Verts[i], Keys[0].Packed[i] );
			if( !DoFx )
				return;
			for( i=0; i<Keys[0].FxVerts.Num; i++ )
				State.FxVerts[i] = Keys[0].FxVerts[i];
			Box = Keys[0].Bounds;
		}
		else
		{
			int i;
			for( i=First; i<=Last; i++ )
				State.Verts[i] = (1.0 - Alpha) * State.Verts[i] + Keys[0].Packed[i] * Alpha;
			if( !DoFx )
				return;
			for( i=0; i<Keys[0].FxVerts.Num; i++ )
				State.FxVerts[i] = (1.0 - Alpha) * State.FxVerts[i] + Alpha * Keys[0].FxVerts[i];
			Box.Scale( 8.0 / State.Mesh->Scale, 8.0 / State.Mesh->Scale, 4.0 / State.Mesh->Scale );
			Box.Lerp( Box, Keys[0].Bounds, Alpha );
		}
	}
	else if( Group.Frame >= Keys[Keys.Num-1].Time )
	{
		if( Info.Type == C3DANIM_Hold )
		{
			if( !Blend )
			{
				int i;
				for( i=First; i<=Last; i++ )
					C3DUnpack( State.Verts[i], Keys[Keys.Num-1].Packed[i] );
				if( !DoFx )
					return;
				for( i=0; i<Keys[0].FxVerts.Num; i++ )
					State.FxVerts[i] = Keys[Keys.Num-1].FxVerts[i];
				Box = Keys[Keys.Num-1].Bounds;
			}
			else
			{
				int i;
				for( i=First; i<=Last; i++ )
					State.Verts[i] = (1.0 - Alpha) * State.Verts[i] + Keys[Keys.Num-1].Packed[i] * Alpha;
				if( !DoFx )
					return;
				for( i=0; i<Keys[0].FxVerts.Num; i++ )
					State.FxVerts[i] = (1.0 - Alpha) * State.FxVerts[i] + Alpha * Keys[Keys.Num-1].FxVerts[i];
				Box.Scale( 8.0 / State.Mesh->Scale, 8.0 / State.Mesh->Scale, 4.0 / State.Mesh->Scale );
				Box.Lerp( Box, Keys[Keys.Num-1].Bounds, Alpha );
			}
		}
		else
		{
			if( !Blend )
			{
				int i;
				for( i=First; i<=Last; i++ )
					C3DUnpack( State.Verts[i], Keys[0].Packed[i] );
				if( !DoFx )
					return;
				for( i=0; i<Keys[0].FxVerts.Num; i++ )
					State.FxVerts[i] = Keys[0].FxVerts[i];
				Box = Keys[0].Bounds;
			}
			else
			{
				int i;
				for( i=First; i<=Last; i++ )
						State.Verts[i] = (1.0 - Alpha) * State.Verts[i] + Keys[0].Packed[i] * Alpha;
				if( !DoFx )
					return;
				for( i=0; i<Keys[0].FxVerts.Num; i++ )
					State.FxVerts[i] = (1.0 - Alpha) * State.FxVerts[i] + Alpha * Keys[0].FxVerts[i];
				Box.Scale( 8.0 / State.Mesh->Scale, 8.0 / State.Mesh->Scale, 4.0 / State.Mesh->Scale );
				Box.Lerp( Box, Keys[0].Bounds, Alpha );
			}
		}
	}
	else
	{
		int Next = 0;
		while( Keys[Next].Time <= Group.Frame )
			Next++;
		int Prev = Next - 1;
		float KeyAlpha = (Group.Frame - Keys[Prev].Time) / (Keys[Next].Time - Keys[Prev].Time);
		C3DCOMPVECT3* A = Keys[Prev].Packed.Data;
		if( Info.Type == C3DANIM_Loop && Next == Keys.Num-1 )
			Next = 0;
		C3DCOMPVECT3* B = Keys[Next].Packed.Data;
		if( !Blend )
		{
			A += First;
			B += First;
			int i;
			for( i=First; i<=Last; i++ )
			{
				State.Verts[i] = *A++ * (1.f - KeyAlpha) + *B++ * KeyAlpha;
			}
			if( !DoFx )
				return;
			C3DVECT3* FA = Keys[Prev].FxVerts.Data;
			C3DVECT3* FB = Keys[Next].FxVerts.Data;
			for( i=0; i<Keys[0].FxVerts.Num; i++ )
			{
				State.FxVerts[i] = (1.f - KeyAlpha) * *FA++ + KeyAlpha * *FB++;
			}
			Box.Lerp( Keys[Prev].Bounds, Keys[Next].Bounds, KeyAlpha );
		}
		else
		{
			A += First;
			B += First;
			int i;
			for( i=First; i<=Last; i++ )
			{
				State.Verts[i] = (1.0 - Alpha) * State.Verts[i] + (*A++ * (1.f - KeyAlpha) + *B++ * KeyAlpha) * Alpha;
			}
			if( DoFx )
			{
				Box.Scale( 8.0 / State.Mesh->Scale, 8.0 / State.Mesh->Scale, 4.0 / State.Mesh->Scale );
				C3DBOX3 KeyBox;
				KeyBox.Lerp( Keys[Prev].Bounds, Keys[Next].Bounds, KeyAlpha );
				Box.Lerp( Box, KeyBox, Alpha );
				C3DVECT3* FA = Keys[Prev].FxVerts.Data;
				C3DVECT3* FB = Keys[Next].FxVerts.Data;
				for( i=0; i<Keys[0].FxVerts.Num; i++ )
				{
					State.FxVerts[i] = (1.0 - Alpha) * State.FxVerts[i] + ((1.f - KeyAlpha) * *FA++ + KeyAlpha * *FB++) * Alpha;
				}
			}
		}
	}
}

/*-----------------------------------------------------------------------------
	Bone animations.
-----------------------------------------------------------------------------*/

void C3DBONEANIM::Prepare( C3DANIMINFO& Info )
{
}

void C3DBONEANIM::ScalePositions( float X, float Y, float Z )
{
	for( int i=0; i<PosKeys.Num; i++ )
	{
		C3DPOSKEY& K = PosKeys[i];
		K.Pos.x *= X;
		K.Pos.y *= Y;
		K.Pos.z *= Z;
	}
}

void C3DMESHANIM::Empty()
{
	Keys.Empty();
}

void C3DBONEANIM::Empty()
{
	PosKeys.Empty();
	RotKeys.Empty();
}

/*-----------------------------------------------------------------------------
	Mesh keys.
-----------------------------------------------------------------------------*/

void C3DMESHKEY::CalcBounds()
{
	C3DVECT3 V;
	Bounds.Reset();
	C3DCOMPVECT3* P = Packed.Data;
	for( int i=0; i<Packed.Num; i++ )
	{
		C3DUnpack( V, *P++ );
		Bounds += V;
	}
}

// Before library version 3 a key held only its packed vertices; version 3
// added the bounds and version 8 the effect vertices (except in format 1
// files). The packed vertices are archived as longs. Saving recomputes
// the bounds.
FArchive& operator<<( FArchive& Ar, C3DMESHKEY& K )
{
	Ar.TagStart( C3DSTRING(typeid(C3DMESHKEY).name()) );
	int i;
	if( Ar.GetLibVersion() < 3 )
	{
		Ar << K.Time;
		if( Ar.IsLoading() )
		{
			C3DSARRAY<INT> Old;
			Old.Init( 100, 0 );
			Ar << Old;
			for( i=0; i<Old.Num; i++ )
				K.Packed.Add( *(C3DCOMPVECT3*)&Old[i] );
			Old.Empty();
		}
		else if( Ar.IsSaving() )
		{
			C3DSARRAY<INT> Old;
			Old.Init( 1, K.Packed.Num );
			for( i=0; i<K.Packed.Num; i++ )
				Old[i] = *(INT*)&K.Packed[i];
			Ar << Old;
			Old.Empty();
		}
	}
	else if( Ar.GetLibVersion() < 8 )
	{
		Ar << K.Time;
		if( Ar.IsLoading() )
		{
			C3DSARRAY<INT> Old;
			Old.Init( 100, 0 );
			Ar << Old;
			for( i=0; i<Old.Num; i++ )
				K.Packed.Add( *(C3DCOMPVECT3*)&Old[i] );
			Old.Empty();
		}
		else if( Ar.IsSaving() )
		{
			C3DSARRAY<INT> Old;
			Old.Init( 1, K.Packed.Num );
			for( i=0; i<K.Packed.Num; i++ )
				Old[i] = *(INT*)&K.Packed[i];
			Ar << Old;
			Old.Empty();
		}
		Ar << K.Bounds;
	}
	else
	{
		Ar << K.Time;
		if( Ar.IsLoading() )
		{
			C3DSARRAY<INT> Old;
			Old.Init( 100, 0 );
			Ar << Old;
			for( i=0; i<Old.Num; i++ )
				K.Packed.Add( *(C3DCOMPVECT3*)&Old[i] );
			Old.Empty();
			if( Ar.GetFormat() != 1 )
				Ar << K.FxVerts;
		}
		else if( Ar.IsSaving() )
		{
			C3DSARRAY<INT> Old;
			Old.Init( 1, K.Packed.Num );
			for( i=0; i<K.Packed.Num; i++ )
				Old[i] = *(INT*)&K.Packed[i];
			Ar << Old;
			Old.Empty();
			Ar << K.FxVerts;
		}
		if( Ar.IsSaving() )
			K.CalcBounds();
		Ar << K.Bounds;
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESHKEY& K )
{
	Mem.AddType( C3DSTRING(typeid(C3DMESHKEY).name()), sizeof(C3DMESHKEY) );
	Mem << K.Time;
	Mem << K.Packed;
	Mem << K.FxVerts;
	Mem << K.Bounds;
	return Mem;
}

FArchive& operator<<( FArchive& Ar, C3DUNCOMPMESHKEY& K )
{
	Ar.TagStart( C3DSTRING(typeid(C3DUNCOMPMESHKEY).name()) );
	Ar << K.Time;
	Ar << K.Verts;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DUNCOMPMESHKEY& K )
{
	Mem.AddType( C3DSTRING(typeid(C3DUNCOMPMESHKEY).name()), sizeof(C3DUNCOMPMESHKEY) );
	Mem << K.Time;
	Mem << K.Verts;
	return Mem;
}

/*-----------------------------------------------------------------------------
	Animations.
-----------------------------------------------------------------------------*/

FArchive& operator<<( FArchive& Ar, C3DMESHANIM& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DMESHANIM).name()) );
	Ar << A.Keys;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESHANIM& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DMESHANIM).name()), sizeof(C3DMESHANIM) );
	Mem << A.Keys;
	return Mem;
}

// Format 1 files have their own layout. Before library version 22 the
// tracks were followed by scale keys, which are read and dropped; version
// 15 added the constant-track flags, with a third flag that is no longer
// used.
FArchive& operator<<( FArchive& Ar, C3DBONEANIM& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DBONEANIM).name()) );
	if( Ar.GetFormat() == 1 && Ar.IsLoading() )
	{
		if( Ar.GetLibVersion() < 22 )
		{
			Ar << A.PosKeys;
			Ar << A.RotKeys;
			C3DSARRAY<C3DSCLKEY> SclKeys;
			Ar << SclKeys;
		}
		else
		{
			Ar << A.PosKeys;
			Ar << A.RotKeys;
		}
	}
	else if( Ar.GetLibVersion() < 15 )
	{
		Ar << A.PosKeys;
		Ar << A.RotKeys;
		C3DSARRAY<C3DSCLKEY> SclKeys;
		Ar << SclKeys;
	}
	else if( Ar.GetLibVersion() < 22 )
	{
		Ar << A.PosKeys;
		Ar << A.RotKeys;
		C3DSARRAY<C3DSCLKEY> SclKeys;
		Ar << SclKeys;
		int Flag;
		if( Ar.IsSaving() )
		{
			Flag = A.ConstPos;
			Ar << Flag;
			Flag = A.ConstRot;
			Ar << Flag;
			Flag = 0;
			Ar << Flag;
		}
		else if( Ar.IsLoading() )
		{
			Ar << Flag;
			A.ConstPos = Flag != 0;
			Ar << Flag;
			A.ConstRot = Flag != 0;
			Ar << Flag;
		}
	}
	else
	{
		Ar << A.PosKeys;
		Ar << A.RotKeys;
		int Flag;
		if( Ar.IsSaving() )
		{
			Flag = A.ConstPos;
			Ar << Flag;
			Flag = A.ConstRot;
			Ar << Flag;
		}
		else if( Ar.IsLoading() )
		{
			Ar << Flag;
			A.ConstPos = Flag != 0;
			Ar << Flag;
			A.ConstRot = Flag != 0;
		}
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBONEANIM& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DBONEANIM).name()), sizeof(C3DBONEANIM) );
	Mem << A.PosKeys;
	Mem << A.RotKeys;
	Mem << A.ConstPos;
	Mem << A.ConstRot;
	return Mem;
}

FArchive& operator<<( FArchive& Ar, C3DANIMINFO& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DANIMINFO).name()) );
	Ar << A.Name;
	Ar << A.Rate;
	Ar << A.Type;
	Ar << A.Group;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DANIMINFO& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DANIMINFO).name()), sizeof(C3DANIMINFO) );
	Mem << A.Name;
	Mem << A.Rate;
	Mem << A.Type;
	Mem << A.Group;
	return Mem;
}

// Before library version 21 the keys were packed mesh keys; they are
// unpacked on loading.
FArchive& operator<<( FArchive& Ar, C3DSKINANIM& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DSKINANIM).name()) );
	if( Ar.GetLibVersion() < 21 )
	{
		Ar << A.Unknown00;
		Ar << A.Frames;
		C3DSARRAY<C3DMESHKEY> Old;
		Ar << Old;
		A.Keys.Empty();
		for( int i=0; i<Old.Num; i++ )
		{
			int j = A.Keys.Add();
			A.Keys[j].Time = Old[i].Time;
			A.Keys[j].Verts.Init( 1, Old[i].Packed.Num );
			for( int k=0; k<Old[i].Packed.Num; k++ )
				C3DUnpack( A.Keys[j].Verts[k], Old[i].Packed[k] );
		}
	}
	else
	{
		Ar << A.Unknown00;
		Ar << A.Frames;
		Ar << A.Keys;
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSKINANIM& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DSKINANIM).name()), sizeof(C3DSKINANIM) );
	Mem << A.Unknown00;
	Mem << A.Frames;
	Mem << A.Keys;
	return Mem;
}

void C3DSKINANIM::EmptyKeys()
{
	Keys.Empty();
}

void C3DSKINANIM::Empty()
{
	Keys.Empty();
	Frames.Empty();
}

// The memory operator for C3DMESHKEY calls this copy of the array template
// out of line, and C3DMeshState.cpp uses it too; ours inlines it there, so
// the copy is instantiated explicitly. Earlier in the file the explicit
// instantiation would stop the other call sites inlining it.
template C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSARRAY<C3DVECT3>& A );
