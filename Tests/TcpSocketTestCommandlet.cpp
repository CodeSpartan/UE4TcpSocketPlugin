// Test harness for TcpSocketPlugin. Not shipped to Fab. See README.md in this folder.

#include "TcpSocketTestCommandlet.h"
#include "TcpSocketConnection.h"
#include "Engine/World.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Parse.h"

namespace
{
	int32 Failures = 0;
	void Check(bool bOk, const FString& What)
	{
		UE_LOG(LogTemp, Display, TEXT("TCPTEST %s: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
		if (!bOk) Failures++;
	}
	void Pump(double Seconds, TFunctionRef<bool()> Done)
	{
		const double End = FPlatformTime::Seconds() + Seconds;
		while (FPlatformTime::Seconds() < End && !Done())
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::Sleep(0.005f);
		}
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	}
}

int32 UTcpSocketTestCommandlet::Main(const FString& Params)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	ATcpSocketConnection* Conn = World->SpawnActor<ATcpSocketConnection>();
	UTcpSocketTestListener* L = NewObject<UTcpSocketTestListener>();
	L->AddToRoot();

	FTcpSocketDisconnectDelegate OnDis; OnDis.BindUFunction(L, TEXT("OnDisconnected"));
	FTcpSocketConnectDelegate OnCon; OnCon.BindUFunction(L, TEXT("OnConnected"));
	FTcpSocketReceivedMessageDelegate OnMsg; OnMsg.BindUFunction(L, TEXT("OnMessage"));
	auto Connect = [&](const FString& Ip, int32 Port) { int32 Id; Conn->Connect(Ip, Port, OnDis, OnCon, OnMsg, Id); return Id; };

	// 1. echo
	{
		int32 Id = Connect(TEXT("127.0.0.1"), 47001);
		Pump(3, [&] { return L->Connected.Contains(Id); });
		Check(L->Connected.Contains(Id), TEXT("echo: connected"));
		TArray<uint8> Msg = ATcpSocketConnection::Conv_StringToBytes(TEXT("hello héllo"));
		Check(Conn->SendData(Id, Msg), TEXT("echo: SendData returns true"));
		Pump(3, [&] { return L->Received.FindOrAdd(Id).Num() >= Msg.Num(); });
		Check(L->Received.FindOrAdd(Id) == Msg, TEXT("echo: got the same bytes back"));
		TArray<uint8> Copy = L->Received.FindOrAdd(Id);
		Check(ATcpSocketConnection::Message_ReadString(Copy, Copy.Num()) == TEXT("hello héllo"), TEXT("echo: ReadString decodes UTF-8"));
		const double T0 = FPlatformTime::Seconds();
		Conn->Disconnect(Id);
		Check(FPlatformTime::Seconds() - T0 < 0.5, FString::Printf(TEXT("echo: Disconnect took %.3fs"), FPlatformTime::Seconds() - T0));
		Pump(1, [&] { return L->Disconnected.Contains(Id); });
		Check(!Conn->isConnected(Id), TEXT("echo: not connected after Disconnect"));
	}
	// 2. burst: glued messages + 4 MB, then server closes
	{
		TArray<uint8> Expected;
		for (uint8 C : {'A', 'B', 'C'}) for (int i = 0; i < 4; i++) Expected.Add(C);
		for (int32 i = 0; i < 4 * 1024 * 1024; i++) Expected.Add(uint8(i % 251));
		int32 Id = Connect(TEXT("127.0.0.1"), 47002);
		Pump(20, [&] { return L->Disconnected.Contains(Id); });
		const TArray<uint8>& Got = L->Received.FindOrAdd(Id);
		Check(L->Disconnected.Contains(Id), TEXT("burst: OnDisconnected after server closed"));
		Check(Got.Num() == Expected.Num(), FString::Printf(TEXT("burst: received %d bytes, expected %d (in %d messages)"), Got.Num(), Expected.Num(), L->MessageCount.FindOrAdd(Id)));
		Check(Got == Expected, TEXT("burst: bytes match, no garbage"));
	}
	// 3. sink: 8 MB send (partial sends / full send buffer)
	{
		int32 Id = Connect(TEXT("127.0.0.1"), 47003);
		Pump(3, [&] { return L->Connected.Contains(Id); });
		TArray<uint8> Big; Big.SetNumUninitialized(8 * 1024 * 1024);
		for (int32 i = 0; i < Big.Num(); i++) Big[i] = uint8(i % 239);
		Check(Conn->SendData(Id, Big), TEXT("sink: SendData 8 MB"));
		Pump(20, [&] { return L->Received.FindOrAdd(Id).Num() >= 10; });
		TArray<uint8> Reply = L->Received.FindOrAdd(Id);
		TArray<uint8> Status;
		ATcpSocketConnection::Message_ReadBytes(2, Reply, Status);
		const int64 Count = ATcpSocketConnection::Message_ReadLong(Reply);
		Check(Status.Num() == 2 && Status[0] == 'O' && Status[1] == 'K', FString::Printf(TEXT("sink: server got all 8 MB intact (count %lld)"), Count));
		Conn->Disconnect(Id);
	}
	// 4. refused, invalid address, unanswered connect + Disconnect
	{
		int32 Id = Connect(TEXT("127.0.0.1"), 47009);
		Pump(5, [&] { return L->Disconnected.Contains(Id); });
		Check(L->Disconnected.Contains(Id) && !L->Connected.Contains(Id), TEXT("refused: OnDisconnected, no OnConnected"));

		Id = Connect(TEXT("not an ip"), 47001);
		Pump(5, [&] { return L->Disconnected.Contains(Id); });
		Check(L->Disconnected.Contains(Id) && !L->Connected.Contains(Id), TEXT("invalid address: OnDisconnected, no OnConnected"));

		Id = Connect(TEXT("10.255.255.1"), 47001);
		Pump(1, [] { return false; });
		const double T0 = FPlatformTime::Seconds();
		Conn->Disconnect(Id);
		Check(FPlatformTime::Seconds() - T0 < 0.5, FString::Printf(TEXT("connecting: Disconnect took %.3fs"), FPlatformTime::Seconds() - T0));
	}
	// 5. Message_Read*
	{
		TArray<uint8> M = { 'a', 'b', 'c', 0, 0, 0, 7 }, Out;
		Check(!ATcpSocketConnection::Message_ReadBytes(-1, M, Out) && M.Num() == 7, TEXT("ReadBytes(-1) fails, consumes nothing"));
		Check(ATcpSocketConnection::Message_ReadString(M, 6) == TEXT("abc") && M.Num() == 1 && M[0] == 7, TEXT("ReadString stops at null, consumes all 6 bytes"));
		Check(ATcpSocketConnection::Conv_StringToBytes(TEXT("")).Num() == 0, TEXT("StringToBytes empty"));
	}
	// 6. Cyrillic
	{
		const FString Ru = TEXT("Привет, мир");
		const uint8 RuUtf8[] = { 0xD0,0x9F,0xD1,0x80,0xD0,0xB8,0xD0,0xB2,0xD0,0xB5,0xD1,0x82, ',', ' ', 0xD0,0xBC,0xD0,0xB8,0xD1,0x80 };
		TArray<uint8> Bytes = ATcpSocketConnection::Conv_StringToBytes(Ru);
		Check(Ru.Len() == 11 && Bytes.Num() == 20, FString::Printf(TEXT("cyrillic: %d chars -> %d UTF-8 bytes (expected 11 -> 20)"), Ru.Len(), Bytes.Num()));
		Check(Bytes == TArray<uint8>(RuUtf8, UE_ARRAY_COUNT(RuUtf8)), TEXT("cyrillic: exact UTF-8 bytes"));
		TArray<uint8> Copy = Bytes;
		Check(ATcpSocketConnection::Message_ReadString(Copy, 20) == Ru && Copy.Num() == 0, TEXT("cyrillic: ReadString(20) round trip"));
		Copy = Bytes;
		FString Half = ATcpSocketConnection::Message_ReadString(Copy, 3); // cuts "р" in half
		Check(Half.Left(1) == TEXT("П") && Copy.Num() == 17, FString::Printf(TEXT("cyrillic: ReadString(3) cut mid-char gives \"%s\", 17 bytes left, no crash"), *Half));

		// echo round trip
		int32 Id = Connect(TEXT("127.0.0.1"), 47001);
		Pump(3, [&] { return L->Connected.Contains(Id); });
		Conn->SendData(Id, Bytes);
		Pump(3, [&] { return L->Received.FindOrAdd(Id).Num() >= Bytes.Num(); });
		Copy = L->Received.FindOrAdd(Id);
		Check(Copy.Num() == 20 && ATcpSocketConnection::Message_ReadString(Copy, 20) == Ru, TEXT("cyrillic: echo round trip, 20 bytes"));
		Conn->Disconnect(Id);

		// length-prefixed exchange; the server decodes it and answers in upper case
		Id = Connect(TEXT("127.0.0.1"), 47004);
		Pump(3, [&] { return L->Connected.Contains(Id); });
		Conn->SendData(Id, ATcpSocketConnection::Concat_BytesBytes(ATcpSocketConnection::Conv_IntToBytes(Bytes.Num()), Bytes));
		Pump(3, [&] { return L->Received.FindOrAdd(Id).Num() >= 28; });
		Copy = L->Received.FindOrAdd(Id);
		const int32 Len = ATcpSocketConnection::Message_ReadInt(Copy);
		const FString Up = ATcpSocketConnection::Message_ReadString(Copy, Len);
		const int32 ServerChars = ATcpSocketConnection::Message_ReadInt(Copy);
		Check(Len == 20 && Up == TEXT("ПРИВЕТ, МИР") && ServerChars == 11 && Copy.Num() == 0,
			FString::Printf(TEXT("cyrillic: server decoded 11 chars, replied %d bytes \"%s\" (server counted %d chars)"), Len, *Up, ServerChars));
		Conn->Disconnect(Id);
	}
	// 7. IPv6, host names
	{
		const FString Ru = TEXT("Привет через IPv6");
		for (const TCHAR* Address : { TEXT("::1"), TEXT("[::1]"), TEXT("localhost") })
		{
			int32 Id = Connect(Address, 47001);
			Pump(3, [&] { return L->Connected.Contains(Id); });
			TArray<uint8> Bytes = ATcpSocketConnection::Conv_StringToBytes(Ru);
			Conn->SendData(Id, Bytes);
			Pump(3, [&] { return L->Received.FindOrAdd(Id).Num() >= Bytes.Num(); });
			TArray<uint8> Copy = L->Received.FindOrAdd(Id);
			Check(L->Connected.Contains(Id) && ATcpSocketConnection::Message_ReadString(Copy, Bytes.Num()) == Ru,
				FString::Printf(TEXT("%s: connected, echo of %d bytes"), Address, Bytes.Num()));
			Conn->Disconnect(Id);
		}

		int32 Id = Connect(TEXT("does-not-exist.invalid"), 47001);
		Pump(10, [&] { return L->Disconnected.Contains(Id); });
		Check(L->Disconnected.Contains(Id) && !L->Connected.Contains(Id), TEXT("unresolvable host: OnDisconnected, no OnConnected"));

		// needs internet: -Online
		if (FParse::Param(*Params, TEXT("Online")))
		{
			Id = Connect(TEXT("example.com"), 80);
			Pump(10, [&] { return L->Connected.Contains(Id); });
			Conn->SendData(Id, ATcpSocketConnection::Conv_StringToBytes(TEXT("HEAD / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n")));
			Pump(10, [&] { return L->Disconnected.Contains(Id); });
			TArray<uint8> Copy = L->Received.FindOrAdd(Id);
			const FString Reply = ATcpSocketConnection::Message_ReadString(Copy, FMath::Min(Copy.Num(), 15));
			Check(Reply.StartsWith(TEXT("HTTP/1.1")), FString::Printf(TEXT("example.com:80 (DNS): reply \"%s\""), *Reply));
		}
	}
	// 8. EndPlay with a live connection
	{
		int32 Id = Connect(TEXT("127.0.0.1"), 47001);
		Pump(3, [&] { return L->Connected.Contains(Id); });
		const double T0 = FPlatformTime::Seconds();
		Conn->Destroy();
		Pump(0.5, [] { return false; });
		Check(FPlatformTime::Seconds() - T0 < 1.0, TEXT("destroy actor with live connection, no crash"));
	}

	L->RemoveFromRoot();
	World->DestroyWorld(false);
	UE_LOG(LogTemp, Display, TEXT("TCPTEST DONE, %d failures"), Failures);
	return Failures == 0 ? 0 : 1;
}
