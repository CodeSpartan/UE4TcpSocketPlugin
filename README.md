# UE4 TCP Socket Plugin
Tcp Socket Plugin for Unreal Engine (4.22 to 5.9) facilitates communication with a TCP server purely in blueprints. Client-only functionality. Built version can be downloaded [here](https://www.fab.com/listings/48db4522-8a05-4b91-bcf8-4217a698339b).

# List of Features
- Multiple connections
- Connect by IPv4 address (`127.0.0.1`), IPv6 address (`::1` or `[::1]`) or host name (`example.com`, resolved with DNS; every resolved address is tried in order)
- Multi-threading: each connection runs on its own thread
- Detects disconnects as soon as they happen
- Disconnecting, or stopping PIE, never blocks the game thread, even while connecting
- Event dispatchers: OnConnected, OnDisconnected (also triggers when connection fails), OnMessageReceived
- Serialize and deserialize basic types: UInt8, Int32, Int64, Float (4 and 8 bytes), String (UTF-8)
- Free and open source under MIT license

# Usage in Blueprints
Create a blueprint actor inheriting from TcpSocketConnection, drop it into level and use these nodes:
![Alt text](/functionality.jpg?raw=true "Functionality")

# Messages
TCP is a stream of bytes, not of messages. OnMessageReceived delivers whatever bytes have arrived since the last call, so one message from your server can arrive in two calls, and two messages can arrive in one. Frame your messages, for example with a length prefix, and keep the bytes of an incomplete message until the rest arrives (see the C++ example below).

- Numbers are converted in little-endian byte order (the native order of all platforms UE runs on), not in network byte order. Your server must use the same.
- Strings are UTF-8. String To Bytes gives the UTF-8 bytes without a terminating null or a length; Read String takes the length in bytes, not in characters (`"Привет"` is 6 characters and 12 bytes). Read String stops at the first null byte, but always consumes the given number of bytes.
- On error (not enough bytes), the read functions log an error and return -1 (Read Byte returns 255), so for those values check the message length yourself.

# Usage in C++
This is only an example.
In .h
```cpp
UCLASS()
class EXAMPLE_API ACppSocketConnection : public ATcpSocketConnection
{
	GENERATED_BODY()
 public:
	UFUNCTION()
	void OnConnected(int32 ConnectionId);

	UFUNCTION()
	void OnDisconnected(int32 ConId);

	UFUNCTION()
	void OnMessageReceived(int32 ConId, TArray<uint8>& Message);
  
  	UFUNCTION(BlueprintCallable)
	void ConnectToGameServer();
	
	UPROPERTY()
	int32 connectionIdGameServer;

	// Bytes received but not read yet: the start of a message whose end hasn't arrived
	TArray<uint8> pendingBytes;
};
```

In .cpp
```cpp
void ACppSocketConnection::ConnectToGameServer() {
	if (isConnected(connectionIdGameServer))
	{
		UE_LOG(LogTemp, Warning, TEXT("Log: Can't connect SECOND time. We're already connected!"));
		return;
	}
	FTcpSocketDisconnectDelegate disconnectDelegate;
	disconnectDelegate.BindDynamic(this, &ACppSocketConnection::OnDisconnected);
	FTcpSocketConnectDelegate connectDelegate;
	connectDelegate.BindDynamic(this, &ACppSocketConnection::OnConnected);
	FTcpSocketReceivedMessageDelegate receivedDelegate;
	receivedDelegate.BindDynamic(this, &ACppSocketConnection::OnMessageReceived);
	pendingBytes.Reset();
	// "127.0.0.1", "::1" or a host name like "game.example.com"
	Connect("127.0.0.1", 3500, disconnectDelegate, connectDelegate, receivedDelegate, connectionIdGameServer);
}

void ACppSocketConnection::OnConnected(int32 ConId) {
	UE_LOG(LogTemp, Log, TEXT("Log: Connected to server."));
}

void ACppSocketConnection::OnDisconnected(int32 ConId) {
	UE_LOG(LogTemp, Log, TEXT("Log: OnDisconnected."));
}

void ACppSocketConnection::OnMessageReceived(int32 ConId, TArray<uint8>& Message) {
	UE_LOG(LogTemp, Log, TEXT("Log: Received message."));
	// In this example, we always encode messages a certain way:
	// The first 4 bytes contain the length of the rest of the message.
	// The bytes that arrived may hold several messages, and the last one may be incomplete.
	pendingBytes.Append(Message);
	while (pendingBytes.Num() >= 4) {
		// peek at the expected length, without consuming it yet
		int32 msgLength = 0;
		FMemory::Memcpy(&msgLength, pendingBytes.GetData(), 4);
		if (msgLength < 0) {
			// the stream is corrupt; in a real project, disconnect here
			pendingBytes.Reset();
			return;
		}
		if (pendingBytes.Num() < 4 + (int64)msgLength) {
			// the rest of this message hasn't arrived yet: keep the bytes for the next call
			return;
		}
		Message_ReadInt(pendingBytes);
		TArray<uint8> yourMessage;
		Message_ReadBytes(msgLength, pendingBytes, yourMessage);
		// Treat "yourMessage" here!
		// ...
		// Then go back to the "while": there may be more messages in the bytes we received.
	}
}
```

# Platforms
Intended for all platforms that support sockets and multithreading, which is most of them, except HTML5. <br />
Tested on platforms: Windows, Linux

# Tests
The `Tests` folder has end-to-end tests: a commandlet and a Python test server. They check connecting by IPv4, IPv6 and host name, sending and receiving (with Cyrillic text), large transfers, disconnects and the read functions. See [Tests/README.md](Tests/README.md). They are not part of the Fab package.
