/*=============================================================================
	UnNetDrv.cpp: The network driver.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"

/*-----------------------------------------------------------------------------
	UPackageMapLevel.
-----------------------------------------------------------------------------*/

// Actors that come and go can be sent only while they have a channel.
UBOOL UPackageMapLevel::CanSerializeObject( UObject* Obj )
{
	guardSlow(UPackageMapLevel::CanSerializeObject);
	AActor* Actor = Cast<AActor>(Obj);
	if( Actor && !Actor->bStatic && !Actor->bNoDelete )
	{
		UActorChannel* Ch = Connection->ActorChannels.FindRef(Actor);
		return Ch!=NULL;
	}
	else return 1;
	unguardSlow;
}

// A reference is one bit, then a channel (an actor that comes and goes, or
// none) or an index into the package map (anything else).
UBOOL UPackageMapLevel::SerializeObject( FArchive& Ar, UClass* Class, UObject*& Object )
{
	guard(UPackageMapLevel::SerializeObject);
	DWORD Index=0;
	if( Ar.IsLoading() )
	{
		Object = NULL;
		BYTE B=0; Ar.SerializeBits( &B, 1 );
		if( B )
		{
			Ar.SerializeInt( Index, UNetConnection::MAX_CHANNELS );
			if( Index==0 )
			{
				Object = NULL;
			}
			else if
			(	!Ar.IsError()
			&&	Index>=0
			&&	Index<UNetConnection::MAX_CHANNELS
			&&	Connection->Channels[Index]
			&&	Connection->Channels[Index]->ChType==CHTYPE_Actor
			&&	!Connection->Channels[Index]->Closing )
				Object = ((UActorChannel*)Connection->Channels[Index])->GetActor();
		}
		else
		{
			Ar.SerializeInt( Index, MaxObjectIndex );
			if( !Ar.IsError() )
				Object = IndexToObject( Index, 1 );
		}
		if( Object && !Object->IsA(Class) )
		{
			debugf( TEXT("Forged object: got %s, expecting %s"), Object->GetFullName(), Class->GetFullName() );
			Object = NULL;
		}
		return 1;
	}
	else
	{
		AActor* Actor = Cast<AActor>(Object);
		if( Actor && !Actor->bStatic && !Actor->bNoDelete )
		{
			BYTE B=1; Ar.SerializeBits( &B, 1 );
			UActorChannel* Ch = Connection->ActorChannels.FindRef(Actor);
			UBOOL Mapped = 0;
			if( Ch )
			{
				Index  = Ch->ChIndex;
				Mapped = Ch->OpenAcked;
			}
			Ar.SerializeInt( Index, UNetConnection::MAX_CHANNELS );
			return Mapped;
		}
		else if( !Object || (Index=ObjectToIndex(Object))==INDEX_NONE )
		{
			BYTE B=1; Ar.SerializeBits( &B, 1 );
			Ar.SerializeInt( Index, UNetConnection::MAX_CHANNELS );
			return 1;
		}
		else
		{
			BYTE B=0; Ar.SerializeBits( &B, 1 );
			Ar.SerializeInt( Index, MaxObjectIndex );
			return 1;
		}
	}
	unguardf(( TEXT("(%s %s)"), Class->GetFullName(), Object->GetFullName() ));
}
IMPLEMENT_CLASS(UPackageMapLevel);

/*-----------------------------------------------------------------------------
	UNetDriver.
-----------------------------------------------------------------------------*/

UNetDriver::UNetDriver()
:	ClientConnections()
,	Time( 0.f )
{
	guard(UNetDriver::UNetDriver);
	RoleProperty       = FindObjectChecked<UProperty>( AActor::StaticClass(), TEXT("Role") );
	RemoteRoleProperty = FindObjectChecked<UProperty>( AActor::StaticClass(), TEXT("RemoteRole") );
	MasterMap          = new UPackageMap;
	ProfileStats       = ParseParam(appCmdLine(),TEXT("profilestats"));
	unguard;
}

void UNetDriver::StaticConstructor()
{
	guard(UNetDriver::StaticConstructor);

	new(GetClass(),TEXT("ConnectionTimeout"),    RF_Public)UFloatProperty(CPP_PROPERTY(ConnectionTimeout),     TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("InitialConnectTimeout"),RF_Public)UFloatProperty(CPP_PROPERTY(InitialConnectTimeout), TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("KeepAliveTime"),        RF_Public)UFloatProperty(CPP_PROPERTY(KeepAliveTime),         TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("RelevantTimeout"),      RF_Public)UFloatProperty(CPP_PROPERTY(RelevantTimeout),       TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("SpawnPrioritySeconds"), RF_Public)UFloatProperty(CPP_PROPERTY(SpawnPrioritySeconds),  TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("ServerTravelPause"),    RF_Public)UFloatProperty(CPP_PROPERTY(ServerTravelPause),     TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("MaxClientRate"),        RF_Public)UIntProperty  (CPP_PROPERTY(MaxClientRate),         TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("NetServerMaxTickRate"), RF_Public)UIntProperty  (CPP_PROPERTY(NetServerMaxTickRate),  TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("LanServerMaxTickRate"), RF_Public)UIntProperty  (CPP_PROPERTY(LanServerMaxTickRate),  TEXT("Client"), CPF_Config );
	new(GetClass(),TEXT("AllowDownloads"),       RF_Public)UBoolProperty (CPP_PROPERTY(AllowDownloads),        TEXT("Client"), CPF_Config );

	MaxClientRate = 25000;
	unguard;
}

void UNetDriver::AssertValid()
{
	guard(UNetDriver::AssertValid);
	unguard;
}

// Has every connection send what it holds.
void UNetDriver::TickFlush()
{
	guard(UNetDriver::TickFlush);
	if( ServerConnection )
		ServerConnection->Tick();
	for( INT i=0; i<ClientConnections.Num(); i++ )
		ClientConnections(i)->Tick();
	unguard;
}

UBOOL UNetDriver::InitConnect( FNetworkNotify* InNotify, FURL& URL, FString& Error )
{
	guard(UNetDriver::Init);
	Notify = InNotify;
	return 1;
	unguard;
}

UBOOL UNetDriver::InitListen( FNetworkNotify* InNotify, FURL& URL, FString& Error )
{
	guard(UNetDriver::Init);
	Notify = InNotify;
	return 1;
	unguard;
}

void UNetDriver::TickDispatch( FLOAT DeltaTime )
{
	guard(UNetDriver::TickDispatch);
	SendCycles=RecvCycles=0;
	Time = Time + DeltaTime;

	// Clients that have gone.
	if( !ServerConnection )
		for( INT i=ClientConnections.Num()-1; i>=0; i-- )
			if( ClientConnections(i)->State==USOCK_Closed )
				delete ClientConnections(i);
	unguard;
}

void UNetDriver::Serialize( FArchive& Ar )
{
	guard(UNetDriver::Serialize);
	Super::Serialize( Ar );
	Ar << ClientConnections << ServerConnection << MasterMap << RoleProperty << RemoteRoleProperty;
	unguard;
}

void UNetDriver::Destroy()
{
	guard(UNetDriver::Destroy);

	guard(DestroyServerConnection);
	if( ServerConnection )
		delete ServerConnection;
	unguard;

	guard(DestroyClientConnections);
	while( ClientConnections.Num() )
		delete ClientConnections( 0 );
	unguard;

	LowLevelDestroy();
	delete MasterMap;
	Super::Destroy();
	unguard;
}

UBOOL UNetDriver::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UNetDriver::Exec);
	if( ParseCommand(&Cmd,TEXT("SOCKETS")) )
	{
		// List the connections and their channels.
		Ar.Logf( TEXT("Connections:") );
		if( ServerConnection )
		{
			Ar.Logf( TEXT("   Server %s"), *ServerConnection->LowLevelDescribe() );
			for( INT i=0; i<ServerConnection->OpenChannels.Num(); i++ )
				Ar.Logf( TEXT("      Channel %i: %s"), ServerConnection->OpenChannels(i)->ChIndex, *ServerConnection->OpenChannels(i)->Describe() );
		}
		for( INT i=0; i<ClientConnections.Num(); i++ )
		{
			UNetConnection* Connection = ClientConnections(i);
			Ar.Logf( TEXT("   Client %s"), *Connection->LowLevelDescribe() );
			for( INT i=0; i<Connection->OpenChannels.Num(); i++ )
				Ar.Logf( TEXT("      Channel %i: %s"), Connection->OpenChannels(i)->ChIndex, *Connection->OpenChannels(i)->Describe() );
		}
		return 1;
	}
	else return 0;
	unguard;
}

void UNetDriver::NotifyActorDestroyed( AActor* ThisActor )
{
	guard(UNetDriver::NotifyActorDestroyed);
	for( INT i=ClientConnections.Num()-1; i>=0; i-- )
	{
		UNetConnection* Connection = ClientConnections(i);
		if( ThisActor->bNetTemporary )
			Connection->SentTemporaries.RemoveItem( ThisActor );
		UActorChannel* Channel = Connection->ActorChannels.FindRef(ThisActor);
		if( Channel )
		{
			check(Channel->OpenedLocally);
			Channel->Close();
		}
	}
	unguard;
}
IMPLEMENT_CLASS(UNetDriver);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
