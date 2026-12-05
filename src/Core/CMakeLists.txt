defiant_module(Core PACKAGE Core
	SOURCES
		Src/Core.cpp Src/FFileManagerStd.cpp Src/UExporter.cpp Src/UFactory.cpp Src/UnAnsi.cpp
		Src/UnBits.cpp Src/UnCache.cpp Src/UnClass.cpp Src/UnCoreNet.cpp
		Src/UnCorSc.cpp Src/UnMath.cpp Src/UnMem.cpp Src/UnMisc.cpp
		Src/UnName.cpp Src/UnObj.cpp Src/UnPlatform.cpp Src/UnProp.cpp
		Src/UnUtf8.cpp $<IF:$<BOOL:${WIN32}>,Src/UnWindows.cpp,Src/UnUnix.cpp>
	INCLUDES Inc
	MODULES SDL3::SDL3-static
	LIBS $<$<BOOL:${WIN32}>:advapi32>)
target_include_directories(Core INTERFACE Inc)
