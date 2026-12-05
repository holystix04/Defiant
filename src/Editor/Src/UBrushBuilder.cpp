/*=============================================================================
	UBrushBuilder.cpp: the native side of script's BrushBuilder.

	A brush builder's Build() describes a shape through these functions:
	BeginBrush, then vertices and polygons, then EndBrush. These follow
	Editor.dll's own natives, as the matching decompilation has them, except
	for EndBrush. In UnrealEd, EndBrush turned the shape into the level's
	builder brush through the editor engine: one undo transaction, the FPolys
	(a polygon with more vertices than an FPoly holds split into a fan),
	coplanar merging and brush validation. The game has no editor engine,
	and only the editor runs Build(); the game just loads the builders with
	its maps. So EndBrush reports that it made nothing.
=============================================================================*/

#include "Editor.h"

IMPLEMENT_CLASS(UBrushBuilder);

// Starts a new shape.
void UBrushBuilder::execBeginBrush( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execBeginBrush);
	P_GET_UBOOL_OPTX(InMergeCoplanars,0);
	P_GET_NAME_OPTX(InGroup,NAME_None);
	P_FINISH;
	Group          = InGroup;
	MergeCoplanars = InMergeCoplanars;
	Vertices.Empty();
	Polys.Empty();
	unguardexec;
}

// Would make the level's builder brush (see the top of this file). The
// original returned true; with no editor there is no brush, so this fails.
void UBrushBuilder::execEndBrush( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execEndBrush);
	P_FINISH;
	*(DWORD*)Result = 0;
	unguardexec;
}

void UBrushBuilder::execGetVertexCount( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execGetVertexCount);
	P_FINISH;
	*(INT*)Result = Vertices.Num();
	unguardexec;
}

// A vertex by index; out of range gives the origin.
void UBrushBuilder::execGetVertex( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execGetVertex);
	P_GET_INT(i);
	P_FINISH;
	*(FVector*)Result = Vertices.IsValidIndex(i) ? Vertices(i) : FVector(0,0,0);
	unguardexec;
}

void UBrushBuilder::execGetPolyCount( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execGetPolyCount);
	P_FINISH;
	*(INT*)Result = Polys.Num();
	unguardexec;
}

// The builder's parameters can't make a shape. The editor put the message
// (or a stock one) in front of the user; the game logs it. Builders return
// this, so it is false.
void UBrushBuilder::execBadParameters( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execBadParameters);
	P_GET_STR_OPTX(Msg,TEXT(""));
	P_FINISH;
	debugf( NAME_Warning, TEXT("%s: %s"), GetName(), Msg.Len() ? *Msg : TEXT("Bad parameters in brush builder") );
	*(DWORD*)Result = 0;
	unguardexec;
}

// Adds a vertex; returns its index.
void UBrushBuilder::execVertexv( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execVertexv);
	P_GET_VECTOR(V);
	P_FINISH;
	*(INT*)Result = Vertices.AddItem( V );
	unguardexec;
}

void UBrushBuilder::execVertex3f( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execVertex3f);
	P_GET_FLOAT(X);
	P_GET_FLOAT(Y);
	P_GET_FLOAT(Z);
	P_FINISH;
	*(INT*)Result = Vertices.AddItem( FVector(X,Y,Z) );
	unguardexec;
}

// Starts a polygon with the given vertex indices. The polygon functions take
// an item name, but the original never stored it: every polygon's Item stays
// NAME_None, and so it does here.
static void AddPoly( TArray<FBuilderPoly>& Polys, INT Direction, INT PolyFlags, const INT* Indices, INT Count )
{
	FBuilderPoly* Poly = new(Polys)FBuilderPoly;
	Poly->Direction = Direction;
	Poly->PolyFlags = PolyFlags;
	for( INT i=0; i<Count; i++ )
		Poly->VertexIndices.AddItem( Indices[i] );
}

void UBrushBuilder::execPoly3i( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execPoly3i);
	P_GET_INT(Direction);
	P_GET_INT(i);
	P_GET_INT(j);
	P_GET_INT(k);
	P_GET_NAME_OPTX(ItemName,NAME_None);
	P_GET_INT_OPTX(PolyFlags,0);
	P_FINISH;
	INT Indices[3] = { i, j, k };
	AddPoly( Polys, Direction, PolyFlags, Indices, 3 );
	unguardexec;
}

void UBrushBuilder::execPoly4i( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execPoly4i);
	P_GET_INT(Direction);
	P_GET_INT(i);
	P_GET_INT(j);
	P_GET_INT(k);
	P_GET_INT(l);
	P_GET_NAME_OPTX(ItemName,NAME_None);
	P_GET_INT_OPTX(PolyFlags,0);
	P_FINISH;
	INT Indices[4] = { i, j, k, l };
	AddPoly( Polys, Direction, PolyFlags, Indices, 4 );
	unguardexec;
}

// A polygon given a vertex at a time: PolyBegin, Polyi for each, PolyEnd.
void UBrushBuilder::execPolyBegin( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execPolyBegin);
	P_GET_INT(Direction);
	P_GET_NAME_OPTX(ItemName,NAME_None);
	P_GET_INT_OPTX(PolyFlags,0);
	P_FINISH;
	AddPoly( Polys, Direction, PolyFlags, NULL, 0 );
	unguardexec;
}

// Adds a vertex to the polygon PolyBegin started. (The original assumed
// there was one; with none, this ignores the vertex.)
void UBrushBuilder::execPolyi( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execPolyi);
	P_GET_INT(i);
	P_FINISH;
	if( Polys.Num() )
		Polys.Last().VertexIndices.AddItem( i );
	unguardexec;
}

void UBrushBuilder::execPolyEnd( FFrame& Stack, RESULT_DECL )
{
	guard(UBrushBuilder::execPolyEnd);
	P_FINISH;
	unguardexec;
}
