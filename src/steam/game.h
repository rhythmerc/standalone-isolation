#pragma once
// Alien: Isolation as a Steam account has it (docs/SETUP.md): the depots of its Linux version, which of them the account
// owns, and their files.

#include <optional>
#include <string>
#include <vector>

#include "steam/client.h"
#include "steam/depot.h"
#include "steam/net.h"

namespace iso::steam {

inline constexpr u32 kAlienIsolation = 214490;

struct Depot {
    u32 id = 0;
    std::string name, systems, language; // systems: "linux", "windows,macos"; empty: all. language: empty: all
    u64 manifest = 0; // the public branch's; 0: no files
    u64 size = 0;
    u32 dlc_app = 0; // the DLC it belongs to; 0: the game's own
    u32 from_app = 0; // another app's depot, shared
    bool licensed = false; // a license of the account's lists it
    Bytes key; // once Steam gave it
    bool ours() const { return manifest && !from_app && (systems.empty() || systems.find("linux") != std::string::npos); }
};

struct Game {
    u32 app = kAlienIsolation;
    std::vector<Depot> depots; // the game's own first, then the DLC's
    std::vector<Client::ContentServer> servers; // the least loaded first
};

// The game's depots, from a client logged on. False, with `error` set, when Steam does not say.
bool read_game(Client& client, Game& out, std::string& error);

// What the account owns, by Steam's own answer: it gives a depot's key only to an account that owns the depot. The keys of
// the Linux version's depots are asked for and kept. No answer (a timeout) is an error, not a no.
struct Owned {
    bool game = false;
    std::vector<u32> dlc;
};
std::optional<Owned> ask_owned(Client& client, Game& game, std::string& error);

// The record the port's stand-in for Steam's library reads (tools/steam/standin.c). Not owned: the old one is removed.
bool write_owned(const std::string& path, const Owned& owned, const std::string& language);

// A depot's manifest: from `cache` (a folder) when it was read before, else from a content server, then kept there.
std::optional<Manifest> depot_manifest(Client& client, const Game& game, Depot& depot, const std::string& cache, std::string& error);

// Whether a manifest's path stays inside the folder it is put in.
bool safe_path(const std::string& path);

} // namespace iso::steam
