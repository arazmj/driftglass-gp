#include "DriftSession.h"

#include "Common/UdpSocketBuilder.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "IPAddress.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

void FDriftSession::BeginLan(bool Host)
{
    FIPv4Address Remote;
    if (!Host && !FIPv4Address::Parse(Address,Remote))
    {
        Cursor = Rows.Find(EGridAction::IP);
        Buffer.Reset();
        Editing = JoinAfterEdit = true;
        return;
    }
    Socket = FUdpSocketBuilder(TEXT("DriftglassGP"))
        .AsNonBlocking()
        .BoundToEndpoint(FIPv4Endpoint(FIPv4Address::Any,Host ? dg::Port : 0))
        .WithReceiveBufferSize(262144)
        .Build();
    if (!Socket)
    {
        Notify(Host ? TEXT("Cannot host: check LAN access and UDP 28472.") : TEXT("Cannot open LAN socket. Check network access."));
        return;
    }
    const uint32 Id = FGuid::NewGuid().A | 1u;
    if (Host)
    {
        Net.host(Prefs.Driver,Options,Id);
        bool CanBindAll = false;
        auto LocalAddress = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->GetLocalHostAddr(*GLog,CanBindAll);
        LocalIP = LocalAddress->ToString(false);
        if (LocalIP == TEXT("0.0.0.0") || LocalIP.StartsWith(TEXT("127."))) LocalIP = TEXT("Use this computer's LAN address");
    }
    else Net.join(Prefs.Driver,{Remote.Value,dg::Port},Id);
    Sync();
}

void FDriftSession::Flush()
{
    if (!Socket) return;
    for (const auto& Packet : Net.outgoing)
    {
        auto Dest = FIPv4Endpoint(FIPv4Address(Packet.to.ip),Packet.to.port).ToInternetAddrIPV4();
        const int32 Count = static_cast<int32>(Packet.data.size());
        int32 Sent = 0;
        if (!Socket->SendTo(Packet.data.data(),Count,Sent,*Dest) || Sent != Count)
            Notify(TEXT("LAN send failed. Check the network and host address."));
    }
    Net.outgoing.clear();
}

void FDriftSession::Pump()
{
    if (!Socket) return;
    auto Source = FIPv4Endpoint(FIPv4Address::Any,0).ToInternetAddrIPV4();
    uint32 Pending = 0;
    for (int32 I = 0; I < 96 && Socket->HasPendingData(Pending); ++I)
    {
        uint8 Bytes[dg::MaxPacket + 1];
        int32 Count = 0;
        if (!Socket->RecvFrom(Bytes,sizeof(Bytes),Count,*Source))
        {
            Notify(TEXT("LAN receive failed. Check network access."));
            break;
        }
        uint32 Ip = 0;
        Source->GetIp(Ip);
        Net.receive({Ip,static_cast<uint16>(Source->GetPort())},{Bytes,static_cast<size_t>(Count)});
    }
    Sync();
}

void FDriftSession::Disconnect()
{
    if (!Socket) return;
    Net.leave();
    Flush();
    Socket->Close();
    ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
    Socket = nullptr;
    LastPhase = dg::Phase::Offline;
}

void FDriftSession::Sync()
{
    if (!Net.message.empty())
    {
        Notify(UTF8_TO_TCHAR(Net.message.c_str()));
        Net.message.clear();
    }
    const bool Changed = LastPhase != Net.phase;
    const bool TrackChanged = Options.course != Net.setup.course || Options.weather != Net.setup.weather;
    if (Net.phase != dg::Phase::Connecting && Net.phase != dg::Phase::Offline) Options = Net.setup;
    if (!Changed)
    {
        if (Net.phase == dg::Phase::Lobby && TrackChanged) PreviewCar();
        return;
    }
    const dg::Phase Before = LastPhase;
    LastPhase = Net.phase;
    switch (Net.phase)
    {
        case dg::Phase::Connecting: Open(EGridPage::Joining); break;
        case dg::Phase::Lobby: Open(EGridPage::Lobby); break;
        case dg::Phase::Staging: Grid(*Net.race); break;
        case dg::Phase::Racing:
            if (Before != dg::Phase::Staging) Grid(*Net.race);
            break;
        case dg::Phase::Results:
            if (Before != dg::Phase::Racing && Before != dg::Phase::Staging) Grid(*Net.race);
            Tape.record(*Net.race);
            Finish();
            break;
        case dg::Phase::Offline:
            Disconnect();
            Open(EGridPage::Lan,1);
            break;
    }
}
