/*=============================================================================
	VulkanLib.h: Vulkan as VulkanDrv uses it, through volk (vendor/volk) and
	VMA (vendor/vma).

	Every file of the device includes Vulkan through here, before the
	engine's headers, whose macros (clock) would reach into the standard
	library's.
=============================================================================*/

#ifndef _INC_VULKANLIB
#define _INC_VULKANLIB

// VMA finds the functions it needs through the ones volk loaded.
#define VMA_STATIC_VULKAN_FUNCTIONS		0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS	1

// Vulkan's structures are laid out with the compiler's default packing,
// which the loader and drivers were built with, not the engine's /Zp4.
// What warnings their headers have are not ours to fix.
#pragma pack(push, 8)
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "volk.h"
#include "vk_mem_alloc.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#pragma pack(pop)

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
