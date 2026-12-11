// SpartanTools 2019

#include "TcpSocketConnection.h"
#include "SocketSubsystem.h"
#include "AddressInfoTypes.h"
#include "IPAddress.h"
#include "Sockets.h"
#include "HAL/RunnableThread.h"
#include "Async/Async.h"
#include "Logging/MessageLog.h"
#include "HAL/UnrealMemory.h"
#include "TcpSocketSettings.h"
#include <atomic>

// Sets default values
ATcpSocketConnection::ATcpSocketConnection()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;
}

// Called when the game starts or when spawned
void ATcpSocketConnection::BeginPlay()
{
	Super::BeginPlay();	
}

void ATcpSocketConnection::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
	TArray<int32> keys;
	TcpWorkers.GetKeys(keys);

	for (auto &key : keys)
	{
		Disconnect(key);
	}
}

// Called every frame
void ATcpSocketConnection::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
}

void ATcpSocketConnection::Connect(const FString& ipAddress, int32 port, const FTcpSocketDisconnectDelegate& OnDisconnected, const FTcpSocketConnectDelegate& OnConnected,
	const FTcpSocketReceivedMessageDelegate& OnMessageReceived, int32& ConnectionId)
{
	DisconnectedDelegate = OnDisconnected;
	ConnectedDelegate = OnConnected;
	MessageReceivedDelegate = OnMessageReceived;

	ConnectionId = NextConnectionId;
	NextConnectionId++;

	TWeakObjectPtr<ATcpSocketConnection> thisWeakObjPtr = TWeakObjectPtr<ATcpSocketConnection>(this);
	TSharedRef<FTcpSocketWorker> worker(new FTcpSocketWorker(ipAddress, port, thisWeakObjPtr, ConnectionId, ReceiveBufferSize, SendBufferSize, TimeBetweenTicks));
	TcpWorkers.Add(ConnectionId, worker);
	worker->Start();
}

void ATcpSocketConnection::Disconnect(int32 ConnectionId)
{	
	auto worker = TcpWorkers.Find(ConnectionId);
	if (worker)
	{
		UE_LOG(LogTemp, Log, TEXT("Tcp Socket: Disconnected from server."));
		worker->Get().Stop();
		TcpWorkers.Remove(ConnectionId);
	}
}

bool ATcpSocketConnection::SendData(int32 ConnectionId /*= 0*/, TArray<uint8> DataToSend)
{
	if (TcpWorkers.Contains(ConnectionId))
	{
		if (TcpWorkers[ConnectionId]->isConnected())
		{
			TcpWorkers[ConnectionId]->AddToOutbox(DataToSend);
			return true;
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Log: Socket %d isn't connected"), ConnectionId);
		}
	}
	else
	{
		UE_LOG(LogTemp, Log, TEXT("Log: SocketId %d doesn't exist"), ConnectionId);
	}
	return false;
}

void ATcpSocketConnection::ExecuteOnMessageReceived(int32 ConnectionId, TWeakObjectPtr<ATcpSocketConnection> thisObj)
{
	// the second check is for when we quit PIE, we may get a message about a disconnect, but it's too late to act on it, because the thread has already been killed
	if (!thisObj.IsValid())
		return;	
		
	// how to crash:
	// 1 connect with both clients
	// 2 stop PIE
	// 3 close editor
	if (!TcpWorkers.Contains(ConnectionId)) {
		return;
	}

	TArray<uint8> msg = TcpWorkers[ConnectionId]->ReadFromInbox();
	MessageReceivedDelegate.ExecuteIfBound(ConnectionId, msg);
}

TArray<uint8> ATcpSocketConnection::Concat_BytesBytes(TArray<uint8> A, TArray<uint8> B)
{
	TArray<uint8> ArrayResult;
	ArrayResult.SetNumUninitialized(A.Num() + B.Num());
	FMemory::Memcpy(ArrayResult.GetData(), A.GetData(), A.Num());
	FMemory::Memcpy(ArrayResult.GetData() + A.Num(), B.GetData(), B.Num());
	return ArrayResult;
}

TArray<uint8> ATcpSocketConnection::Conv_ByteToBytes(uint8 InByte)
{
	return TArray { InByte };
}

TArray<uint8> ATcpSocketConnection::Conv_ShortToBytes(int16 InShort)
{
	TArray<uint8> result;
	result.SetNumUninitialized(2);
	FMemory::Memcpy(result.GetData(), &InShort, 2);
	return result;
}

TArray<uint8> ATcpSocketConnection::Conv_IntToBytes(int32 InInt)
{
	TArray<uint8> result;
	result.SetNumUninitialized(4);
	FMemory::Memcpy(result.GetData(), &InInt, 4);
	return result;
}

TArray<uint8> ATcpSocketConnection::Conv_FloatToBytes(float InFloat)
{
	TArray<uint8> result;
	result.SetNumUninitialized(4);
	FMemory::Memcpy(result.GetData(), &InFloat, 4);
	return result;
}

TArray<uint8> ATcpSocketConnection::Conv_LongToBytes(int64 InLong)
{
	TArray<uint8> result;
	result.SetNumUninitialized(8);
	FMemory::Memcpy(result.GetData(), &InLong, 8);
	return result;
}

TArray<uint8> ATcpSocketConnection::Conv_DoubleToBytes(double InDouble)
{
	TArray<uint8> result;
	result.SetNumUninitialized(8);
	FMemory::Memcpy(result.GetData(), &InDouble, 8);
	return result;
}

TArray<uint8> ATcpSocketConnection::Conv_StringToBytes(const FString& InStr)
{
	FTCHARToUTF8 Convert(*InStr);
	int bytesLength = Convert.Length(); //length of the utf-8 string in bytes (when non-latin letters are used, it's longer than just the number of characters)
	TArray<uint8> result;
	result.SetNumUninitialized(bytesLength);
	FMemory::Memcpy(result.GetData(), Convert.Get(), bytesLength);
	return result;
}

uint8 ATcpSocketConnection::Message_ReadByte(TArray<uint8>& Message)
{
	if (Message.Num() < 1)
	{
		PrintToConsole("Error in the ReadByte node. Not enough bytes in the Message.", true);
		return 255;
	}

	uint8 result = Message[0];
	Message.RemoveAt(0);
	return result;
}

bool ATcpSocketConnection::Message_ReadBytes(int32 NumBytes, TArray<uint8>& Message, TArray<uint8>& returnArray)
{
	if (NumBytes < 0)
	{
		PrintToConsole("Error in the ReadBytes node. NumBytes is negative. Reading aborted.", true);
		return false;
	}
	if (Message.Num() < NumBytes)
	{
		PrintToConsole("Error in the ReadBytes node. Not enough bytes in the Message. Reading aborted.", true);
		return false;
	}

	returnArray.SetNumUninitialized(NumBytes);
	FMemory::Memcpy(returnArray.GetData(), Message.GetData(), NumBytes);
	Message.RemoveAt(0, NumBytes);
	return true;
}

int16 ATcpSocketConnection::Message_ReadShort(TArray<uint8>& Message)
{
	if (Message.Num() < 2)
	{
		PrintToConsole("Error in the ReadShort function. Not enough bytes in the Message.", true);
		return -1;
	}

	int16 result;
	FMemory::Memcpy(&result, Message.GetData(), 2);
	Message.RemoveAt(0, 2);

	return result;
}

int32 ATcpSocketConnection::Message_ReadInt(TArray<uint8>& Message)
{
	if (Message.Num() < 4)
	{
		PrintToConsole("Error in the ReadInt node. Not enough bytes in the Message.", true);
		return -1;
	}

	int32 result;
	FMemory::Memcpy(&result, Message.GetData(), 4);
	Message.RemoveAt(0, 4);
	
	return result;
}

float ATcpSocketConnection::Message_ReadFloat(TArray<uint8>& Message)
{
	if (Message.Num() < 4)
	{
		PrintToConsole("Error in the ReadFloat node. Not enough bytes in the Message.", true);
		return -1.f;
	}

	float result;
	FMemory::Memcpy(&result, Message.GetData(), 4);
	Message.RemoveAt(0, 4);

	return result;
}

int64 ATcpSocketConnection::Message_ReadLong(TArray<uint8>& Message)
{
	if (Message.Num() < 8)
	{
		PrintToConsole("Error in the ReadLong node. Not enough bytes in the Message.", true);
		return -1;
	}

	int64 result = 0;
	FMemory::Memcpy(&result, Message.GetData(), 8);
	Message.RemoveAt(0, 8);

	return result;
}

double ATcpSocketConnection::Message_ReadDouble(TArray<uint8>& Message)
{
	if (Message.Num() < 8)
	{
		PrintToConsole("Error in the ReadDouble node. Not enough bytes in the Message.", true);
		return -1.0;
	}

	double result;
	FMemory::Memcpy(&result, Message.GetData(), 8);
	Message.RemoveAt(0, 8);

	return result;
}

FString ATcpSocketConnection::Message_ReadString(TArray<uint8>& Message, int32 BytesLength)
{
	if (BytesLength <= 0)
	{
		if (BytesLength < 0)
			PrintToConsole("Error in the ReadString node. BytesLength isn't a positive number.", true);
		return FString("");
	}
	if (Message.Num() < BytesLength)
	{
		PrintToConsole("Error in the ReadString node. Message isn't as long as BytesLength.", true);
		return FString("");
	}

	// The string ends at the first null byte, if there is one (null-padded fixed-size fields). All BytesLength bytes are consumed.
	const UTF8CHAR* StringBytes = reinterpret_cast<const UTF8CHAR*>(Message.GetData());
	int32 StringLength = 0;
	while (StringLength < BytesLength && StringBytes[StringLength] != 0)
	{
		StringLength++;
	}
	FString Result = FString::ConstructFromPtrSize(StringBytes, StringLength);
	Message.RemoveAt(0, BytesLength);
	return Result;
}

bool ATcpSocketConnection::isConnected(int32 ConnectionId)
{
	if (TcpWorkers.Contains(ConnectionId))
		return TcpWorkers[ConnectionId]->isConnected();
	return false;
}

void ATcpSocketConnection::PrintToConsole(FString Str, bool Error)
{
	if (auto tcpSocketSettings = GetDefault<UTcpSocketSettings>())
	{
		if (Error && tcpSocketSettings->bPostErrorsToMessageLog)
		{
			auto messageLog = FMessageLog("Tcp Socket Plugin");
			messageLog.Open(EMessageSeverity::Error, true);
			messageLog.Message(EMessageSeverity::Error, FText::AsCultureInvariant(Str));
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("Log: %s"), *Str);
		}
	}
}

void ATcpSocketConnection::ExecuteOnConnected(int32 WorkerId, TWeakObjectPtr<ATcpSocketConnection> thisObj)
{
	if (!thisObj.IsValid())
		return;

	ConnectedDelegate.ExecuteIfBound(WorkerId);
}

void ATcpSocketConnection::ExecuteOnDisconnected(int32 WorkerId, TWeakObjectPtr<ATcpSocketConnection> thisObj)
{
	if (!thisObj.IsValid())
		return;

	if (TcpWorkers.Contains(WorkerId))
	{		
		TcpWorkers.Remove(WorkerId);		
	}
	DisconnectedDelegate.ExecuteIfBound(WorkerId);
}

bool FTcpSocketWorker::isConnected()
{
	///FScopeLock ScopeLock(&SendCriticalSection);
	return bConnected;
}

FTcpSocketWorker::FTcpSocketWorker(FString inIp, const int32 inPort, TWeakObjectPtr<ATcpSocketConnection> InOwner, int32 inId, int32 inRecvBufferSize, int32 inSendBufferSize, float inTimeBetweenTicks)
	: ipAddress(inIp)
	, port(inPort)
	, ThreadSpawnerActor(InOwner)
	, id(inId)
	, RecvBufferSize(inRecvBufferSize)
	, SendBufferSize(inSendBufferSize)
	, TimeBetweenTicks(inTimeBetweenTicks)
{
	
}

FTcpSocketWorker::~FTcpSocketWorker()
{
	AsyncTask(ENamedThreads::GameThread, []() {	ATcpSocketConnection::PrintToConsole("Tcp socket thread was destroyed.", false); });
	Stop();
	if (Thread)
	{
		Thread->WaitForCompletion();
		delete Thread;
		Thread = nullptr;
	}
}

void FTcpSocketWorker::Start()
{
	check(!Thread && "Thread wasn't null at the start!");
	check(FPlatformProcess::SupportsMultithreading() && "This platform doesn't support multithreading!");	
	if (Thread)
	{
		UE_LOG(LogTemp, Log, TEXT("Log: Thread isn't null. It's: %s"), *Thread->GetThreadName());
	}
	Thread = FRunnableThread::Create(this, *FString::Printf(TEXT("FTcpSocketWorker %s:%d"), *ipAddress, port), 128 * 1024, TPri_Normal);
	UE_LOG(LogTemp, Log, TEXT("Log: Created thread"));
}

void FTcpSocketWorker::AddToOutbox(TArray<uint8> Message)
{
	Outbox.Enqueue(Message);
}

TArray<uint8> FTcpSocketWorker::ReadFromInbox()
{
	TArray<uint8> msg;
	Inbox.Dequeue(msg);
	return msg;
}

bool FTcpSocketWorker::Init()
{
	bRun = true;
	bConnected = false;
	return true;
}

uint32 FTcpSocketWorker::Run()
{
	AsyncTask(ENamedThreads::GameThread, []() {	ATcpSocketConnection::PrintToConsole("Starting Tcp socket thread.", false); });

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);

	// The game thread tasks below capture copies of these, never "this": the worker can be destroyed before they run.
	const TWeakObjectPtr<ATcpSocketConnection> Owner = ThreadSpawnerActor;
	const int32 ConnectionId = id;

	while (bRun)
	{
		FDateTime timeBeginningOfTick = FDateTime::UtcNow();

		// Connect
		if (!bConnected)
		{
			bConnected = ConnectToServer(SocketSubsystem);
			if (bConnected) 
			{
				AsyncTask(ENamedThreads::GameThread, [Owner, ConnectionId]() {
					if (ATcpSocketConnection* Actor = Owner.Get())
					{
						Actor->ExecuteOnConnected(ConnectionId, Owner);
					}
				});
			}
			else 
			{
				bRun = false;
			}
			continue;
		}

		if (!Socket)
		{
			AsyncTask(ENamedThreads::GameThread, []() { ATcpSocketConnection::PrintToConsole(FString::Printf(TEXT("Socket is null. TcpSocketConnection.cpp: line %d"), __LINE__), true); });
			bRun = false;
			continue;
		}

		// check if we weren't disconnected from the socket (the socket is non-blocking)
		int32 t_BytesRead;
		uint8 t_Dummy;
		if (!Socket->Recv(&t_Dummy, 1, t_BytesRead, ESocketReceiveFlags::Peek))
		{
			bRun = false;
			continue;
		}

		// if Outbox has something to send, send it
		while (bRun && !Outbox.IsEmpty())
		{
			TArray<uint8> toSend; 
			Outbox.Dequeue(toSend);

			if (!BlockingSend(toSend.GetData(), toSend.Num()))
			{
				// if sending failed, stop running the thread
				if (bRun)
				{
					UE_LOG(LogTemp, Log, TEXT("TCP send data failed !"));
				}
				bRun = false;
				break;
			}
		}

		// Read what we can. Stop at about one receive buffer per tick, so that a server that sends without pause
		// doesn't keep us from sending the Outbox. In that case the next tick starts without sleeping.
		const int32 ReadLimit = FMath::Max3(RecvBufferSize, ActualRecvBufferSize, 1);
		bool bReadLimitReached = false;
		uint32 PendingDataSize = 0;
		TArray<uint8> receivedData;
		int32 BytesReadTotal = 0;
		while (bRun && Socket->HasPendingData(PendingDataSize))
		{
			receivedData.SetNumUninitialized(BytesReadTotal + PendingDataSize);

			int32 BytesRead = 0;
			if (!Socket->Recv(receivedData.GetData() + BytesReadTotal, PendingDataSize, BytesRead))
			{
				// the connection was closed or broke. Deliver what was read before, then disconnect.
				AsyncTask(ENamedThreads::GameThread, []() {
					ATcpSocketConnection::PrintToConsole(FString::Printf(TEXT("In progress read failed. TcpSocketConnection.cpp: line %d"), __LINE__), true);
				});
				bRun = false;
				break;
			}
			BytesReadTotal += BytesRead;

			if (BytesRead == 0)
			{
				break;
			}
			if (BytesReadTotal >= ReadLimit)
			{
				bReadLimitReached = true;
				break;
			}
		}
		receivedData.SetNum(BytesReadTotal);

		// if we received data, inform the main thread about it, so it can read TQueue
		if (BytesReadTotal > 0)
		{
			Inbox.Enqueue(MoveTemp(receivedData));
			AsyncTask(ENamedThreads::GameThread, [Owner, ConnectionId]() {
				if (ATcpSocketConnection* Actor = Owner.Get())
				{
					Actor->ExecuteOnMessageReceived(ConnectionId, Owner);
				}
			});
		}

		if (bReadLimitReached)
		{
			continue;
		}

		/* In order to sleep, we will account for how much this tick took due to sending and receiving */
		FDateTime timeEndOfTick = FDateTime::UtcNow();
		FTimespan tickDuration = timeEndOfTick - timeBeginningOfTick;
		float secondsThisTickTook = tickDuration.GetTotalSeconds();
		float timeToSleep = TimeBetweenTicks - secondsThisTickTook;
		if (timeToSleep > 0.f)
		{
			FPlatformProcess::Sleep(timeToSleep);
		}
	}

	bConnected = false;

	AsyncTask(ENamedThreads::GameThread, [Owner, ConnectionId]() {
		if (ATcpSocketConnection* Actor = Owner.Get())
		{
			Actor->ExecuteOnDisconnected(ConnectionId, Owner);
		}
	});

	SocketShutdown();
	if (Socket)
	{
		SocketSubsystem->DestroySocket(Socket);
		Socket = nullptr;
	}
	
	return 0;
}

bool FTcpSocketWorker::ConnectToServer(ISocketSubsystem* SocketSubsystem)
{
	TArray<TSharedRef<FInternetAddr>> Addresses = ResolveAddress(SocketSubsystem);
	for (const TSharedRef<FInternetAddr>& Address : Addresses)
	{
		if (!bRun)
		{
			return false;
		}
		Address->SetPort(port);
		if (ConnectToAddress(SocketSubsystem, *Address))
		{
			return true;
		}
	}

	if (bRun && Addresses.Num() > 0)
	{
		FString Message = FString::Printf(TEXT("Couldn't connect to server %s, port %d."), *ipAddress, port);
		if (Addresses.Num() > 1 || !Addresses[0]->ToString(false).Equals(ipAddress))
		{
			TArray<FString> Tried;
			for (const TSharedRef<FInternetAddr>& Address : Addresses)
			{
				Tried.Add(Address->ToString(false));
			}
			Message += FString::Printf(TEXT(" Tried: %s."), *FString::Join(Tried, TEXT(", ")));
		}
		AsyncTask(ENamedThreads::GameThread, [Message]() { ATcpSocketConnection::PrintToConsole(Message, true); });
	}
	return false;
}

TArray<TSharedRef<FInternetAddr>> FTcpSocketWorker::ResolveAddress(ISocketSubsystem* SocketSubsystem)
{
	TArray<TSharedRef<FInternetAddr>> Addresses;

	FString Host = ipAddress.TrimStartAndEnd();
	if (Host.StartsWith(TEXT("[")) && Host.EndsWith(TEXT("]")))
	{
		Host = Host.Mid(1, Host.Len() - 2); // "[::1]" -> "::1"
	}

	// An IPv4 or IPv6 address: no DNS needed
	if (TSharedPtr<FInternetAddr> Literal = SocketSubsystem->GetAddressFromString(Host))
	{
		Addresses.Add(Literal.ToSharedRef());
		return Addresses;
	}

	// A host name: resolve it on a background task, so that Stop() doesn't have to wait for a slow DNS server.
	// The task may finish after this worker is gone, so it writes only to this shared state.
	struct FResolveState
	{
		std::atomic<bool> bDone { false };
		FAddressInfoResult Result { nullptr, nullptr };
	};
	TSharedRef<FResolveState, ESPMode::ThreadSafe> State = MakeShared<FResolveState, ESPMode::ThreadSafe>();
	SocketSubsystem->GetAddressInfoAsync([State](FAddressInfoResult Result) {
		State->Result = MoveTemp(Result);
		State->bDone = true;
	}, *Host, nullptr, EAddressInfoFlags::Default, NAME_None, SOCKTYPE_Streaming);

	while (bRun && !State->bDone)
	{
		FPlatformProcess::Sleep(0.01f);
	}
	if (!bRun)
	{
		return Addresses;
	}

	for (const FAddressInfoResultData& Data : State->Result.Results)
	{
		if (!Addresses.ContainsByPredicate([&Data](const TSharedRef<FInternetAddr>& A) { return *A == *Data.Address; }))
		{
			Addresses.Add(Data.Address);
		}
	}

	if (Addresses.Num() == 0)
	{
		FString Message = FString::Printf(TEXT("Couldn't connect to server: couldn't resolve \"%s\" (error %d: %s)."),
			*ipAddress, (int32)State->Result.ReturnCode, SocketSubsystem->GetSocketError(State->Result.ReturnCode));
		AsyncTask(ENamedThreads::GameThread, [Message]() { ATcpSocketConnection::PrintToConsole(Message, true); });
	}
	return Addresses;
}

bool FTcpSocketWorker::ConnectToAddress(ISocketSubsystem* SocketSubsystem, const FInternetAddr& Address)
{
	Socket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("default"), Address.GetProtocolType());
	if (!Socket)
	{
		FString Message = FString::Printf(TEXT("Couldn't create a %s socket."), *Address.GetProtocolType().ToString());
		AsyncTask(ENamedThreads::GameThread, [Message]() { ATcpSocketConnection::PrintToConsole(Message, true); });
		return false;
	}

	Socket->SetReceiveBufferSize(RecvBufferSize, ActualRecvBufferSize);
	Socket->SetSendBufferSize(SendBufferSize, ActualSendBufferSize);

	// The socket stays non-blocking for its whole life, so that Stop() (Disconnect, EndPlay) never waits for a blocked connect or send.
	Socket->SetNonBlocking(true);

	bool bConnectStarted = Socket->Connect(Address);

	// Wait until the socket is writable (connected) or reports an error. The OS times out a connection attempt that gets no answer.
	while (bConnectStarted && bRun)
	{
		if (Socket->GetConnectionState() == SCS_ConnectionError)
		{
			break;
		}
		if (Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::FromMilliseconds(50)))
		{
			if (Socket->GetConnectionState() == SCS_ConnectionError)
			{
				break;
			}
			return true;
		}
	}

	SocketSubsystem->DestroySocket(Socket);
	Socket = nullptr;
	return false;
}

void FTcpSocketWorker::Stop()
{
	bRun = false;
}

void FTcpSocketWorker::Exit() 
{
	
}

bool FTcpSocketWorker::BlockingSend(const uint8* Data, int32 BytesToSend)
{
	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	while (BytesToSend > 0)
	{
		if (!bRun)
		{
			return false;
		}

		int32 BytesSent = 0;
		if (Socket->Send(Data, BytesToSend, BytesSent))
		{
			// send() may take only part of the data
			Data += BytesSent;
			BytesToSend -= BytesSent;
			continue;
		}

		if (SocketSubsystem->GetLastErrorCode() != SE_EWOULDBLOCK)
		{
			return false;
		}
		// the send buffer is full: wait until there is room
		Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::FromMilliseconds(50));
	}
	return true;
}

void FTcpSocketWorker::SocketShutdown()
{
	// if there is still a socket, close it so our peer will get a quick disconnect notification
	if (Socket)
	{
		Socket->Close();
	}
}
