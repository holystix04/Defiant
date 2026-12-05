defiant_module(IpDrv PACKAGE IpDrv
	SOURCES
		Src/InternetLink.cpp Src/IpDrv.cpp Src/TcpLink.cpp Src/TcpNetDriver.cpp
		Src/UdpLink.cpp Src/MasterServerCommandlet.cpp Src/UnSocket.cpp
		Src/UpdateServerCommandlet.cpp
	INCLUDES Inc
	MODULES Core Engine C3D
	LIBS $<$<BOOL:${WIN32}>:ws2_32>)
