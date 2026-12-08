/*=============================================================================
	Engine.h: Unreal engine public header file.
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef _INC_ENGINE
#define _INC_ENGINE

/*----------------------------------------------------------------------------
	API.
----------------------------------------------------------------------------*/

#ifndef ENGINE_API
	#define ENGINE_API DLL_IMPORT
#endif

/*-----------------------------------------------------------------------------
	Dependencies.
-----------------------------------------------------------------------------*/

#include "Core.h"

/*-----------------------------------------------------------------------------
	Global variables.
-----------------------------------------------------------------------------*/

ENGINE_API extern class FMemStack	GEngineMem;
ENGINE_API extern class FMemCache	GCache;
ENGINE_API void CanvasMenuArea( class UCanvas* Canvas, UBOOL Menus );	// The menus in a 4:3 part of a wide frame (MenusAt4By3).
ENGINE_API void CanvasWindowScale( class UCanvas* Canvas, class UConsole* Console );	// UWindow's dialogs at a scale (OptionsScale).

/*-----------------------------------------------------------------------------
	Engine compiler specific includes.
-----------------------------------------------------------------------------*/

#if __GNUG__
	#include "UnEngineGnuG.h"
#endif

/*-----------------------------------------------------------------------------
	Engine public includes.
-----------------------------------------------------------------------------*/

#ifdef _MSC_VER
#pragma warning(disable : 4244) /* C3D's headers bring in <typeinfo>, after which it is on again */
#endif
#include "C3DMesh.h"			// The C3D library.
#include "C3DMeshState.h"
#include "C3DSpeech.h"
#include "C3DFlic.h"

#ifdef _MSC_VER
#pragma warning(disable : 4244)
#endif
#include "UnObj.h"				// Standard object definitions.
#include "UnPrim.h"				// Primitive class.
#include "UnModel.h"			// Model class.
#include "UnTex.h"				// Texture and palette.
// Script names an enum value INT_MAX (EInterpolation), which <limits.h>
// defines as a macro.
#pragma push_macro("INT_MAX")
#undef INT_MAX
#include "EngineClasses.h"		// All actor classes.
#pragma pop_macro("INT_MAX")
#include "UnReach.h"			// Reach specs.
#include "UnURL.h"				// Uniform resource locators.
#include "CTVEDialog.h"			// Dialogue engine.
#include "UnLevel.h"			// Level object.
#include "UnIn.h"				// Input system.
#include "UnPlayer.h"			// Player class.
#include "UnEngine.h"			// Unreal engine.
#include "UnGame.h"				// Unreal game engine.
#include "UnCamera.h"			// Viewport subsystem.
#include "UnMetrics.h"			// Frame times, for the METRICS overlay and the log.
#include "UnSettings.h"			// The settings overlay.
#include "C3DEngine.h"			// The C3D library's state objects.
#include "UnMesh.h"				// Mesh objects.
#include "UnActor.h"			// Actor inlines.
#include "UnAudio.h"			// Audio code.
#include "UnDynBsp.h"			// Dynamic Bsp objects.
#include "UnScrTex.h"			// Scripted textures.
#include "UnRenderIterator.h"	// Enhanced Actor Render Interface
#include "UnRenderIteratorSupport.h"
#include "UnHarness.h"			// Test harness.

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
#endif
