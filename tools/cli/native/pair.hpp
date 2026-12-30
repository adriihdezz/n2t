#pragma once
#include "cli.hpp"
#include <cstddef>
#include <stdint.h>

namespace cli
{
struct PairCard {
    std::string transport, host, user;
    std::string fingerprint; // SSH SHA256 fingerprint or public TCP pin
    std::string network; // LAN or Tailscale, empty for a fixed host
    uint16_t port{};
    int qr_size{};
    // The QR may encode a secret. Keep the URI and PSK out of the text fields.
    std::vector<uint8_t> qr; // Row-major modules (1 dark, 0 light), no quiet zone
};

int pair_command(const Args &args); // Excludes the "pair" subcommand
int pair_gui(const std::vector<PairCard> &cards, std::size_t selected,
             const std::function<bool()> &enroll);
} // namespace cli
