# The null render device: draws nothing, for headless runs (PLAN.md M13).
defiant_module(NullDrv PACKAGE NullDrv
	SOURCES Src/NullDrv.cpp
	MODULES Core Engine C3D)
