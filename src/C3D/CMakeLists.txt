# The C3D library: The Collective's mesh and animation code, a static
# library linked into Engine, Render and Miles. It uses Core for memory and
# logging.
add_library(C3D STATIC
	src/C3DAnim.cpp src/C3DBone.cpp src/C3DBox3.cpp src/C3DCompQuat.cpp
	src/C3DCylinder.cpp src/C3DError.cpp src/C3DFile.cpp src/C3DFlic.cpp
	src/C3DGlobals.cpp src/C3DMan.cpp src/C3DMesh.cpp src/C3DMeshState.cpp
	src/C3DQuat.cpp src/C3DString.cpp src/C3DTrMatrix.cpp src/C3DVect2.cpp
	src/C3DVect3.cpp)
target_include_directories(C3D PUBLIC src PRIVATE ../Core/Inc)
