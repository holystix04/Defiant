# Engine, with The Collective's game code (CTVE_*, C3DEngine.cpp).
defiant_module(Engine PACKAGE Engine
	SOURCES
		Src/AStatLog.cpp Src/C3DEngine.cpp Src/CTVE_ChainSpark.cpp
		Src/CTVE_Dialog.cpp Src/CTVE_DialogInput.cpp Src/CTVE_Document.cpp
		Src/CTVE_Hud.cpp Src/CTVE_Sparks.cpp Src/CTVE_Spline.cpp
		Src/CTVE_Weather.cpp Src/CTVEUnPath.cpp Src/CTVEUnPawn.cpp
		Src/CTVEUnPhysic.cpp Src/CTVEUnScript.cpp Src/Engine.cpp
		Src/palette.cpp Src/ULodMesh.cpp Src/UnActCol.cpp Src/UnActor.cpp
		Src/UnAudio.cpp Src/UnCamera.cpp Src/UnCamMgr.cpp Src/UnCanvas.cpp
		Src/UnCon.cpp Src/UnDynBsp.cpp Src/UnEngine.cpp Src/UnFont.cpp
		Src/UnBenchmark.cpp Src/UnFPoly.cpp Src/UnHarness.cpp Src/UnGame.cpp Src/UnIn.cpp
		Src/UnLevAct.cpp Src/UnLevel.cpp Src/UnLevTic.cpp Src/UnMesh.cpp Src/UnMetrics.cpp Src/UnSettings.cpp
		Src/UnModel.cpp Src/UnMover.cpp Src/UnParams.cpp Src/UnPawn.cpp
		Src/UnPhysic.cpp Src/UnPlayer.cpp Src/UnPrim.cpp Src/UnReach.cpp
		Src/UnRenderIterator.cpp Src/UnRoute.cpp Src/UnScript.cpp
		Src/UnScrTex.cpp Src/UnTex.cpp Src/UnTrace.cpp Src/UnURL.cpp
		Src/UnBunch.cpp Src/UnChan.cpp Src/UnConn.cpp Src/UnDemoPenLev.cpp
		Src/UnDemoRec.cpp Src/UnNetDrv.cpp Src/UnPenLev.cpp Src/UnDXT.cpp
	INCLUDES Inc ${CMAKE_SOURCE_DIR}/vendor/stb
	MODULES Core C3D
	LIBS $<$<BOOL:${WIN32}>:user32;advapi32>)
target_include_directories(Engine INTERFACE Inc)

