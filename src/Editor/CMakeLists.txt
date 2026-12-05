# What the game needs of the Editor package: the native classes its maps
# and Editor.u need (src/Editor/Inc/Editor.h). UnrealEd itself is out of scope.
defiant_module(Editor PACKAGE Editor
	SOURCES Src/Editor.cpp Src/UBrushBuilder.cpp
	INCLUDES Inc
	MODULES Core Engine C3D)
