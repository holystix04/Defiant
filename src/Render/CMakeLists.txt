defiant_module(Render PACKAGE Render
	SOURCES
		Src/Render.cpp Src/UnLight.cpp Src/UnMeshRn.cpp Src/UnRandom.cpp
		Src/UnRender.cpp Src/UnSoftLn.cpp Src/UnSpan.cpp Src/UnSprite.cpp
		Src/UnTest.cpp
	INCLUDES Inc
	MODULES Core Engine C3D
	LIBS $<$<BOOL:${WIN32}>:user32>)
target_include_directories(Render INTERFACE Inc)
