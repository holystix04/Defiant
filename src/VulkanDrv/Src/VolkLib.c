/*=============================================================================
	VolkLib.c: volk's implementation (vendor/volk), compiled once, with the
	packing Vulkan's structures need (see VulkanLib.h).
=============================================================================*/

#pragma pack(push, 8)
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "volk.c"
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#pragma pack(pop)

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
