#include "steam/game.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "base/file.h"

namespace iso::steam {

namespace {
u32 number(const std::string& s) { return u32(std::strtoul(s.c_str(), nullptr, 10)); }

HttpResponse cdn_get(const std::vector<Client::ContentServer>& servers, const std::string& path) {
    HttpResponse r;
    for (const Client::ContentServer& server : servers) {
        r = http_get((server.https ? "https://" : "http://") + server.host + path);
        if (r.status == 200) return r;
    }
    if (servers.empty()) r.error = "no content servers";
    return r;
}
} // namespace

bool read_game(Client& client, Game& out, std::string& error) {
    out = Game{};
    error.clear();
    const std::vector<Client::License> licenses = client.licenses(error);
    if (licenses.empty() && !error.empty()) return false;
    const std::map<u32, KeyValue> packages = licenses.empty() ? std::map<u32, KeyValue>{} : client.package_info(licenses, error);
    std::set<u32> depots_owned, apps_owned;
    for (const auto& [id, kv] : packages)
        for (const KeyValue& p : kv.children) {
            if (const KeyValue* d = p.find("depotids")) for (const KeyValue& one : d->children) depots_owned.insert(number(one.value));
            if (const KeyValue* a = p.find("appids")) for (const KeyValue& one : a->children) apps_owned.insert(number(one.value));
        }
    const std::map<u32, KeyValue> apps = client.app_info({out.app}, error);
    const auto info = apps.find(out.app);
    const KeyValue* depots = info == apps.end() ? nullptr : info->second.at("appinfo/depots");
    if (!depots) return error = error.empty() ? "Steam sent no depots for the game" : error, false;
    for (const KeyValue& d : depots->children) {
        if (d.key.empty() || !std::isdigit(static_cast<unsigned char>(d.key[0]))) continue; // branches, baselanguages
        Depot depot;
        depot.id = number(d.key);
        depot.name = d.get("name");
        depot.systems = d.get("config/oslist");
        depot.language = d.get("config/language");
        std::string gid = d.get("manifests/public/gid"); // (or older, the number itself)
        if (gid.empty()) gid = d.get("manifests/public");
        depot.manifest = std::strtoull(gid.c_str(), nullptr, 10);
        depot.size = std::strtoull(d.get("manifests/public/size", d.get("maxsize")).c_str(), nullptr, 10);
        depot.dlc_app = number(d.get("dlcappid"));
        depot.from_app = number(d.get("depotfromapp"));
        depot.licensed = depots_owned.count(depot.id) > 0 || (depot.dlc_app && apps_owned.count(depot.dlc_app) > 0);
        out.depots.push_back(depot);
    }
    std::stable_sort(out.depots.begin(), out.depots.end(), [](const Depot& a, const Depot& b) { return !a.dlc_app && b.dlc_app; });
    out.servers = client.content_servers(error);
    std::stable_sort(out.servers.begin(), out.servers.end(), [](const auto& a, const auto& b) { return a.load < b.load; });
    if (out.servers.empty()) return error = error.empty() ? "Steam listed no content servers" : error, false;
    return true;
}

std::optional<Owned> ask_owned(Client& client, Game& game, std::string& error) {
    Owned owned;
    size_t own = 0, given = 0;
    for (Depot& d : game.depots) {
        if (!d.ours()) continue;
        s32 result = 0;
        const std::optional<Bytes> key = client.depot_key(game.app, d.id, result);
        if (!key && result != 15 /* access denied */) return error = "no answer for depot " + std::to_string(d.id) + ": " + Client::eresult_name(result), std::nullopt;
        if (key) d.key = *key;
        if (!d.dlc_app) own++, given += key.has_value();
        else if (key && std::find(owned.dlc.begin(), owned.dlc.end(), d.dlc_app) == owned.dlc.end()) owned.dlc.push_back(d.dlc_app);
    }
    owned.game = own > 0 && given == own;
    return owned;
}

bool write_owned(const std::string& path, const Owned& owned, const std::string& language) {
    if (!owned.game) return std::remove(path.c_str()), false;
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    std::fprintf(f, "app %u\nlanguage %s\n", kAlienIsolation, language.c_str());
    for (const u32 dlc : owned.dlc) std::fprintf(f, "dlc %u\n", dlc);
    const bool wrote = !std::ferror(f);
    return std::fclose(f) == 0 && wrote;
}

bool safe_path(const std::string& path) {
    if (path.empty() || path[0] == '/' || path.find('\\') != std::string::npos || path.find(':') != std::string::npos || path.find('\0') != std::string::npos) return false;
    for (size_t at = 0; at <= path.size();) {
        const size_t end = std::min(path.find('/', at), path.size());
        if (path.compare(at, end - at, "..") == 0) return false;
        at = end + 1;
    }
    return true;
}

std::optional<Manifest> depot_manifest(Client& client, const Game& game, Depot& d, const std::string& cache, std::string& error) {
    if (d.key.empty()) {
        s32 result = 0;
        const std::optional<Bytes> key = client.depot_key(game.app, d.id, result);
        if (!key) {
            error = "no key: " + Client::eresult_name(result);
            return std::nullopt;
        }
        d.key = *key;
    }
    const std::string kept = cache + "/" + std::to_string(d.id) + "_" + std::to_string(d.manifest) + ".manifest";
    std::optional<Bytes> raw = gt3r::read_host_file(kept);
    if (!raw) {
        const u64 code = client.manifest_request_code(game.app, d.id, d.manifest, "public", error);
        if (!code) return std::nullopt;
        HttpResponse r = cdn_get(game.servers, "/depot/" + std::to_string(d.id) + "/manifest/" + std::to_string(d.manifest) + "/5/" + std::to_string(code));
        if (r.status != 200) {
            error = "manifest: " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error);
            return std::nullopt;
        }
        gt3r::host_make_dir(cache);
        gt3r::write_host_file(kept, r.body);
        raw = std::move(r.body);
    }
    try {
        return read_manifest(*raw, d.key);
    } catch (const std::exception& e) {
        gt3r::host_remove(kept); // (read again next time)
        error = e.what();
        return std::nullopt;
    }
}

} // namespace iso::steam
