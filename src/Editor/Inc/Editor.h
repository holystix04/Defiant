/*=============================================================================
	Editor.h: the Editor package's native code, as far as the game needs it.

	UnrealEd itself is out of scope (PLAN.md M12). But maps keep the brush
	builders their brushes were made with (CubeBuilder, ...), whose base
	class BrushBuilder is native, so loading a map needs it bound; and
	Editor.u refers to the native class TransBuffer, which has to exist for
	the package to load at all. The original loaded Editor.dll for these;
	the one executable has this instead.
=============================================================================*/

#ifndef _INC_EDITOR
#define _INC_EDITOR

#include "Engine.h"

// A polygon a brush builder describes: its vertices, as indices into the
// builder's Vertices, and the rest of what script's BuilderPoly holds.
struct FBuilderPoly
{
	TArray<INT>	VertexIndices;
	INT			Direction;
	FName		Item;
	INT			PolyFlags;
	FBuilderPoly()
	:	VertexIndices()
	,	Direction( 0 )
	,	Item( NAME_None )
	,	PolyFlags( 0 )
	{}
};

#include "EditorClasses.h"

// The editor's undo buffer. Script only names the class (EditorEngine's
// Trans); the game never makes one, so it is declared, and no more.
class UTransBuffer : public UObject
{
	DECLARE_CLASS(UTransBuffer,UObject,CLASS_Transient,Editor)
	UTransBuffer()
	{}
};

#endif
