#pragma once

#include "Bytes.h"
#include "Race.h"
#include <optional>

namespace dg
{
constexpr std::uint16_t Port = 28472;
constexpr int MaxPacket = 1152;

struct Address
{
    std::uint32_t ip = 0;
    std::uint16_t port = 0;
    bool operator==(const Address&) const = default;
};

struct Datagram
{
    Address to;
    Bytes data;
};

enum class Phase { Offline, Connecting, Lobby, Staging, Racing, Results };

// Same fixed-tick state machine for Unreal Sockets and the desktop loopback tests.
class Lan
{
public:
    Phase phase = Phase::Offline;
    bool hosting = false;
    Setup setup;
    std::vector<Driver> roster;
    std::optional<Race> race;
    int seat = 0;
    std::uint32_t round = 0;
    std::string message;
    std::vector<Datagram> outgoing;

    void host(const Driver& driver, Setup options, std::uint32_t id);
    void join(const Driver& driver, Address server, std::uint32_t id);
    bool start();
    void lobby();
    void leave();
    void step(Controls input);
    void receive(Address from, std::span<const std::uint8_t> payload);
    double age() const { return silent * Step; }

private:
    struct Peer
    {
        Address address;
        std::uint32_t id = 0, lastInput = 0, recovery = 0;
        int quiet = 0;
        bool ready = false, gone = false;
    };
    std::vector<Peer> peers;
    std::uint32_t localId = 0, hostId = 0, sequence = 0, latest = 0, recovery = 0;
    int silent = 0, loading = 0;
    Address hostAddress;
    Driver identity;
    void readClient(Address from, int type, std::uint32_t sender, std::uint32_t number,
                    std::uint32_t game, Reader& in);
    void readState(Reader& in, std::uint32_t game);
    void retire(int index);
    void broadcast();
    void close(const char* reason);
};
}
