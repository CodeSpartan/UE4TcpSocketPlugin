// Test harness for TcpSocketPlugin. Not shipped to Fab. See README.md in this folder.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "TcpSocketTestCommandlet.generated.h"

UCLASS()
class UTcpSocketTestListener : public UObject
{
	GENERATED_BODY()
public:
	TArray<int32> Connected;
	TArray<int32> Disconnected;
	TMap<int32, TArray<uint8>> Received;
	TMap<int32, int32> MessageCount;

	UFUNCTION() void OnConnected(int32 Id) { Connected.Add(Id); }
	UFUNCTION() void OnDisconnected(int32 Id) { Disconnected.Add(Id); }
	UFUNCTION() void OnMessage(int32 Id, TArray<uint8>& Message) { Received.FindOrAdd(Id).Append(Message); MessageCount.FindOrAdd(Id)++; }
};

UCLASS()
class UTcpSocketTestCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
