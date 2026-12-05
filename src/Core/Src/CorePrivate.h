/*=============================================================================
	CorePrivate.h: what Core's own source files share.

	Every file of Core.dll includes this first (it is the automatic
	precompiled header's stop point).
=============================================================================*/

#include "Core.h"

/*-----------------------------------------------------------------------------
	Internal to Core.
-----------------------------------------------------------------------------*/

// Platform start-up and shut-down (UnPlatform.cpp; the platform's own
// pre-init in UnWindows.cpp).
extern void appPlatformPreInit();
extern void appPlatformInit();
extern void appPlatformPreExit();
extern void appPlatformExit();

// The full path of the running program (UnWindows.cpp).
extern const TCHAR* appExecutablePath();

// Command-line switches read when the object system starts (Core.cpp).
extern UBOOL GNoGC;
extern UBOOL GCheckConflicts;
extern UBOOL GExitPurge;

/*-----------------------------------------------------------------------------
	Core's own headers (build 338 kept the linker's next to its sources).
-----------------------------------------------------------------------------*/

#include "UnLinker.h"

/*-----------------------------------------------------------------------------
	UTextBufferFactory.
-----------------------------------------------------------------------------*/

// Imports text files as UTextBuffer objects (UnObj.cpp).
class CORE_API UTextBufferFactory : public UFactory
{
	DECLARE_CLASS(UTextBufferFactory,UFactory,0,Core)

	// Constructors.
	UTextBufferFactory();
	void StaticConstructor();

	// UFactory interface.
	UObject* FactoryCreateText( UClass* Class, UObject* InParent, FName Name, DWORD Flags, UObject* Context, const TCHAR* Type, const TCHAR*& Buffer, const TCHAR* BufferEnd, FFeedbackContext* Warn );
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
