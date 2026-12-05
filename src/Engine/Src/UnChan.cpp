/*=============================================================================
	UnChan.cpp: The channels of a network connection.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"


/*-----------------------------------------------------------------------------
	UChannel.
-----------------------------------------------------------------------------*/

UChannel::UChannel()
{}

void UChannel::Init( UNetConnection* InConnection, INT InChIndex, INT InOpenedLocally )
{
	guard(UChannel::UChannel);
	Connection    = InConnection;
	ChIndex       = InChIndex;
	OpenedLocally = InOpenedLocally;
	OpenPacketId  = INDEX_NONE;
	NegotiatedVer = InConnection->NegotiatedVer;
	unguard;
}

// Where the connection itself goes away, it destroys its channels.
INT UChannel::RouteDestroy()
{
	guard(UChannel::RouteDestroy);
	if( Connection && (Connection->GetFlags() & RF_Unreachable) )
	{
		ClearFlags( RF_Destroyed );
		if( Connection->ConditionalDestroy() )
			return 1;
		SetFlags( RF_Destroyed );
	}
	return 0;
	unguard;
}

void UChannel::SetClosingFlag()
{
	guard(UChannel::SetClosingFlag);
	Closing = 1;
	unguard;
}

// Tells the other side to close; its ack then closes this one.
void UChannel::Close()
{
	guard(UChannel::Close);
	check(Connection->Channels[ChIndex]==this);
	if
	(	!Closing
	&&	(Connection->State==USOCK_Open || Connection->State==USOCK_Pending) )
	{
		FOutBunch CloseBunch( this, 1 );
		check(!CloseBunch.IsError());
		check(CloseBunch.bClose);
		CloseBunch.bReliable = 1;
		SendBunch( &CloseBunch, 0 );
	}
	unguard;
}

void UChannel::Destroy()
{
	guard(UChannel::Destroy);
	check(Connection);
	check(Connection->Channels[ChIndex]==this);

	// The bunches still queued.
	for( FOutBunch* Out=OutRec, *NextOut; Out; Out=NextOut )
		{NextOut = Out->Next; delete Out;}
	for( FInBunch* In=InRec, *NextIn; In; In=NextIn )
		{NextIn = In->Next; delete In;}

	// Leave the connection.
	verify(Connection->OpenChannels.RemoveItem(this)==1);
	Connection->Channels[ChIndex] = NULL;
	Connection                    = NULL;

	Super::Destroy();
	unguard;
}

// Acknowledged bunches leave the queue in sequence.
void UChannel::ReceivedAcks()
{
	guard(UChannel::ReceivedAcks);
	check(Connection->Channels[ChIndex]==this);
	for( FOutBunch* Out=OutRec; Out && Out->Next; Out=Out->Next )
		check(Out->Next->ChSequence>Out->ChSequence);

	UBOOL DoClose = 0;
	while( OutRec && OutRec->ReceivedAck )
	{
		DoClose |= OutRec->bClose;
		FOutBunch* Release = OutRec;
		OutRec = OutRec->Next;
		delete Release;
		NumOutRec--;
	}

	// Once a close is acknowledged, the channel is done.
	if( DoClose || (OpenTemporary && OpenAcked) )
	{
		check(!OutRec);
		delete this;
	}
	unguard;
}

// How much data still fits into this packet.
INT UChannel::MaxSendBytes()
{
	guard(UChannel::MaxSendBytes);
	INT ResultBits
	=	Connection->MaxPacket*8
	-	(Connection->Out.GetNumBits() ? 0 : MAX_PACKET_HEADER_BITS)
	-	Connection->Out.GetNumBits()
	-	MAX_PACKET_TRAILER_BITS
	-	MAX_BUNCH_HEADER_BITS;
	return Max( 0, ResultBits/8 );
	unguard;
}

// Until the control channel is open, sends its bunches again and again.
void UChannel::Tick()
{
	guard(UChannel::Tick);
	check(Connection->Channels[ChIndex]==this);
	if( ChIndex==0 && !OpenAcked )
	{
		for( FOutBunch* Out=OutRec; Out; Out=Out->Next )
		{
			if( !Out->ReceivedAck )
			{
				FTime Wait = Connection->Driver->Time-Out->Time;
				checkSlow(Wait>=0.f);
				if( Wait>1.0 )
				{
					debugfSlow( NAME_DevNetTraffic, TEXT("Channel %i ack timeout; resending %i..."), ChIndex, Out->ChSequence );
					check(Out->bReliable);
					Connection->SendRawBunch( *Out, 0 );
				}
			}
		}
	}
	unguard;
}

void UChannel::AssertInSequenced()
{
	guard(UChannel::AssertInSequenced);
	for( FInBunch* In=InRec; In && In->Next; In=In->Next )
		check(In->Next->ChSequence>In->ChSequence);
	unguard;
}

// Takes the next bunch; tells whether the channel is gone.
UBOOL UChannel::ReceivedSequencedBunch( FInBunch& Bunch )
{
	guard(UChannel::ReceivedSequencedBunch);
	if( Bunch.bReliable )
		Connection->InReliable[ChIndex] = Bunch.ChSequence;
	if( !Closing )
		ReceivedBunch( Bunch );
	if( Bunch.bClose )
	{
		if( InRec )
			appErrorfSlow( TEXT("Close Anomaly %i / %i"), Bunch.ChSequence, InRec->ChSequence );
		debugfSlow( NAME_DevNetTraffic, TEXT("      Channel %i got close-notify"), ChIndex );
		delete this;
		return 1;
	}
	return 0;
	unguard;
}


// Takes a bunch, or keeps it until those before it have arrived.
void UChannel::ReceivedRawBunch( FInBunch& Bunch )
{
	guard(UChannel::ReceivedRawBunch);
	check(Connection->Channels[ChIndex]==this);
	if
	(	Bunch.bReliable
	&&	Bunch.ChSequence!=Connection->InReliable[ChIndex]+1 )
	{
		guard(QueueIt);
		checkSlow(!Bunch.bOpen);
		check(Bunch.ChSequence>Connection->InReliable[ChIndex]);

		// The queue is in sequence.
		debugfSlow( NAME_DevNetTraffic, TEXT("      Queuing bunch with unreceived dependency") );
		FInBunch** InPtr;
		for( InPtr=&InRec; *InPtr; InPtr=&(*InPtr)->Next )
		{
			if( Bunch.ChSequence==(*InPtr)->ChSequence )
			{
				// It's there already.
				return;
			}
			else if( Bunch.ChSequence<(*InPtr)->ChSequence )
			{
				break;
			}
		}
		FInBunch* New = new(TEXT("FInBunch"))FInBunch(Bunch);
		New->Next     = *InPtr;
		*InPtr        = New;
		NumInRec++;
		check(NumInRec<=RELIABLE_BUFFER);
		AssertInSequenced();
		unguard;
	}
	else
	{
		guard(Direct);
		UBOOL Deleted = ReceivedSequencedBunch( Bunch );
		if( Deleted )
			return;
		unguard;

		// Those that were waiting for it.
		guard(ReleaseQueued);
		while( InRec )
		{
			if( InRec->ChSequence!=Connection->InReliable[ChIndex]+1 )
				break;
			debugfSlow( NAME_DevNetTraffic, TEXT("      Unleashing queued bunch") );
			FInBunch* Release = InRec;
			InRec = InRec->Next;
			NumInRec--;
			UBOOL Deleted = ReceivedSequencedBunch( *Release );
			delete Release;
			if( Deleted )
				return;
			AssertInSequenced();
		}
		unguard;
	}
	unguard;
}

// Sends a bunch, merged with the one before it if possible, and keeps a
// reliable one until it's acknowledged.
INT UChannel::SendBunch( FOutBunch* Bunch, UBOOL Merge )
{
	guard(UChannel::SendBunch);
	check(!Closing);
	check(Connection->Channels[ChIndex]==this);
	check(!Bunch->IsError());

	// The first bunch opens the channel.
	if( OpenPacketId==INDEX_NONE && OpenedLocally )
	{
		Bunch->bOpen  = 1;
		OpenTemporary = !Bunch->bReliable;
	}

	// A temporary channel never sends anything reliable.
	if( OpenTemporary )
		check(!Bunch->bReliable);

	FOutBunch* OutBunch = NULL;
	if
	(	Merge
	&&	Connection->LastOut.ChIndex==Bunch->ChIndex
	&&	Connection->AllowMerge
	&&	Connection->LastEnd.GetNumBits()
	&&	Connection->LastEnd.GetNumBits()==Connection->Out.GetNumBits()
	&&	Connection->Out.GetNumBytes()+Bunch->GetNumBytes()+((INT)MAX_BUNCH_HEADER_BITS+MAX_PACKET_TRAILER_BITS+7)/8<=Connection->MaxPacket )
	{
		check(!Connection->LastOut.IsError());
		Connection->LastOut.SerializeBits( Bunch->GetData(), Bunch->GetNumBits() );
		Connection->LastOut.bReliable |= Bunch->bReliable;
		Connection->LastOut.bOpen     |= Bunch->bOpen;
		Connection->LastOut.bClose    |= Bunch->bClose;
		OutBunch                       = Connection->LastOutBunch;
		Bunch                          = &Connection->LastOut;
		check(!Bunch->IsError());
		Connection->LastStart.Pop( Connection->Out );
		Connection->OutBunAcc--;
	}
	else Merge=0;

	if( Bunch->bReliable )
	{
		if( OutBunch==NULL )
		{
			check(NumOutRec<RELIABLE_BUFFER-1+Bunch->bClose);
			Bunch->Next	= NULL;
			Bunch->ChSequence = ++Connection->OutReliable[ChIndex];
			NumOutRec++;
			OutBunch = new(TEXT("FOutBunch"))FOutBunch(*Bunch);
			FOutBunch** OutLink;
			for( OutLink=&OutRec; *OutLink; OutLink=&(*OutLink)->Next );
			*OutLink = OutBunch;
		}
		else
		{
			Bunch->Next = OutBunch->Next;
			*OutBunch = *Bunch;
		}
		Connection->LastOutBunch = OutBunch;
	}
	else
	{
		OutBunch = Bunch;
		Connection->LastOutBunch = NULL;
	}

	OutBunch->ReceivedAck = 0;
	INT PacketId = Connection->SendRawBunch( *OutBunch, 1 );
	if( OpenPacketId==INDEX_NONE && OpenedLocally )
		OpenPacketId = PacketId;
	if( OutBunch->bClose )
		SetClosingFlag();

	// For merging the next one.
	Connection->LastOut = *OutBunch;
	Connection->LastEnd	= FBitWriterMark(Connection->Out);

	return PacketId;
	unguard;
}

FString UChannel::Describe()
{
	guard(UChannel::Describe);
	return FString(TEXT("State=")) + (Closing ? TEXT("closing") : TEXT("open") );
	unguard;
}

INT UChannel::IsNetReady( UBOOL Saturate )
{
	guard(UChannel::IsNetReady);
	if( NumOutRec>=RELIABLE_BUFFER-1 )
		return 0;
	return Connection->IsNetReady( Saturate );
	unguard;
}

UBOOL UChannel::IsKnownChannelType( INT Type )
{
	guard(UChannel::IsKnownChannelType);
	return Type>=0 && Type<CHTYPE_MAX && ChannelClasses[Type];
	unguard;
}

// Sends the lost packet's reliable bunches again.
void UChannel::ReceivedNak( INT NakPacketId )
{
	guard(UChannel::ReceivedNak);
	for( FOutBunch* Out=OutRec; Out; Out=Out->Next )
	{
		if( Out->PacketId==NakPacketId && !Out->ReceivedAck )
		{
			check(Out->bReliable);
			debugfSlow( NAME_DevNetTraffic, TEXT("      Channel %i nak; resending %i..."), Out->ChIndex, Out->ChSequence );
			Connection->SendRawBunch( *Out, 0 );
		}
	}
	unguard;
}

UClass* UChannel::ChannelClasses[CHTYPE_MAX]={0,0,0,0,0,0,0,0};
IMPLEMENT_CLASS(UChannel);

/*-----------------------------------------------------------------------------
	UControlChannel.
-----------------------------------------------------------------------------*/

UControlChannel::UControlChannel()
{}

void UControlChannel::Init( UNetConnection* InConnection, INT InChannelIndex, INT InOpenedLocally )
{
	guard(UControlChannel::UControlChannel);
	Super::Init( InConnection, InChannelIndex, InOpenedLocally );
	unguard;
}

void UControlChannel::Destroy()
{
	guard(UControlChannel::Destroy);
	check(Connection);
	if( RouteDestroy() )
		return;
	check(Connection->Channels[ChIndex]==this);
	Super::Destroy();
	unguard;
}

// A bunch holds one string or more.
void UControlChannel::ReceivedBunch( FInBunch& Bunch )
{
	guard(UControlChannel::ReceivedBunch);
	check(!Closing);
	for( ; ; )
	{
		FString Text;
		Bunch << Text;
		if( Bunch.IsError() )
			break;
		Connection->Driver->Notify->NotifyReceivedText( Connection, *Text );
	}
	unguard;
}

void UControlChannel::Serialize( const TCHAR* Data, EName MsgType )
{
	guard(UControlChannel::Serialize);
	FOutBunch Bunch( this, 0 );
	Bunch.bReliable = 1;
	FString Text=Data;
	Bunch << Text;
	if( !Bunch.IsError() )
	{
		SendBunch( &Bunch, 1 );
	}
	else
	{
		debugf( NAME_DevNet, TEXT("Control channel bunch overflowed") );
	}
	unguard;
}

FString UControlChannel::Describe()
{
	guard(UControlChannel::Describe);
	return FString(TEXT("Text ")) + UChannel::Describe();
	unguard;
}
IMPLEMENT_CLASS(UControlChannel);

/*-----------------------------------------------------------------------------
	UActorChannel.
-----------------------------------------------------------------------------*/

UActorChannel::UActorChannel()
{}

void UActorChannel::Init( UNetConnection* InConnection, INT InChannelIndex, INT InOpenedLocally )
{
	guard(UActorChannel::UActorChannel);
	Super::Init( InConnection, InChannelIndex, InOpenedLocally );
	Level			= Connection->Driver->Notify->NotifyGetLevel();
	RelevantTime	= Connection->Driver->Time;
	LastUpdateTime	= Connection->Driver->Time - Connection->Driver->SpawnPrioritySeconds;
	unguard;
}

void UActorChannel::SetClosingFlag()
{
	guard(UActorChannel::SetClosingFlag);
	if( Actor )
		Connection->ActorChannels.Remove( Actor );
	UChannel::SetClosingFlag();
	unguard;
}

void UActorChannel::Close()
{
	guard(UActorChannel::Close);
	UChannel::Close();
	Actor = NULL;
	unguard;
}

void UActorChannel::Tick()
{
	guard(UActorChannel::Tick);
	UChannel::Tick();
	unguard;
}

void UActorChannel::Destroy()
{
	guard(UActorChannel::Destroy);
	check(Connection);
	if( RouteDestroy() )
		return;
	check(Connection->Channels[ChIndex]==this);

	// Forget the actor.
	SetClosingFlag();
	if( Recent.Num() )
	{
		check(ActorClass);
		UObject::ExitProperties( &Recent(0), ActorClass );
	}

	guard(DestroyChannelActor);
	if( Connection->Driver->ServerConnection )
	{
		// On a client the actor goes, too.
		check(!Actor || Actor->IsValid());
		check(Level);
		check(Level->IsValid());
		check(Connection);
		check(Connection->IsValid());
		check(Connection->Driver);
		check(Connection->Driver->IsValid());
		if( Actor && !Actor->bNetTemporary )
			Actor->GetLevel()->DestroyActor( Actor, 1 );
	}
	else if( Actor && !OpenAcked )
	{
		// A temporary actor that got lost will be sent again.
		Connection->SentTemporaries.RemoveItem( Actor );
	}
	unguard;

	Super::Destroy();
	unguard;
}

// The properties in a lost packet are to be sent again.
void UActorChannel::ReceivedNak( INT NakPacketId )
{
	guard(UActorChannel::ReceivedNak);
	UChannel::ReceivedNak(NakPacketId);
	if( ActorClass )
		for( INT i=Retirement.Num()-1; i>=0; i-- )
			if( Retirement(i).OutPacketId==NakPacketId && !Retirement(i).Reliable )
				Dirty.AddUniqueItem(i);
	unguard;
}

void UActorChannel::SetChannelActor( AActor* InActor )
{
	guard(UActorChannel::SetChannelActor);
	check(!Closing);
	check(Actor==NULL);

	Actor                      = InActor;
	ActorClass                 = Actor->GetClass();
	FClassNetCache* ClassCache = Connection->PackageMap->GetClassNetCache( ActorClass );
	Connection->ActorChannels.Set( Actor, this );
	RepEval.AddZeroed( ClassCache->GetRepConditionCount() );

	if( !InActor->bNetTemporary )
	{
		// What was sent last starts with the defaults.
		INT Size = ActorClass->Defaults.Num();
		Recent.Add( Size );
		UObject::InitProperties( &Recent(0), Size, ActorClass, NULL, 0 );

		// Config properties may differ on the other side: clear them, so they
		// will be sent.
		for( UProperty* It=ActorClass->ConfigLink; It; It=It->ConfigLinkNext )
		{
			if( It->PropertyFlags & CPF_NeedCtorLink )
				It->DestroyValue( &Recent(It->Offset) );
			UBoolProperty* BoolProperty = Cast<UBoolProperty>(It);
			if( !BoolProperty )
				appMemzero( &Recent(It->Offset), It->GetSize() );
			else
				*(DWORD*)&Recent(It->Offset) &= ~BoolProperty->BitMask;
		}
	}

	Retirement.Empty( ActorClass->ClassReps.Num() );
	while( Retirement.Num()<ActorClass->ClassReps.Num() )
		new(Retirement)FPropertyRetirement;
	unguard;
}

// A bunch holds properties and function calls of the actor; the first one
// also tells which actor it is.
void UActorChannel::ReceivedBunch( FInBunch& Bunch )
{
	guard(UActorChannel::ReceivedBunch);
	check(!Closing);

	FClassNetCache* ClassCache = NULL;
	if( Actor==NULL )
	{
		guard(InitialClientActor);
		if( !Bunch.bOpen )
			appErrorf( TEXT("New actor channel received non-open packet: %i/%i/%i"), Bunch.bOpen, Bunch.bClose, Bunch.bReliable );

		UObject* Object;
		Bunch << Object;
		AActor* InActor = Cast<AActor>( Object );
		if( InActor==NULL )
		{
			// Not a static one: spawn it.
			UClass* ActorClass = Cast<UClass>( Object );
			check(ActorClass);
			check(ActorClass->IsChildOf(AActor::StaticClass()));
			FVector Location;
			Bunch << Location;
			InActor = Level->SpawnActor( ActorClass, NAME_None, NULL, NULL, Location, FRotator(0,0,0), NULL, 1, 1 );
			check(InActor);
		}
		debugfSlow( NAME_DevNetTraffic, TEXT("      Spawn %s:"), InActor->GetFullName() );
		SetChannelActor( InActor );
		unguard;
	}
	else debugfSlow( NAME_DevNetTraffic, TEXT("      Actor %s:"), Actor->GetFullName() );
	ClassCache = Connection->PackageMap->GetClassNetCache(ActorClass);

	// Does it belong to this connection's player?
	guard(SetNetMode);
	Actor->bNetOwner = 0;
	APlayerPawn* Top = Cast<APlayerPawn>( Actor->GetTopOwner() );
	UPlayer* Player = Top ? Top->Player : NULL;
	if( Connection->Driver->ServerConnection )
	{
		if( Player && Player->IsA( UViewport::StaticClass() ) )
			Actor->bNetOwner = 1;
	}
	else
	{
		if( Player==Connection )
			Actor->bNetOwner = 1;
	}
	unguard;

	guard(HandleStream);
	INT             RepIndex   = Bunch.ReadInt( ClassCache->GetMaxIndex() );
	FFieldNetCache* FieldCache = Bunch.IsError() ? NULL : ClassCache->GetFromIndex( RepIndex );
	while( FieldCache )
	{
		Actor->PreNetReceive();

		guard(Properties);
		UProperty* It;
		while( FieldCache && (It=Cast<UProperty>(FieldCache->Field))!=NULL )
		{
			BYTE Element=0;
			if( It->ArrayDim != 1 )
				Bunch << Element;
			BYTE* DestActor  = (BYTE*)Actor;
			BYTE* DestRecent = Recent.Num() ? &Recent(0) : NULL;

			// The server takes only what the client is meant to send.
			if( !Connection->Driver->ServerConnection )
			{
				guard(EvalPropertyCondition);
				Exchange(Actor->Role,Actor->RemoteRole);
				DWORD Val=0;
				FFrame( Actor, It->GetOwnerClass(), It->RepOffset, NULL ).Step( Actor, &Val );
				Exchange(Actor->Role,Actor->RemoteRole);
				if( !Val || !Actor->bNetOwner )
				{
					debugfSlow( NAME_DevNet, TEXT("Received unwanted property value %s in %s"), It->GetName(), Actor->GetFullName() );
					DestActor  = NULL;
					DestRecent = NULL;
				}
				unguard;
			}

			// Later values win.
			FPropertyRetirement& Retire = Retirement( It->RepIndex + Element );
			if( Bunch.PacketId>=Retire.InPacketId )
			{
				Retire.InPacketId = Bunch.PacketId;
			}
			else
			{
				debugfSlow( NAME_DevNet, TEXT("Received out-of-date %s"), It->GetName() );
				DestActor  = NULL;
				DestRecent = NULL;
			}

			guard(ReceiveProperty);
			FMemMark Mark(GMem);
			INT   Offset = It->Offset + Element*It->ElementSize;
			BYTE* Data   = DestActor ? (DestActor + Offset) : NewZeroed<BYTE>(GMem,It->ElementSize);
			It->NetSerializeItem( Bunch, Connection->PackageMap, Data );
			if( DestRecent )
				It->CopySingleValue( DestRecent + Offset, Data );
			Mark.Pop();
			unguard;

			debugfSlow( NAME_DevNetTraffic, TEXT("         %s"), It->GetName() );
			RepIndex   = Bunch.ReadInt( ClassCache->GetMaxIndex() );
			FieldCache = Bunch.IsError() ? NULL : ClassCache->GetFromIndex( RepIndex );
		}
		unguard;

		Actor->PostNetReceive();

		if( FieldCache && Cast<UFunction>(FieldCache->Field) )
		{
			guard(RemoteCall);
			FName Message = FieldCache->Field->GetFName();
			UFunction* Function = Actor->FindFunction( Message );
			check(Function);

			// The server runs only what the client is meant to call.
			UBOOL Ignore=0;
			UFunction* Test;
			for( Test=Function; Test->GetSuperFunction(); Test=Test->GetSuperFunction() );
			if( !Connection->Driver->ServerConnection )
			{
				guard(EvalRPCCondition);
				Exchange(Actor->Role,Actor->RemoteRole);
				DWORD Val=0;
				FFrame( Actor, Test->GetOwnerClass(), Test->RepOffset, NULL ).Step( Actor, &Val );
				Exchange(Actor->Role,Actor->RemoteRole);
				if( !Val || !Actor->bNetOwner )
				{
					debugf( NAME_DevNet, TEXT("Received unwanted function %s in %s"), *Message, Actor->GetFullName() );
					Ignore = 1;
				}
				unguard;
			}
			debugfSlow( NAME_DevNetTraffic, TEXT("      Received RPC: %s"), *Message );

			// The parameters.
			FMemMark Mark(GMem);
			BYTE* Parms = new(GMem,MEM_Zeroed,Function->ParmsSize)BYTE;
			for( TFieldIterator<UProperty> It(Function); It && (It->PropertyFlags & (CPF_Parm|CPF_ReturnParm))==CPF_Parm; ++It )
				if( Connection->PackageMap->ObjectToIndex(*It)!=INDEX_NONE )
					if( It->IsA(UBoolProperty::StaticClass()) || Bunch.ReadBit() )
						It->NetSerializeItem(Bunch,Connection->PackageMap,Parms+It->Offset);

			if( !Ignore )
			{
				Actor->bClientDemoNetFunc = 1;
				Actor->ProcessEvent( Function, Parms );
			}

			{for( UProperty* Destruct=Function->ConstructorLink; Destruct; Destruct=Destruct->ConstructorLinkNext )
				if( Destruct->Offset < Function->ParmsSize )
					Destruct->DestroyValue( Parms + Destruct->Offset );}
			Mark.Pop();

			RepIndex   = Bunch.ReadInt( ClassCache->GetMaxIndex() );
			FieldCache = Bunch.IsError() ? NULL : ClassCache->GetFromIndex( RepIndex );
			unguard;
		}
		else if( FieldCache )
		{
			appErrorfSlow( TEXT("Invalid replicated field %i in %s"), RepIndex, Actor->GetFullName() );
			return;
		}
	}
	unguard;

	// The client's own player: the connection is now open.
	if
	(	Connection->Driver
	&&	Connection == Connection->Driver->ServerConnection
	&&	Connection->State==USOCK_Pending
	&&	Actor->bNetOwner
	&&	Actor->IsA(APlayerPawn::StaticClass()) )
	{
		Connection->HandleClientPlayer( CastChecked<APlayerPawn>(Actor) );
	}
	unguardf(( TEXT("(Actor %s)"), Actor ? Actor->GetName() : TEXT("None") ));
}

// Sends what has changed.
void UActorChannel::ReplicateActor()
{
	guard(UActorChannel::ReplicateActor);
	check(Actor);
	check(!Closing);

	// Nothing goes out while the channel is saturated.
	FOutBunch Bunch( this, 0 );
	if( Bunch.IsError() )
		return;

	guard(SetupInitial);
	if( OpenPacketId!=INDEX_NONE )
	{
		Actor->bNetInitial = 0;
		if( !SpawnAcked && OpenAcked )
		{
			// What was sent unreliably before the spawn was acknowledged may
			// have been lost.
			SpawnAcked = 1;
			for( INT i=Retirement.Num()-1; i>=0; i-- )
				if( Retirement(i).OutPacketId!=INDEX_NONE && !Retirement(i).Reliable )
					Dirty.AddUniqueItem(i);
		}
	}
	else
	{
		Actor->bNetInitial = 1;
		Bunch.bClose    =  Actor->bNetTemporary;
		Bunch.bReliable = !Actor->bNetTemporary;
	}
	unguard;

	FClassNetCache* ClassCache = Connection->PackageMap->GetClassNetCache(Actor->GetClass());
	check(ClassCache);

	// Does it belong to this connection's player?
	Actor->bNetOwner = 0;
	AActor* Top;
	for( Top=Actor; Top->Owner; Top=Top->Owner );
	UPlayer* Player = Top->IsA(APlayerPawn::StaticClass()) ? ((APlayerPawn*)Top)->Player : NULL;
	UBOOL bRecordingDemo = Connection->Driver->IsA( UDemoRecDriver::StaticClass() );
	UBOOL bClientDemo = bRecordingDemo && Actor->Level->NetMode == NM_Client;
	if( bRecordingDemo )
		Actor->bNetOwner = bClientDemo ? (Player && Cast<UViewport>(Player)!=NULL) : 1;
	else
		Actor->bNetOwner = Connection->Driver->ServerConnection ? Cast<UViewport>(Player)!=NULL : Player==Connection;

	// The first time, say which actor it is.
	if( Actor->bNetInitial && OpenedLocally )
	{
		guard(SendInitialActorData);
		if( Actor->bStatic || Actor->bNoDelete )
		{
			Bunch << Actor;
		}
		else
		{
			Bunch << ActorClass << Actor->Location;
			if( Recent.Num() )
				((AActor*)&Recent(0))->Location = Actor->Location;
		}
		unguard;
	}

	// Only its owner may control it.
	BYTE ActualRemoteRole=Actor->RemoteRole;
	if( Actor->RemoteRole==ROLE_AutonomousProxy && ((Actor->Instigator && !Actor->Instigator->bNetOwner && !Actor->bNetOwner) || bRecordingDemo) )
		Actor->RemoteRole=ROLE_SimulatedProxy;
	Actor->bSimulatedPawn = Actor->bIsPawn && Actor->RemoteRole==ROLE_SimulatedProxy;

	FMemMark Mark(GMem);
	appMemzero( &RepEval(0), RepEval.Num() );
	INT* Reps = New<INT>( GMem, Retirement.Num() ), *LastRep;
	UBOOL		FilledUp = 0;

	guard(FigureOutWhatNeedsReplicating);
	BYTE*   CompareBin = Recent.Num() ? &Recent(0) : &ActorClass->Defaults(0);
	INT     iCount     = ClassCache->RepProperties.Num();
	LastRep            = Actor->GetOptimizedRepList( CompareBin, &Retirement(0), Reps, Connection->PackageMap );
	for( INT iField=0; iField<iCount; iField++  )
	{
		FFieldNetCache* FieldCache = ClassCache->RepProperties(iField);
		UProperty* It = CastChecked<UProperty>(FieldCache->Field);
		BYTE& Eval = RepEval(FieldCache->ConditionIndex);
		if( Eval!=2 )
		{
			UObjectProperty* Op = Cast<UObjectProperty>(It);
			for( INT Index=0; Index<It->ArrayDim; Index++ )
			{
				// An object the other side cannot see counts as none.
				INT Offset = It->Offset + Index*It->ElementSize;
				BYTE* Src = (BYTE*)Actor + Offset;
				if( Op && !Connection->PackageMap->CanSerializeObject(*(UObject**)Src) )
				{
					Src = NULL;
				}
				if( !It->Identical(CompareBin+Offset,Src) )
				{
					// The script decides, once per condition.
					if( !(Eval & 2) )
					{
						DWORD Val=0;
						FFrame( Actor, It->RepOwner->GetOwnerClass(), It->RepOwner->RepOffset, NULL ).Step( Actor, &Val );
						Eval = Val | 2;
					}
					if( Eval & 1 )
						*LastRep++ = It->RepIndex+Index;
				}
			}
		}
	}
	check(!Bunch.IsError());
	unguard;

	guard(AddDirtyProperties);
	for( INT i=Dirty.Num()-1; i>=0; i-- )
	{
		INT D=Dirty(i);
		INT* R;
		for( R=Reps; R<LastRep; R++ )
			if( *R==D )
				break;
		if( R==LastRep )
			*LastRep++=D;
	}
	unguard;

	guard(ReplicateThem);
	for( INT* iPtr=Reps; iPtr<LastRep; iPtr++ )
	{
		FRepRecord* Rep    = &ActorClass->ClassReps(*iPtr);
		UProperty*	It     = Rep->Property;
		INT         Index  = Rep->Index;
		INT         Offset = It->Offset + Index*It->ElementSize;

		// The other side's role is this side's remote role.
		FFieldNetCache* FieldCache
		=	It->GetFName()==NAME_Role
		?	ClassCache->GetFromField(Connection->Driver->RemoteRoleProperty)
		:	It->GetFName()==NAME_RemoteRole
		?	ClassCache->GetFromField(Connection->Driver->RoleProperty)
		:	ClassCache->GetFromField(It);
		check(FieldCache);

		Bunch.WriteInt( FieldCache->FieldNetIndex, ClassCache->GetMaxIndex() );
		if( It->ArrayDim != 1 )
		{
			BYTE Element = Index;
			Bunch << Element;
		}

		FBitWriterMark Mark( Bunch );
		UBOOL Mapped = It->NetSerializeItem( Bunch, Connection->PackageMap, (BYTE*)Actor + Offset );
		if( !Bunch.IsError() )
		{
			if( Recent.Num() )
			{
				if( Mapped )
					It->CopySingleValue( &Recent(Offset), (BYTE*)Actor + Offset );
				else
					appMemzero( &Recent(Offset), It->ElementSize );
			}
			Actor->GetLevel()->NumReps++;
		}
		else
		{
			// That is as much as fits.
			Mark.Pop( Bunch );
			LastRep  = iPtr;
			FilledUp = 1;
			break;
		}
	}
	unguard;

	if( Bunch.GetNumBits() )
	{
		guard(DoSendBunch);
		INT PacketId = SendBunch( &Bunch, 1 );
		for( INT* Rep=Reps; Rep<LastRep; Rep++ )
		{
			Dirty.RemoveItem(*Rep);
			FPropertyRetirement& Retire = Retirement(*Rep);
			Retire.OutPacketId = PacketId;
			Retire.Reliable    = Bunch.bReliable;
		}
		if( Actor->bNetTemporary )
		{
			Connection->SentTemporaries.AddItem( Actor );
		}
		unguard;
	}
	if( !FilledUp )
		LastUpdateTime = Connection->Driver->Time;

	Actor->bNetOwner  = 0;
	Actor->RemoteRole = ActualRemoteRole;
	Mark.Pop();
	unguard;
}

FString UActorChannel::Describe()
{
	guard(UActorChannel::Describe);
	if( Closing || !Actor )
		return FString(TEXT("Actor=None ")) + UChannel::Describe();
	else
		return FString::Printf(TEXT("Actor=%s (Role=%i RemoteRole=%i) "), Actor->GetFullName(), Actor->Role, Actor->RemoteRole) + UChannel::Describe();
	unguard;
}
IMPLEMENT_CLASS(UActorChannel);

/*-----------------------------------------------------------------------------
	UFileChannel.
-----------------------------------------------------------------------------*/

UFileChannel::UFileChannel()
{}

void UFileChannel::Init( UNetConnection* InConnection, INT InChannelIndex, INT InOpenedLocally )
{
	guard(UFileChannel::UFileChannel);
	Super::Init( InConnection, InChannelIndex, InOpenedLocally );
	FileAr       = NULL;
	Transfered   = 0;
	PackageIndex = INDEX_NONE;
	unguard;
}

// Takes a part of the file, or the request for one.
void UFileChannel::ReceivedBunch( FInBunch& Bunch )
{
	guard(UFileChannel::ReceivedBunch);
	check(!Closing);
	if( OpenedLocally )
	{
		FPackageInfo& Info = Connection->PackageMap->List( PackageIndex );
		if( Transfered==0 )
		{
			// The file begins.
			debugf( NAME_DevNet, TEXT("Receiving package '%s'"), Info.Parent->GetName() );
			GFileManager->MakeDirectory( *GSys->CachePath, 0 );
			appCreateTempFilename( *GSys->CachePath, Filename );
			FileAr = GFileManager->CreateFileWriter( Filename );
		}
		if( !FileAr )
		{
			appSprintf( Error, LocalizeError(TEXT("NetOpen"),GPackage) );
			Close();
			return;
		}
		FileAr->Serialize( Bunch.GetData(), Bunch.GetNumBytes() );
		if( FileAr->IsError() )
		{
			appSprintf( Error, LocalizeError(TEXT("NetWrite"),GPackage), Filename );
			Close();
			return;
		}
		Transfered += Bunch.GetNumBytes();

		// Show how far it is.
		TCHAR Msg1[256], Msg2[256];
		appSprintf( Msg1, LocalizeProgress(TEXT("ReceiveFile"),GPackage), PrettyFilename );
		appSprintf( Msg2, LocalizeProgress(TEXT("ReceiveSize"),GPackage), Info.FileSize/1024, 100.f*Transfered/Info.FileSize );
		Connection->Driver->Notify->NotifyProgress( Msg1, Msg2, 4.f );
	}
	else
	{
		FGuid Guid;
		Bunch << Guid;
		if( !Bunch.IsError() )
		{
			for( INT i=0; i<Connection->PackageMap->List.Num(); i++ )
			{
				FPackageInfo& Info = Connection->PackageMap->List(i);
				if( Info.Guid==Guid && Info.URL!=TEXT("") )
				{
					appStrncpy( Filename, *Info.URL, ARRAY_COUNT(Filename) );
					if( Connection->Driver->Notify->NotifySendingFile( Connection, Guid ) )
					{
						check(Info.Linker);
						FileAr = GFileManager->CreateFileReader( *Info.URL );
						if( FileAr )
						{
							debugf( NAME_DevNet, LocalizeProgress(TEXT("NetSend"),GPackage), Filename );
							PackageIndex = i;
							return;
						}
					}
				}
			}
		}

		// Refused.
		debugf( NAME_DevNet, LocalizeError(TEXT("NetInvalid"),GPackage) );
		FOutBunch Bunch( this, 1 );
		SendBunch( &Bunch, 0 );
	}
	unguard;
}

// Sends as much of the file as the line takes.
void UFileChannel::Tick()
{
	guard(UFileChannel::Tick);
	UChannel::Tick();
	Connection->TimeSensitive = 1;
	INT Size;
	while( FileAr && !OpenedLocally && IsNetReady(1) && (Size=MaxSendBytes())!=0 )
	{
		INT Remaining = Connection->PackageMap->List(PackageIndex).FileSize-Transfered;
		FOutBunch Bunch( this, Size>=Remaining );
		Size = Min( Size, Remaining );
		BYTE* Buffer = (BYTE*)appAlloca( Size );
		FileAr->Serialize( Buffer, Size );
		Transfered += Size;
		Bunch.Serialize( Buffer, Size );
		Bunch.bReliable = 1;
		check(!Bunch.IsError());
		SendBunch( &Bunch, 0 );
		Connection->FlushNet();
		if( Bunch.bClose )
		{
			delete FileAr;
			FileAr = NULL;
		}
	}
	unguard;
}

// A file that has been received moves into the cache.
void UFileChannel::Destroy()
{
	guard(UFileChannel::~UFileChannel);
	check(Connection);
	if( RouteDestroy() )
		return;
	check(Connection->Channels[ChIndex]==this);

	if( FileAr )
	{
		delete FileAr;
		FileAr = NULL;
	}

	if( OpenedLocally )
	{
		check(Connection->PackageMap->List.IsValidIndex(PackageIndex));
		FPackageInfo& Info = Connection->PackageMap->List( PackageIndex );
		TCHAR Dest[256];
		appSprintf( Dest, TEXT("%s\\%s.uxx"), *GSys->CachePath, Info.Guid.String() );
		if( !*Error && Transfered==0 )
			appSprintf( Error, LocalizeError(TEXT("NetRefused"),GPackage), Info.Parent->GetName() );
		if( !*Error && GFileManager->FileSize(Filename)!=Info.FileSize )
			appSprintf( Error, LocalizeError(TEXT("NetSize"),GPackage) );
		if( !*Error && !GFileManager->Move( Dest, Filename, 1 ) )
			appSprintf( Error, LocalizeError(TEXT("NetMove"),GPackage) );
		if( *Error )
		{
			Connection->Driver->Notify->NotifyReceivedFile( Connection, PackageIndex, Error );
			if( FileAr )
				GFileManager->Delete( Filename );
		}
		else
		{
			TCHAR Msg[256];
			appSprintf( Msg, TEXT("Received '%s'"), PrettyFilename );
			Connection->Driver->Notify->NotifyProgress( TEXT("Success"), Msg, 4.f );
			Connection->Driver->Notify->NotifyReceivedFile( Connection, PackageIndex, Error );
		}
	}
	else if( FileAr )
	{
		delete FileAr;
		FileAr = NULL;
	}
	Super::Destroy();
	unguard;
}

FString UFileChannel::Describe()
{
	guard(UFileChannel::Describe);
	FPackageInfo& Info = Connection->PackageMap->List( PackageIndex );
	return FString::Printf
	(
		TEXT("File='%s', %s=%i/%i "),
		Filename,
		OpenedLocally ? TEXT("Received") : TEXT("Sent"),
		Transfered,
		Info.FileSize
	) + UChannel::Describe();
	unguard;
}
IMPLEMENT_CLASS(UFileChannel);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
