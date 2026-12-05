# SDL3 (zlib license): the window, input, display modes and the message
# loop (PLAN.md M11). It comes in through FetchContent, pinned to a release
# archive and its hash (M39), and is linked statically into the one
# executable (M10).
#
# Include this before the project's own compile options: SDL is built with
# its own settings, not with /Zp4 and the others the engine needs. (Its
# headers set their own packing, so the engine can include them.)

include(FetchContent)
include(${CMAKE_CURRENT_LIST_DIR}/downloads.cmake)

set(DEFIANT_SDL3_VERSION 3.4.22)
set(DEFIANT_SDL3_SHA256 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)

FetchContent_Declare(SDL3
	URL "https://github.com/libsdl-org/SDL/releases/download/release-${DEFIANT_SDL3_VERSION}/SDL3-${DEFIANT_SDL3_VERSION}.tar.gz"
	URL_HASH SHA256=${DEFIANT_SDL3_SHA256}
	DOWNLOAD_DIR "${DEFIANT_DOWNLOADS}"
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# Only what the game uses: no audio (miniaudio has it, M15), no camera, no
# GPU API (the render devices draw for themselves), and of the 2D renderers,
# which draw the intro movie (M33), only Vulkan's and the software one. No
# OpenGL: nothing draws with it.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_UNINSTALL OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_RENDER ON CACHE BOOL "" FORCE)
set(SDL_RENDER_D3D OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_D3D11 OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_D3D12 OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_GPU OFF CACHE BOOL "" FORCE)
set(SDL_OPENGL OFF CACHE BOOL "" FORCE)
set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_TRAY OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL3)
