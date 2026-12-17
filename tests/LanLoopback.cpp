#include "Test.h"
#include "Lan.h"
#include <chrono>
#include <set>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using Handle = SOCKET;
using AddrSize = int;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
using Handle = int;
using AddrSize = socklen_t;
#endif

using namespace dg;

namespace
{
struct TestPeer
{
    Lan lan;
    Address address;
    Handle sock;

    TestPeer()
    {
        sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
        REQUIRE(sock != INVALID_SOCKET);
        u_long nonblocking = 1;
        REQUIRE(ioctlsocket(sock, FIONBIO, &nonblocking) == 0);
#else
        REQUIRE(sock >= 0 && fcntl(sock, F_SETFL, O_NONBLOCK) == 0);
#endif
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(bind(sock, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == 0);
        AddrSize len = sizeof(local);
        REQUIRE(getsockname(sock, reinterpret_cast<sockaddr*>(&local), &len) == 0);
        address = {INADDR_LOOPBACK, ntohs(local.sin_port)};
    }
    ~TestPeer()
    {
#ifdef _WIN32
        closesocket(sock);
#else
        close(sock);
#endif
    }

    void flush(bool drop = false)
    {
        if (!drop) for (const auto& packet : lan.outgoing)
        {
            REQUIRE(packet.data.size() <= MaxPacket);
            sockaddr_in dest{};
            dest.sin_family = AF_INET;
            dest.sin_addr.s_addr = htonl(packet.to.ip);
            dest.sin_port = htons(packet.to.port);
            const int size = static_cast<int>(packet.data.size());
            REQUIRE(sendto(sock, reinterpret_cast<const char*>(packet.data.data()), size, 0,
                           reinterpret_cast<sockaddr*>(&dest), sizeof(dest)) == size);
        }
        lan.outgoing.clear();
    }

    void tick(bool drop = false)
    {
        for (;;)
        {
            sockaddr_in source{};
            AddrSize len = sizeof(source);
            std::uint8_t data[MaxPacket + 1];
            const auto count = recvfrom(sock, reinterpret_cast<char*>(data), sizeof(data), 0,
                                        reinterpret_cast<sockaddr*>(&source), &len);
            if (count < 0)
            {
#ifdef _WIN32
                REQUIRE(WSAGetLastError() == WSAEWOULDBLOCK);
#else
                REQUIRE(errno == EAGAIN || errno == EWOULDBLOCK);
#endif
                break;
            }
            lan.receive({ntohl(source.sin_addr.s_addr), ntohs(source.sin_port)},
                        {data, static_cast<std::size_t>(count)});
        }
        Controls input;
        if (lan.race) input = lan.race->autopilot(lan.race->cars[lan.seat]);
        lan.step(input);
        flush(drop);
    }
};

void advance(int ticks, auto drive, const Lan* untilResults = nullptr)
{
    // The OS still delivers real datagrams asynchronously while the simulated
    // clock runs much faster than real time. Give the loopback queue time to run.
    for (int i = 0; i < ticks; ++i)
    {
        drive();
        if (untilResults && untilResults->phase == Phase::Results) break;
        if (i%4 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void pair()
{
    TestPeer host, guest;
    host.lan.host({"Host", 1, 3}, {1, 1, 1, 1}, 1001);
    guest.lan.join({"Guest", 2, 6}, host.address, 1002);
    auto drive = [&] { guest.tick(); host.tick(); };
    advance(90,drive);
    REQUIRE(guest.lan.phase == Phase::Lobby && guest.lan.roster.size() == 2);
    REQUIRE(host.lan.start());
    advance(60,drive);
    REQUIRE(guest.lan.race && guest.lan.race->intro > 4.0 && guest.lan.race->setup.weather == 1);
    host.lan.race->intro = 0;
    int tick = 0;
    advance(90*60,[&] {
        host.tick(tick % 13 == 2);
        guest.tick(tick % 17 == 1);
        ++tick;
    },&guest.lan);
    REQUIRE(host.lan.phase == Phase::Results && guest.lan.phase == Phase::Results);
    REQUIRE(host.lan.race->standings() == guest.lan.race->standings());
    for (int i = 0; i < 2; ++i)
    {
        const double time = guest.lan.race->cars[i].finish;
        REQUIRE(time > 20 && std::abs(time - host.lan.race->cars[i].finish) < 0.001);
    }
    std::printf("UDP race: matching host/guest results %.3f / %.3f s with packet loss\n",
                host.lan.race->cars[0].finish, host.lan.race->cars[1].finish);
    host.lan.lobby();
    host.lan.setup.course = 2;
    advance(60,drive);
    REQUIRE(guest.lan.phase == Phase::Lobby && !guest.lan.race);
    REQUIRE(host.lan.start());
    advance(100,drive);
    REQUIRE(guest.lan.race && guest.lan.race->clock < 0 && guest.lan.race->track.id == 2 && guest.lan.round == 2);
    guest.lan.leave();
    guest.flush();
    advance(60,[&]{ host.tick(); });
    REQUIRE(host.lan.race->cars[1].retired);
    host.lan.lobby();
    guest.lan.join({"Guest", 2, 6}, host.address, 1003);
    advance(90,drive);
    REQUIRE(guest.lan.phase == Phase::Lobby);
    host.lan.leave();
    host.flush();
    advance(60,[&]{ guest.tick(); });
    REQUIRE(guest.lan.phase == Phase::Offline && !guest.lan.message.empty());
}

void fullGrid()
{
    std::array<TestPeer, 9> group;
    auto& host = group[0];
    host.lan.host({}, {0, 3, 1}, 2000);
    for (int i = 1; i < 8; ++i) group[i].lan.join({}, host.address, 2000 + i);
    auto drive = [&] { for (auto& peer : group) peer.tick(); };
    advance(90,drive);
    REQUIRE(host.lan.roster.size() == 8);
    group[8].lan.join({}, host.address, 2008);
    advance(60,drive);
    REQUIRE(group[8].lan.phase == Phase::Offline && !group[8].lan.message.empty());
    REQUIRE(host.lan.start());
    advance(780,drive);
    std::set<int> seats, paints;
    std::set<std::string> names;
    for (int i = 0; i < 8; ++i)
    {
        const auto& link = group[i].lan;
        REQUIRE(link.race && link.phase == Phase::Racing && link.race->cars.size() == 8);
        seats.insert(link.seat);
        names.insert(link.roster[link.seat].name);
        paints.insert(link.roster[link.seat].paint);
        for (const auto& c : link.race->cars) REQUIRE(c.speed > 0);
    }
    REQUIRE(seats.size() == 8 && names.size() == 8 && paints.size() == 8);
    for (int tick = 0; tick < 750; ++tick) group[1].lan.step({});
    REQUIRE(group[1].lan.phase == Phase::Offline);
    std::puts("Rematch, departure, reconnect, host loss, 8 active UDP seats, capacity limit and timeout passed");
}

void snapshotOrdering()
{
    Lan server, client;
    const Address host{INADDR_LOOPBACK, Port}, guest{INADDR_LOOPBACK, 42001};
    server.host({}, {0,1,1}, 4001);
    client.join({"Guest",1,2},host,4002);
    client.step({});
    server.receive(guest,client.outgoing[0].data);
    for (int i = 0; i < 9; ++i) server.step({});
    auto first = server.outgoing[0].data;
    client.receive(guest,first);
    REQUIRE(client.phase == Phase::Connecting);
    client.receive(host,first);
    REQUIRE(client.phase == Phase::Lobby && client.setup.course == 0);
    server.setup.course = 2;
    for (int i = 0; i < 9; ++i) server.step({});
    const auto& second = server.outgoing.back().data;
    client.receive(host,std::span(second).first(second.size()-1));
    REQUIRE(client.setup.course == 0);
    client.receive(host,second);
    client.receive(host,first);
    REQUIRE(client.setup.course == 2);
}
}

void lanTests()
{
#ifdef _WIN32
    WSADATA info;
    REQUIRE(WSAStartup(MAKEWORD(2,2), &info) == 0);
#endif
    pair();
    fullGrid();
    snapshotOrdering();
#ifdef _WIN32
    WSACleanup();
#endif
}
