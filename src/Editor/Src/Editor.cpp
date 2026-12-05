/*=============================================================================
	Editor.cpp: the Editor package (see Editor.h for what it has).
=============================================================================*/

#include "Editor.h"

IMPLEMENT_PACKAGE(Editor);
IMPLEMENT_CLASS(UTransBuffer);

// The names and natives of the generated header. (The one name, of the Build
// event, is never registered: only the editor sends Build.)
#define NAMES_ONLY
#define VERIFY_CLASS_LAYOUTS
#define AUTOGENERATE_NAME(name) EDITOR_API FName EDITOR_##name;
#define AUTOGENERATE_FUNCTION(cls,idx,name) IMPLEMENT_FUNCTION(cls,idx,name)
#include "EditorClasses.h"
#undef AUTOGENERATE_FUNCTION
#undef AUTOGENERATE_NAME
#undef VERIFY_CLASS_LAYOUTS
#undef NAMES_ONLY
