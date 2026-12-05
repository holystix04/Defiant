# Where FetchContent keeps the archives it downloads: the cache's downloads
# directory, so that a build from scratch (tools/check) doesn't fetch them
# again (PLAN.md M39).

if(DEFINED ENV{DEFIANT_CACHE})
	set(DEFIANT_DOWNLOADS "$ENV{DEFIANT_CACHE}/downloads")
elseif(DEFINED ENV{HOME})
	set(DEFIANT_DOWNLOADS "$ENV{HOME}/.cache/defiant/downloads")
elseif(DEFINED ENV{LOCALAPPDATA})
	set(DEFIANT_DOWNLOADS "$ENV{LOCALAPPDATA}/defiant/downloads")
else()
	set(DEFIANT_DOWNLOADS "${CMAKE_BINARY_DIR}/downloads")
endif()

# FetchContent writes this directory into a CMake file of its own, where
# the backslashes of a Windows path would read as escapes.
file(TO_CMAKE_PATH "${DEFIANT_DOWNLOADS}" DEFIANT_DOWNLOADS)
