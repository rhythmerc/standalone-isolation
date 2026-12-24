// iso_steam: the player's own copy of Alien: Isolation from Steam, without Steam's program (docs/SETUP.md).
//   login [--png <file>]     sign in by QR code, approved in the Steam phone app
//   owned <record>           ask whether the account owns the game and which DLC, and write it down for the port
//   list                     the depots
//   get <folder> [path]      download the Linux version (or what is under a path in it); goes on where it stopped
//   logout                   forget the sign-in
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <thread>

#include <qrcodegen.hpp>

#include "formats/png_writer.h"
#include "steam/fetch.h"
#include "steam/game.h"

namespace fs = std::filesystem;
using namespace iso;
using namespace iso::steam;

namespace {

int fail(const std::string& why) { return std::fprintf(stderr, "%s\n", why.c_str()), 1; }

fs::path folder() {
    if (const char* given = std::getenv("ISO_STEAM_FOLDER")) return given;
    const char* data = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    return (data && *data ? fs::path(data) : fs::path(home ? home : ".") / ".local/share") / "standalone-isolation/steam";
}
fs::path login_path() { return folder() / "login.txt"; }

void show(const std::string& url, const std::string& png) {
    const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(url.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int n = qr.getSize();
    auto dark = [&](int x, int y) { return x >= 0 && y >= 0 && x < n && y < n && qr.getModule(x, y); };
    for (int y = -2; y < n + 2; y += 2) { // (two rows a line, light on a dark terminal)
        for (int x = -2; x < n + 2; ++x) std::fputs(!dark(x, y) ? !dark(x, y + 1) ? "█" : "▀" : !dark(x, y + 1) ? "▄" : " ", stdout);
        std::fputs("\n", stdout);
    }
    if (!png.empty()) {
        const int side = (n + 8) * 10;
        std::vector<u32> pixels(size_t(side) * side);
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) pixels[size_t(y) * side + x] = dark(x / 10 - 4, y / 10 - 4) ? 0xff000000u : 0xffffffffu;
        const auto bytes = gt3r::encode_png(u32(side), u32(side), pixels);
        std::ofstream(png + ".part", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        std::error_code ec;
        fs::rename(png + ".part", png, ec);
    }
    std::fflush(stdout);
}

// The token is the account: its file is its owner's alone from the start.
bool keep_login(const std::string& account, const std::string& token) {
    std::error_code ec;
    fs::create_directories(folder(), ec);
    fs::permissions(folder(), fs::perms::owner_all, ec);
    fs::remove(login_path(), ec);
    { std::ofstream(login_path()).close(); }
    fs::permissions(login_path(), fs::perms::owner_read | fs::perms::owner_write, ec);
    if (ec) return false;
    std::ofstream f(login_path(), std::ios::trunc);
    f << account << "\n" << token << "\n";
    return bool(f.flush());
}

int login(const std::string& png) {
    // Steam closes a connection not logged on after about a minute; the login lives on at its end, so it is asked about on a
    // new one. A code that ends is followed by another, for ten minutes.
    const auto give_up = std::chrono::steady_clock::now() + std::chrono::minutes(10);
    std::unique_ptr<Client> c;
    std::string error;
    auto connected = [&] { return (c && c->connected()) || (c = std::make_unique<Client>())->connect(error); };
    while (std::chrono::steady_clock::now() < give_up) {
        Client::QrLogin qr;
        if (!connected() || !c->begin_qr_login("standalone-isolation", qr, error)) return fail(error);
        std::printf("Scan this in the Steam phone app (Steam Guard, Scan a QR code):\n");
        std::string shown;
        while (std::chrono::steady_clock::now() < give_up) {
            if (qr.challenge_url != shown) show(shown = qr.challenge_url, png);
            std::this_thread::sleep_for(std::chrono::milliseconds(int(qr.interval * 1000)));
            if (!connected()) return fail(error);
            Client::QrResult r;
            if (!c->poll_qr_login(qr, r, error)) {
                if (!c->connected()) continue;
                std::printf("That code ended (%s).\n", error.c_str());
                break;
            }
            if (!r.approved) continue;
            if (!keep_login(r.account_name, r.refresh_token)) return fail("the sign-in could not be kept in " + login_path().string());
            return std::printf("Signed in; good for %lld days.\n", (long long)((token_expiry(r.refresh_token) - std::time(nullptr)) / 86400)), 0;
        }
    }
    return fail("No one approved the sign-in.");
}

bool open(Client& client, Game& game, std::string& error) {
    std::ifstream f(login_path());
    std::string account, token;
    if (!std::getline(f, account) || !std::getline(f, token) || token.empty()) return error = "not signed in: iso_steam login", false;
    return client.connect(error) && client.log_on(token, error) && read_game(client, game, error);
}

int list() {
    Client client;
    Game game;
    std::string error;
    if (!open(client, game, error)) return fail(error);
    std::printf("%-8s %-8s %-9s %-14s %-12s %10s  %s\n", "depot", "dlc", "licensed", "systems", "language", "MB", "name");
    for (const Depot& d : game.depots)
        std::printf("%-8u %-8u %-9s %-14s %-12s %10.1f  %s%s\n", d.id, d.dlc_app, d.licensed ? "yes" : "no", d.systems.empty() ? "all" : d.systems.c_str(),
                    d.language.empty() ? "all" : d.language.c_str(), double(d.size) / 1e6, d.name.c_str(), d.ours() ? "" : " (not taken)");
    return 0;
}

int owned(const std::string& record) {
    Client client;
    Game game;
    std::string error;
    if (!open(client, game, error)) return fail(error);
    const std::optional<Owned> has = ask_owned(client, game, error);
    if (!has) return fail(error); // (an old record stays: Steam gave no answer)
    const bool wrote = write_owned(record, *has, "english");
    if (!has->game) return fail("this account does not own Alien: Isolation");
    if (!wrote) return fail("could not write " + record);
    return std::printf("owned, with %zu DLC\n", has->dlc.size()), 0;
}

int get(const std::string& to, const std::string& under) {
    Client client;
    Game game;
    std::string error;
    if (!open(client, game, error)) return fail(error);
    const std::optional<Owned> has = ask_owned(client, game, error);
    if (!has) return fail(error);
    if (!has->game) return fail("this account does not own Alien: Isolation");
    // A path in more than one depot is the later's: a DLC's over the game's.
    std::vector<std::unique_ptr<Manifest>> manifests;
    struct Wanted { const ManifestFile* file; const Depot* depot; };
    std::map<std::string, Wanted> files;
    for (Depot& d : game.depots) {
        if (!d.ours() || d.key.empty() || !(d.language.empty() || d.language == "english")) continue;
        std::optional<Manifest> m = depot_manifest(client, game, d, (folder() / "manifests").string(), error);
        if (!m) return fail("depot " + std::to_string(d.id) + ": " + error);
        manifests.push_back(std::make_unique<Manifest>(std::move(*m)));
        for (const ManifestFile& f : manifests.back()->files) {
            if (f.is_folder() || f.path.compare(0, under.size(), under) != 0) continue;
            if (!safe_path(f.path)) return fail("a path that leaves the folder: " + f.path);
            files[f.path] = {&f, &d};
        }
    }
    // What is done is noted by its hash, a few files at a time, so a download goes on where it stopped.
    std::error_code ec;
    fs::create_directories(to, ec);
    const std::string notes = to + "/.steam-done";
    std::set<std::string> done;
    { std::ifstream f(notes); for (std::string line; std::getline(f, line);) done.insert(line); }
    std::ofstream note(notes, std::ios::app);
    auto mark = [](const Wanted& w) { return hex(w.file->sha) + " " + w.file->path; };
    std::vector<Wanted> left;
    u64 total = 0;
    for (const auto& [path, w] : files) if (!done.count(mark(w)) || !fs::exists(to + "/" + path, ec) || fs::file_size(to + "/" + path, ec) != w.file->size) left.push_back(w), total += w.file->size;
    std::printf("%zu files, %zu to fetch, %.1f MB\n", files.size(), left.size(), double(total) / 1e6);
    FetchProgress progress;
    const std::atomic<bool> stop{false};
    const auto start = std::chrono::steady_clock::now();
    for (size_t at = 0; at < left.size();) {
        std::vector<FetchFile> some;
        const size_t from = at;
        for (u64 bytes = 0; at < left.size() && (some.empty() || bytes + left[at].file->size < 256'000'000) && some.size() < 200; at++) {
            bytes += left[at].file->size;
            some.push_back({left[at].file, &left[at].depot->key, left[at].depot->id, to + "/" + left[at].file->path});
        }
        if (!fetch_files(game.servers, some, progress, stop, error)) return fail(error);
        for (size_t i = from; i < at; i++) note << mark(left[i]) << "\n";
        if (!note.flush()) return fail("could not write " + notes);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("\r%.1f of %.1f MB, %.1f MB/s over the wire ", double(progress.done) / 1e6, double(total) / 1e6, double(progress.wire) / 1e6 / seconds), std::fflush(stdout);
    }
    return std::puts("\nall here"), 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "";
    if (what == "login" && (argc == 2 || (argc == 4 && !std::strcmp(argv[2], "--png")))) return login(argc == 4 ? argv[3] : "");
    if (what == "owned" && argc == 3) return owned(argv[2]);
    if (what == "list" && argc == 2) return list();
    if (what == "get" && (argc == 3 || argc == 4)) return get(argv[2], argc == 4 ? argv[3] : "");
    if (what == "logout" && argc == 2) { std::error_code ec; fs::remove(login_path(), ec); return ec ? fail(ec.message()) : 0; }
    return fail("iso_steam login [--png <file>] | owned <record> | list | get <folder> [path] | logout");
}
