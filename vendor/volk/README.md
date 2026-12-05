# volk

`volk.h` and `volk.c` from <https://github.com/zeux/volk>, tag
`vulkan-sdk-1.4.363.0` (commit `54fc0d7a72887cbfc5b030d26897b2b40ac53fb8`),
unchanged. MIT license (`LICENSE.md`, the repository's).

VulkanDrv (`src/VulkanDrv/`) loads the Vulkan functions through it: the
instance's and the device's, from the entry point SDL loaded (PLAN.md M23).
It is built with the Vulkan headers of the same SDK release
(`cmake/vulkan.cmake`).
