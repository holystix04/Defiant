/*=============================================================================
	D3D12Lib.h: Direct3D 12 and DXGI, from the Windows SDK, as D3D12Drv uses
	them.

	Every file of the device includes them through here, before the
	engine's headers: Windows' headers want their default packing, and the
	macros they define for the ANSI and wide forms of a function (DrawText,
	GetObject) would rename the engine's functions of the same names.
=============================================================================*/

#ifndef _INC_D3D12LIB
#define _INC_D3D12LIB

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#pragma pack(push, 8)
#pragma warning(push, 0)
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#pragma warning(pop)
#pragma pack(pop)

#undef DrawText
#undef GetObject
#undef GetClassName
#undef CreateWindow
#undef PlaySound
#undef FindText
#undef LoadImage
#undef SendMessage
#undef PostMessage
#undef GetMessage
#undef DispatchMessage
#undef GetCurrentTime
#undef Yield

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
