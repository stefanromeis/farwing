#include "FarwingTrackerReceiver.h"
#include "Farwing.h"

#include "Common/UdpSocketBuilder.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

UFarwingTrackerReceiver::UFarwingTrackerReceiver()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UFarwingTrackerReceiver::BeginPlay()
{
	Super::BeginPlay();

	Socket = FUdpSocketBuilder(TEXT("FarwingTracker"))
		.AsNonBlocking()
		.AsReusable()
		.BoundToAddress(FIPv4Address(127, 0, 0, 1))
		.BoundToPort(Port)
		.WithReceiveBufferSize(64 * 1024)
		.Build();

	if (Socket)
	{
		UE_LOG(LogFarwing, Log, TEXT("Tracker: warte auf UDP-Pakete an 127.0.0.1:%d"), Port);
	}
	else
	{
		UE_LOG(LogFarwing, Warning, TEXT("Tracker: konnte Port %d nicht öffnen"), Port);
	}
}

void UFarwingTrackerReceiver::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Socket)
	{
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

bool UFarwingTrackerReceiver::IsConnected() const
{
	const UWorld* World = GetWorld();
	return World && LastPacketTime >= 0.0 && (World->GetRealTimeSeconds() - LastPacketTime) < TimeoutSeconds;
}

void UFarwingTrackerReceiver::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Socket)
	{
		return;
	}

	TArray<uint8> Buffer;
	uint32 Pending = 0;
	int32 Guard = 0;
	while (Socket->HasPendingData(Pending) && Guard++ < 64)
	{
		Buffer.SetNumUninitialized(FMath::Min<uint32>(Pending, 65507u));
		int32 Read = 0;
		if (!Socket->Recv(Buffer.GetData(), Buffer.Num(), Read) || Read <= 0)
		{
			break;
		}
		if (ParsePacket(Buffer.GetData(), Read))
		{
			LastPacketTime = GetWorld()->GetRealTimeSeconds();
		}
	}

	if (!IsConnected())
	{
		// sanft auf neutral zurück, damit der Vogel bei Verbindungsverlust nicht abtaucht
		const float K = FMath::Min(1.f, DeltaTime * 3.f);
		Latest.Pitch -= Latest.Pitch * K;
		Latest.Turn -= Latest.Turn * K;
		Latest.Look -= Latest.Look * K;
		Latest.Flap = 0.f;
		Latest.Tuck = 0.f;
		Latest.bHead = Latest.bArms = false;
	}
}

bool UFarwingTrackerReceiver::ParsePacket(const uint8* Data, int32 Size)
{
	const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Data), Size);
	const FString Text(Converted.Length(), Converted.Get());

	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		return false;
	}

	auto Num = [&Obj](const TCHAR* Key, float Min, float Max, float& Out)
	{
		double V = 0.0;
		if (Obj->TryGetNumberField(Key, V))
		{
			Out = FMath::Clamp(static_cast<float>(V), Min, Max);
		}
	};
	Num(TEXT("pitch"), -1.f, 1.f, Latest.Pitch);
	Num(TEXT("turn"), -1.f, 1.f, Latest.Turn);
	Num(TEXT("look"), -1.f, 1.f, Latest.Look);
	Num(TEXT("flap"), 0.f, 1.f, Latest.Flap);
	Num(TEXT("tuck"), 0.f, 1.f, Latest.Tuck);
	Obj->TryGetBoolField(TEXT("head"), Latest.bHead);
	Obj->TryGetBoolField(TEXT("arms"), Latest.bArms);
	return true;
}
