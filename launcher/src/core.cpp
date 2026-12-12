// Peanuts Native for Linux — the launcher's model (core.hpp).
#include "core.hpp"
#include "extras.hpp"
#include <functional>
#include <sys/stat.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <regex>
#include <set>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace pn {
Paths P; Config C; Catalog CAT; Library LIB;

static double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---------- helpers ----------
std::string home() { const char *h = getenv("HOME"); return h && *h ? h : "/tmp"; }
bool is_file(const std::string &p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
bool is_dir(const std::string &p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool mkdirs(const std::string &p) {
    if (p.empty() || is_dir(p)) return true;
    std::string parent = dirname_of(p);
    if (parent != p && !mkdirs(parent)) return false;
    return mkdir(p.c_str(), 0755) == 0 || errno == EEXIST;
}
std::string read_file(const std::string &p, size_t max) {
    FILE *f = fopen(p.c_str(), "rb"); if (!f) return "";
    std::string s; char b[65536]; size_t n;
    while (s.size() < max && (n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    fclose(f); return s;
}
bool write_file(const std::string &p, const std::string &s) {
    mkdirs(dirname_of(p));
    std::string tmp = p + ".tmp"; FILE *f = fopen(tmp.c_str(), "wb"); if (!f) return false;
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size(); ok = fclose(f) == 0 && ok;
    return ok && rename(tmp.c_str(), p.c_str()) == 0;
}
std::string basename_of(const std::string &p) { size_t k = p.find_last_of('/'); return k == std::string::npos ? p : p.substr(k + 1); }
std::string dirname_of(const std::string &p) { size_t k = p.find_last_of('/'); return k == std::string::npos ? "." : k == 0 ? "/" : p.substr(0, k); }
std::string lower(std::string s) { for (auto &c : s) c = (char)tolower((unsigned char)c); return s; }
std::string trim(const std::string &s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }
std::vector<std::string> split(const std::string &s, char c) { std::vector<std::string> v; size_t a = 0, b; while ((b = s.find(c, a)) != std::string::npos) { v.push_back(s.substr(a, b - a)); a = b + 1; } v.push_back(s.substr(a)); return v; }
std::string human_size(uint64_t b) { char t[32]; if (b >= (1ull << 30)) snprintf(t, sizeof t, "%.1f GB", b / 1073741824.0); else snprintf(t, sizeof t, "%.0f MB", b / 1048576.0); return t; }
std::string now_stamp() { time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm); char b[32]; strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm); return b; }
std::string version_display(uint32_t v) { return v ? "v" + std::to_string(v) : "base game"; }

// ---------- paths ----------
void Paths::init() {
    char exe[4096]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1); exe[n > 0 ? n : 0] = 0;
    const char *ad = getenv("APPDIR");
    std::string usr = ad && *ad ? std::string(ad) + "/usr" : dirname_of(dirname_of(exe));   // <usr>/bin/peanuts-native
    appdir = ad && *ad ? ad : dirname_of(usr);
    bin = usr + "/bin"; share = usr + "/share/peanuts-native"; python = usr + "/python/bin/python3"; dotnet = usr + "/lib/dotnet";
    engine_src = share + "/engine";
    const char *x = getenv("XDG_DATA_HOME"); data = (x && *x ? std::string(x) : home() + "/.local/share") + "/peanuts-native";
    x = getenv("XDG_CONFIG_HOME"); config = (x && *x ? std::string(x) : home() + "/.config") + "/peanuts-native";
    x = getenv("XDG_CACHE_HOME"); cache = (x && *x ? std::string(x) : home() + "/.cache") + "/peanuts-native";
    // A packaged test edition keeps game saves, build output and configuration
    // separate even when Steam launches it without an environment override.
    if (is_file(share + "/EXPERIMENTAL")) {
        data += "-lab";
        config += "-lab";
        cache += "-lab";
    }
    // The official launcher checks its own stamp before every Steam launch.
    // Share the library and saves, but never replace another edition's engine.
    engine = data + "/engine-handheld"; logs = data + "/logs";
    version = trim(read_file(share + "/VERSION")); if (version.empty()) version = "dev";
    engine_version = trim(read_file(engine_src + "/PNL_ENGINE_VERSION"));
    mkdirs(data); mkdirs(config); mkdirs(cache); mkdirs(logs);
}

// ---------- settings ----------
void Config::load() {
    kv.clear();
    for (auto &l : split(read_file(P.config + "/settings.ini"), '\n')) {
        if (l.empty() || l[0] == '#') continue;
        size_t e = l.find('='); if (e == std::string::npos) continue;
        std::string v = l.substr(e + 1);
        for (size_t i = 0; (i = v.find("\\n", i)) != std::string::npos;) { v.replace(i, 2, "\n"); i++; }
        kv[trim(l.substr(0, e))] = v;
    }
}
void Config::save() const {
    std::string s = "# Peanuts Native settings\n";
    for (auto &p : kv) { std::string v = p.second; for (size_t i = 0; (i = v.find('\n', i)) != std::string::npos;) { v.replace(i, 1, "\\n"); i += 2; } s += p.first + "=" + v + "\n"; }
    write_file(P.config + "/settings.ini", s);
}
std::string Config::get(const std::string &k, const std::string &def) const { auto i = kv.find(k); return i == kv.end() ? def : i->second; }
bool Config::on(const std::string &k, bool def) const { auto i = kv.find(k); return i == kv.end() ? def : i->second == "1" || i->second == "true"; }
int Config::num(const std::string &k, int def) const { auto i = kv.find(k); return i == kv.end() || i->second.empty() ? def : atoi(i->second.c_str()); }
void Config::set(const std::string &k, const std::string &v) { kv[k] = v; save(); }
std::string Config::game(const std::string &tid, const std::string &k, const std::string &def) const { auto i = kv.find(tid + "." + k); return i != kv.end() ? i->second : get(k, def); }

// ---------- processes ----------
static std::vector<std::string> merged_env(const std::vector<std::string> &extra) {
    std::map<std::string, std::string> m; std::vector<std::string> order;
    for (char **e = environ; *e; e++) { std::string s = *e; size_t k = s.find('='); if (k == std::string::npos) continue; std::string key = s.substr(0, k); if (!m.count(key)) order.push_back(key); m[key] = s; }
    for (auto &s : extra) { size_t k = s.find('='); if (k == std::string::npos) continue; std::string key = s.substr(0, k); if (!m.count(key)) order.push_back(key); m[key] = s; }
    std::vector<std::string> out; for (auto &k : order) out.push_back(m[k]); return out;
}
pid_t spawn(const std::vector<std::string> &argv, const std::vector<std::string> &env, int out_fd, bool own_group) {
    std::vector<std::string> envs = merged_env(env);
    std::vector<char *> a, e; for (auto &s : argv) a.push_back((char *)s.c_str()); a.push_back(nullptr);
    for (auto &s : envs) e.push_back((char *)s.c_str()); e.push_back(nullptr);
    std::string path; for (auto &s : envs) if (s.rfind("PATH=", 0) == 0) path = s.substr(5);
    pid_t pid = fork();
    if (pid == 0) {
        if (own_group) setpgid(0, 0);
        int dn = open("/dev/null", O_RDWR); dup2(dn, 0);
        int o = out_fd >= 0 ? out_fd : dn; dup2(o, 1); dup2(o, 2);
        for (int fd = 3; fd < 1024; fd++) close(fd);
        signal(SIGPIPE, SIG_DFL); signal(SIGCHLD, SIG_DFL);
        if (argv[0].find('/') != std::string::npos) execve(a[0], a.data(), e.data());
        else for (auto &d : split(path, ':')) { std::string p = (d.empty() ? "." : d) + "/" + argv[0]; execve(p.c_str(), a.data(), e.data()); }
        _exit(127);
    }
    return pid;
}
int run_capture(const std::vector<std::string> &argv, const std::vector<std::string> &env, std::string &out) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = spawn(argv, env, p[1], false); close(p[1]);
    out.clear(); char b[8192]; ssize_t n; while ((n = read(p[0], b, sizeof b)) > 0) out.append(b, (size_t)n); close(p[0]);
    if (pid < 0) return -1;
    int st = 0; while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
}

void Job::add_line(const std::string &l0) {
    std::string l = l0; while (!l.empty() && (l.back() == '\r' || l.back() == '\n')) l.pop_back();
    std::lock_guard<std::mutex> g(mu);
    lines.push_back(l); while (lines.size() > 400) lines.pop_front();
    if (l.find("[RED]") != std::string::npos || l.rfind("error:", 0) == 0) { errors.push_back(l); if (errors.size() > 40) errors.erase(errors.begin()); }
}
void Job::cancel() {
    cancelled = true; pid_t p = pid;
    if (p > 0) { kill(-p, SIGTERM); kill(p, SIGTERM); std::thread([p] { sleep(4); kill(-p, SIGKILL); kill(p, SIGKILL); }).detach(); }
}
std::shared_ptr<Job> start_job(const std::string &title, const std::string &log_path, std::vector<Step> steps) {
    auto j = std::make_shared<Job>(); j->title = title; j->log_path = log_path; j->running = true; j->started = now_s();
    std::thread([j, steps] {
        int rc = 0;
        for (auto &s : steps) { if (j->cancelled) { rc = 130; break; } rc = s(*j); if (rc) break; }
        if (j->cancelled && !rc) rc = 130;
        j->rc = rc; j->ended = now_s(); j->running = false; j->done = true;
    }).detach();
    return j;
}
int job_run(Job &j, const std::vector<std::string> &argv, const std::vector<std::string> &env, std::function<void(Job &, const std::string &)> on_line) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return -1;
    FILE *log = j.log_path.empty() ? nullptr : fopen(j.log_path.c_str(), "ab");
    if (log) { fprintf(log, "+"); for (auto &a : argv) fprintf(log, " %s", a.c_str()); fprintf(log, "\n"); fflush(log); }
    pid_t pid = spawn(argv, env, p[1], true); close(p[1]);
    j.pid = pid;
    std::string buf; char b[4096]; ssize_t n;
    while ((n = read(p[0], b, sizeof b)) > 0) {
        if (log) { fwrite(b, 1, (size_t)n, log); fflush(log); }
        buf.append(b, (size_t)n);
        size_t k;
        while ((k = buf.find_first_of("\n\r")) != std::string::npos) {
            std::string line = buf.substr(0, k); buf.erase(0, k + 1);
            if (line.empty()) continue;
            j.add_line(line); if (on_line) on_line(j, line);
        }
    }
    if (!buf.empty()) { j.add_line(buf); if (on_line) on_line(j, buf); }
    close(p[0]);
    int st = 0; if (pid > 0) while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    j.pid = -1;
    int rc = pid < 0 ? 127 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    if (log) { fprintf(log, "(exit code %d)\n", rc); fclose(log); }
    return rc;
}

// ---------- catalog ----------
void Catalog::load(const std::string &path) {
    by_tid.clear();
    for (auto &l : split(read_file(path), '\n')) {
        if (l.empty() || l[0] == '#') continue;
        auto c = split(l, '\t'); if (c.size() < 4) continue;
        CatalogEntry e; e.tid = c[0]; e.name = c[1]; e.companion = c[3] == "1";
        for (auto &b : split(c[2], ',')) { size_t k = b.find('='); if (k == std::string::npos) continue; e.builds.push_back({b.substr(0, k), (uint32_t)strtoul(b.c_str() + k + 1, nullptr, 10)}); }
        by_tid[e.tid] = e;
    }
}
const CatalogEntry *Catalog::find(const std::string &tid) const { auto i = by_tid.find(tid); return i == by_tid.end() ? nullptr : &i->second; }
std::string Game::supported_versions() const {
    if (!cat) return "";
    std::string s; for (auto &b : cat->builds) { if (!s.empty()) s += ", "; s += b.first; }
    return s;
}

// ---------- tools ----------
static std::vector<std::string> tool_env() {
    std::string path = P.bin + ":" + P.dotnet + ":" + (getenv("PATH") ? getenv("PATH") : "/usr/bin:/bin");
    return {"PATH=" + path, "NX_IMPORTER=" + P.bin + "/nximport_cli", "NX_KEYS=" + C.get("keys"), "DOTNET_ROOT=" + P.dotnet,
            "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1", "DOTNET_CLI_TELEMETRY_OPTOUT=1", "DOTNET_NOLOGO=1", "DOTNET_gcServer=0",
            "PYTHONUNBUFFERED=1", "PYTHONUTF8=1", "PYTHONDONTWRITEBYTECODE=1", "PYTHONNOUSERSITE=1",
            "DM_PACKER_COMMIT=" + trim(read_file(P.engine + "/PNL_UPSTREAM_COMMIT")),   // pack.tsv's packer row (no git in the engine copy)
            "PNL_JAVA=" + dirname_of(P.bin) + "/lib/jre/bin/java", "PNL_MODPORT_JAR=" + P.share + "/modport.jar"};   // mod ports (pnl_tool.py import-mod)   // pack.tsv's packer row (no git in the engine copy)
}
bool keys_ok() { std::string k = C.get("keys"); return is_file(k) && read_file(k, 1 << 16).find("header_key") != std::string::npos; }
bool tools_ok(std::string *why) {
    struct { const char *what; std::string path; } need[] = {{"the game player", P.bin + "/peanuts-run"}, {"the importer", P.bin + "/nximport_cli"},
        {"Python", P.python}, {".NET", P.dotnet + "/dotnet"}, {"spirv-val", P.bin + "/spirv-val"}};
    for (auto &n : need) if (!is_file(n.path)) { if (why) *why = std::string(n.what) + " is missing (" + n.path + ")"; return false; }
    return true;
}
bool engine_ok() {
    bool ok = !P.engine_version.empty() && trim(read_file(P.engine + "/PNL_ENGINE_VERSION")) == P.engine_version && is_file(P.engine + "/peanuts/scripts/peanuts_build.py");
    // The copy's content (PNL_ENGINE_STAMP: the upstream commit and the port's edits) can change while the build identity stays: then it is copied again
    // (the Prepare step, a minute), and games built before stay ready
    std::string stamp = trim(read_file(P.engine_src + "/PNL_ENGINE_STAMP"));
    if (ok && !stamp.empty() && trim(read_file(P.engine + "/PNL_ENGINE_STAMP")) != stamp) ok = false;
    // The launcher's helper is not part of the build engine's identity: a newer release brings a newer one without a rebuild of the games
    // and so are the files PNL_ENGINE_SYNC lists (fixes that need no rebuild of games already built, e.g. a game's patches for an update it gained)
    if (ok) {
        std::vector<std::string> files = {"pnl_tool.py"};
        for (auto &l : split(read_file(P.engine_src + "/PNL_ENGINE_SYNC"), '\n')) { std::string f = trim(l); if (!f.empty() && f[0] != '#' && f.find("..") == std::string::npos) files.push_back(f); }
        for (auto &f : files) { std::string mine = read_file(P.engine_src + "/" + f, 16 << 20); if (!mine.empty() && read_file(P.engine + "/" + f, 16 << 20) != mine) write_file(P.engine + "/" + f, mine); }
    }
    return ok;
}
std::shared_ptr<Job> prepare_engine_job() {
    return start_job("Preparing the build engine", P.logs + "/engine.log", {
        [](Job &j) { j.set_phase("Copying the build tools (one time, about a minute)"); std::string tmp = P.engine + ".new";
                     return job_run(j, {"sh", "-c", "rm -rf \"$1\" && cp -a \"$2\" \"$1\"", "sh", tmp, P.engine_src}, {}); },
        [](Job &j) { j.set_phase("Finishing");   // the prebuilt importer, Oodle worker and Python modules are newer than their sources (peanuts_build.py rebuilds older ones)
                     std::string tmp = P.engine + ".new";
                     return job_run(j, {"sh", "-c", "find \"$1/peanuts/.build\" -type f -exec touch {} + 2>/dev/null; rm -rf \"$2.old\"; [ ! -e \"$2\" ] || mv \"$2\" \"$2.old\"; mv \"$1\" \"$2\" && rm -rf \"$2.old\"",
                                        "sh", tmp, P.engine}, {}); },
        [](Job &j) { j.set_phase("Fonts"); mkdirs(P.data + "/fonts");   // the shared-font stand-ins (GameFonts.java): the host serves them unless firmware fonts are set
                     clocks_installer_path();   // the max-clocks installer beside the data, for a terminal (README)
                     return job_run(j, {"sh", "-c", "cp -f \"$1\"/standard.ttf \"$1\"/nintendo_ext.ttf \"$2\"/ 2>/dev/null; true", "sh", P.share + "/fonts", P.data + "/fonts"}, {}); },
    });
}
std::shared_ptr<Job> extract_fonts_job(const std::string &firmware) {
    std::string out = P.data + "/firmware/fonts";
    return start_job("Reading the firmware", P.logs + "/firmware.log", {
        [firmware, out](Job &j) { j.set_phase("Taking the console's fonts from your firmware"); mkdirs(out);
            return job_run(j, {P.bin + "/nximport_cli", "--keys", C.get("keys"), "fonts", firmware, out}, tool_env()); },
    });
}
std::vector<std::string> detect_keys() {
    std::string h = home();
    std::vector<std::string> c = {h + "/.switch/prod.keys", h + "/.local/share/eden/keys/prod.keys", h + "/.local/share/citron/keys/prod.keys",
        h + "/.local/share/yuzu/keys/prod.keys", h + "/.local/share/suyu/keys/prod.keys", h + "/.local/share/sudachi/keys/prod.keys",
        h + "/.config/Ryujinx/system/prod.keys", h + "/.var/app/io.github.ryubing.Ryujinx/config/Ryujinx/system/prod.keys",
        h + "/Emulation/bios/switch/prod.keys", h + "/Emulation/bios/yuzu/prod.keys", h + "/Emulation/bios/eden/keys/prod.keys",
        h + "/.var/app/dev.eden_emu.eden/data/eden/keys/prod.keys", h + "/Documents/prod.keys", h + "/Downloads/prod.keys"};
    std::vector<std::string> out; for (auto &p : c) if (is_file(p)) out.push_back(p); return out;
}

// ---------- the library ----------
std::string builds_root() { std::string b = C.get("builds_dir"); return b.empty() ? P.data + "/builds" : b; }
static bool game_ext(const std::string &n, bool *nup) {
    std::string l = lower(n); auto ends = [&](const char *e) { size_t k = strlen(e); return l.size() > k && l.compare(l.size() - k, k, e) == 0; };
    *nup = ends(".nup");
    return *nup || ends(".nsp") || ends(".xci") || ends(".nsz") || ends(".xcz");
}
static void walk(const std::string &dir, int depth, std::vector<std::pair<std::string, uint64_t>> &out) {
    DIR *d = opendir(dir.c_str()); if (!d) return;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name; if (n.empty() || n[0] == '.') continue;
        std::string p = dir + "/" + n; struct stat st; if (stat(p.c_str(), &st)) continue;
        bool nup;
        if (S_ISDIR(st.st_mode)) { if (depth < 4) walk(p, depth + 1, out); }
        else if (S_ISREG(st.st_mode) && game_ext(n, &nup)) out.push_back({p, (uint64_t)st.st_size});
    }
    closedir(d);
}
struct ProbeLine { std::string title, app, kind, name; uint32_t version; };
static std::map<std::string, std::vector<ProbeLine>> load_probe_cache() {
    std::map<std::string, std::vector<ProbeLine>> m;
    for (auto &l : split(read_file(P.cache + "/probe.tsv", 16 << 20), '\n')) {
        auto c = split(l, '\t'); if (c.size() != 6) continue;
        m[c[0]].push_back({c[1], c[2], c[3], c[5], (uint32_t)strtoul(c[4].c_str(), nullptr, 10)});
    }
    return m;
}
static std::string cache_key(const std::string &p) { struct stat st; if (stat(p.c_str(), &st)) return p; return p + "|" + std::to_string(st.st_size) + "|" + std::to_string(st.st_mtime); }

static void read_build(Game &g, const std::string &root) {
    g.build_dir = root + "/" + g.tid;
    g.pack_dir.clear(); g.nup.clear(); g.direct_manifest.clear(); g.built_version.clear();
    std::string pack = g.build_dir + "/" + g.tid + "-work/android-pack";
    std::string tsv = read_file(pack + "/pack.tsv");
    if (!tsv.empty()) {
        std::string romfs;
        for (auto &l : split(tsv, '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "version") g.built_version = c[1]; if (c.size() >= 2 && c[0] == "romfs") romfs = c[1]; }
        size_t k = romfs.find(".nup:");
        std::string nup = k == std::string::npos ? "" : g.build_dir + "/" + romfs.substr(0, k + 4);
        if (is_file(g.build_dir + "/.pnl-built")) {
            if (romfs == "nsp-direct.tsv:romfs") {
                g.direct_manifest = g.build_dir + "/direct [" + g.tid + "]/nsp-direct.tsv";
                if (is_file(g.direct_manifest)) g.pack_dir = pack;
            } else if (k != std::string::npos && romfs.substr(0, k).find('/') == std::string::npos && is_file(nup)) { g.pack_dir = pack; g.nup = nup; }
        }
    }
    if (!g.cat) g.state = GameState::Unsupported;
    else if (g.pack_dir.empty()) g.state = GameState::NeedsBuild;
    else {
        std::string stamp = trim(read_file(g.build_dir + "/.pnl-built"));   // "<engine version> <game version>"
        std::string mk = code_mods_key(g.tid);
        bool same = stamp == P.engine_version + " " + std::to_string(g.version) + (mk.empty() ? "" : " " + mk);
        g.state = same ? GameState::Ready : GameState::NeedsRebuild;
    }
    std::string icon = P.cache + "/icons/" + g.tid + ".png";
    g.icon_path = is_file(icon) ? icon : "";
}

void refresh_build(Game &g) { read_build(g, builds_root()); }

bool benchmark_pair(const Game &direct, Game &upstream) {
    if (direct.state != GameState::Ready || direct.direct_manifest.empty()) return false;
    upstream = direct;
    read_build(upstream, P.data + "/upstream");
    if (upstream.state != GameState::Ready || upstream.nup.empty() ||
        upstream.built_version != std::to_string(direct.version) ||
        upstream.built_version != direct.built_version) return false;
    // Reject stale copies, including packs for a different game or shader compiler.
    auto signature = [](const Game &g) {
        std::map<std::string, std::string> fields;
        for (auto &line : split(read_file(g.pack_dir + "/pack.tsv"), '\n')) {
            auto row = split(line, '\t');
            if (row.size() == 2 && (row[0] == "title_id" || row[0] == "shaders" || row[0] == "packer"))
                fields[row[0]] = row[1];
            if (row.size() == 2 && row[0] == "build" && row[1].starts_with("main="))
                fields["main"] = row[1].substr(5);
        }
        return fields;
    };
    auto sig = signature(direct);
    return sig.size() == 4 && sig["title_id"] == direct.tid && !sig["main"].empty() &&
           !sig["packer"].empty() && sig == signature(upstream);
}

void Library::rescan() {
    if (scanning.exchange(true)) return;
    std::thread([this] {
        companion_autoimport();
        std::string dir = C.get("games_dir"); std::string keys = C.get("keys");
        std::vector<std::pair<std::string, uint64_t>> files; if (is_dir(dir)) walk(dir, 0, files);
        // the updates & DLC folder (Settings): its updates and add-ons join the games of the games folder; a game only there is not listed
        std::set<std::string> extra;
        std::string ud = C.get("updates_dir");
        if (!ud.empty() && is_dir(ud)) {
            std::vector<std::pair<std::string, uint64_t>> more; walk(ud, 0, more);
            std::set<std::string> have; for (auto &f : files) have.insert(f.first);
            for (auto &f : more) if (!have.count(f.first)) { files.push_back(f); extra.insert(f.first); }
        }
        std::sort(files.begin(), files.end());
        scan_total = (int)files.size(); scan_done = 0;
        auto cache = load_probe_cache(); std::map<std::string, std::vector<ProbeLine>> found;
        std::vector<std::string> to_probe;
        for (auto &f : files) { auto key = cache_key(f.first); auto it = cache.find(key); if (it != cache.end()) { found[f.first] = it->second; scan_done++; } else to_probe.push_back(f.first); }
        // probe the new files: .nup through pnl_tool.py, the rest with the importer, a few at a time
        static const std::regex FILE_RE(R"(^(.+)  \((\d+) titles?, [0-9.]+s\)$)");
        static const std::regex TITLE_RE(R"re(^\s+title ([0-9A-Fa-f]{16})\s+app ([0-9A-Fa-f]{16})\s+kind (\S+)\s+version (\d+)\s+name "(.*)"\s+publisher ".*"\s*$)re");
        std::vector<std::string> batch;
        auto flush = [&] {
            if (batch.empty()) return;
            std::vector<std::string> argv = {P.bin + "/nximport_cli", "--keys", keys, "probe"}; argv.insert(argv.end(), batch.begin(), batch.end());
            std::string out; run_capture(argv, tool_env(), out);
            std::string cur; std::smatch m;
            for (auto &l : split(out, '\n')) {
                if (std::regex_match(l, m, FILE_RE)) { cur = m[1]; found[cur]; continue; }
                if (!cur.empty() && std::regex_match(l, m, TITLE_RE)) found[cur].push_back({std::string(m[1]), std::string(m[2]), std::string(m[3]), std::string(m[5]), (uint32_t)strtoul(std::string(m[4]).c_str(), nullptr, 10)});
            }
            for (auto &b : batch) if (!found.count(b)) found[b] = {};   // unreadable (wrong keys?): remembered as nothing
            scan_done += (int)batch.size(); batch.clear();
        };
        for (auto &f : to_probe) {
            bool nup; game_ext(f, &nup);
            if (nup) {
                std::string out; run_capture({P.python, P.engine + "/pnl_tool.py", "probe-nup", f}, tool_env(), out);
                ProbeLine pl{}; pl.kind = "nup";
                for (auto &l : split(out, '\n')) { size_t k = l.find(' '); if (k == std::string::npos) continue; std::string key = l.substr(0, k), v = l.substr(k + 1);
                    if (key == "title") pl.title = v; else if (key == "app") pl.app = v; else if (key == "version") pl.version = (uint32_t)atoi(v.c_str()); else if (key == "name") pl.name = v; }
                found[f] = pl.app.empty() ? std::vector<ProbeLine>{} : std::vector<ProbeLine>{pl}; scan_done++;
            } else { batch.push_back(f); if (batch.size() >= 8) flush(); }
        }
        flush();
        { int bad = 0; for (auto &f : files) if (found[f.first].empty()) bad++; unreadable = bad; }
        // the cache, again
        std::string cs; for (auto &f : files) for (auto &pl : found[f.first]) cs += cache_key(f.first) + "\t" + pl.title + "\t" + pl.app + "\t" + pl.kind + "\t" + std::to_string(pl.version) + "\t" + pl.name + "\n";
        write_file(P.cache + "/probe.tsv", cs);
        // group by application
        std::map<std::string, Game> by;
        for (auto &f : files) for (auto &pl : found[f.first]) {
            std::string app = pl.app; for (auto &c : app) c = (char)toupper((unsigned char)c);
            if (app.size() != 16) continue;
            if (extra.count(f.first) && pl.kind != "update" && pl.kind != "dlc") continue;   // a base game or .nup in the updates folder: not taken from there
            Game &g = by[app]; g.tid = app;
            if (!extra.count(f.first)) g.in_games_dir = true;
            if (pl.kind == "base") { g.base = f.first; if (!pl.name.empty()) g.name = pl.name; }
            else if (pl.kind == "update") { GameFile u; u.path = f.first; u.version = pl.version; u.kind = "update"; u.size = f.second; g.updates.push_back(u); if (g.name.empty() && !pl.name.empty()) g.name = pl.name; }
            else if (pl.kind == "dlc") g.dlcs.push_back(f.first);
            else if (pl.kind == "nup") { if (g.base.empty() || !g.is_nup) { g.base = f.first; g.is_nup = true; g.version = pl.version; } if (g.name.empty()) g.name = pl.name; }
        }
        // Installed packages survive removal of the original dump. Only read the
        // package named by a completed build, never loose files in a work tree.
        const std::string root = builds_root();
        if (DIR *d = opendir(root.c_str())) {
            while (auto *entry = readdir(d)) {
                std::string id = entry->d_name;
                if (id.size() != 16 || id.find_first_not_of("0123456789ABCDEF") != std::string::npos) continue;
                auto existing = by.find(id);
                if (existing != by.end() && !existing->second.base.empty()) continue;
                Game installed;
                installed.tid = id;
                refresh_build(installed);
                if (installed.nup.empty() || installed.built_version.empty()) continue;
                const auto &version = installed.built_version;
                if (version.find_first_not_of("0123456789") != std::string::npos) continue;
                auto v = strtoul(version.c_str(), nullptr, 10);
                if (v > UINT32_MAX) continue;
                installed.version = (uint32_t)v;
                installed.base = installed.nup;
                installed.is_nup = true;
                installed.in_games_dir = true;
                by[id] = std::move(installed);
            }
            closedir(d);
        }
        std::vector<Game> out;
        for (auto &kv : by) {
            Game g = kv.second;
            if (g.base.empty() && g.updates.empty()) continue;   // DLC alone
            if (!g.in_games_dir) continue;   // only updates in the updates folder: a game you do not have in the games folder
            g.cat = CAT.find(g.tid);
            if (g.cat && (g.name.empty() || g.name == "?")) g.name = g.cat->name;
            if (g.name.empty()) g.name = basename_of(g.base.empty() ? g.updates[0].path : g.base);
            std::sort(g.updates.begin(), g.updates.end(), [](const GameFile &a, const GameFile &b) { return a.version > b.version; });
            if (!g.is_nup) {
                g.version = g.updates.empty() ? 0 : g.updates[0].version; g.version_supported = false;
                std::vector<uint32_t> have = {}; if (!g.base.empty()) have.push_back(0); for (auto &u : g.updates) have.push_back(u.version);
                if (g.cat) for (uint32_t v : have) { for (auto &b : g.cat->builds) if (b.second == v && (!g.version_supported || v > g.version)) { g.version = v; g.version_supported = true; } }
                // the version the player chose in Game settings, when that file is here
                std::string pick = C.game(g.tid, "version_pick", "");
                if (!pick.empty() && pick.find_first_not_of("0123456789") == std::string::npos) {
                    uint32_t pv = (uint32_t)strtoul(pick.c_str(), nullptr, 10);
                    if (std::find(have.begin(), have.end(), pv) != have.end()) {
                        g.version = pv; g.version_supported = false;
                        if (g.cat) for (auto &b : g.cat->builds) if (b.second == pv) g.version_supported = true;
                    }
                }
            } else if (g.cat) for (auto &b : g.cat->builds) if (b.second == g.version) g.version_supported = true;
            if (g.base.empty() && !g.updates.empty() && !g.is_nup) g.base = "";   // an update alone: the builder needs the base too
            refresh_build(g);
            // Automatic keeps the update a game was last built from (when its file is still here), so Build again does not drop back to another version
            if (!g.is_nup && C.game(g.tid, "version_pick", "").empty() && !g.built_version.empty()) {
                uint32_t bv = (uint32_t)strtoul(g.built_version.c_str(), nullptr, 10);
                bool here = bv == 0 ? !g.base.empty() : std::any_of(g.updates.begin(), g.updates.end(), [&](const GameFile &u) { return u.version == bv; });
                if (here && bv != g.version) {
                    g.version = bv; g.version_supported = false;
                    if (g.cat) for (auto &b : g.cat->builds) if (b.second == bv) g.version_supported = true;
                    refresh_build(g);
                }
            }
            out.push_back(std::move(g));
        }
        std::sort(out.begin(), out.end(), [](const Game &a, const Game &b) {
            if ((a.cat != nullptr) != (b.cat != nullptr)) return a.cat != nullptr;
            return lower(a.name) < lower(b.name); });
        { std::lock_guard<std::mutex> g(mu); games = std::move(out); scan_error = is_dir(dir) ? "" : "The games folder is not there: " + dir; }
        generation++;
        // the icons, after the list is up
        mkdirs(P.cache + "/icons");
        for (auto &g : snapshot()) {
            std::string icon = P.cache + "/icons/" + g.tid + ".png"; if (is_file(icon)) continue;
            std::string src = g.base.empty() && !g.updates.empty() ? g.updates[0].path : g.base;
            std::string o;
            if (g.is_nup) { std::string beside = g.base.substr(0, g.base.size() - 4) + ".png"; if (is_file(beside)) run_capture({"cp", beside, icon}, {}, o); }
            else if (!src.empty()) run_capture({P.bin + "/nximport_cli", "--keys", keys, "icon", src, g.tid, icon}, tool_env(), o);
            if (is_file(icon)) { std::lock_guard<std::mutex> l(mu); for (auto &x : games) if (x.tid == g.tid) x.icon_path = icon; generation++; }
        }
        scanning = false;
    }).detach();
}
void Library::refresh_builds() { std::lock_guard<std::mutex> g(mu); for (auto &x : games) refresh_build(x); generation++; }
std::vector<Game> Library::snapshot() { std::lock_guard<std::mutex> g(mu); return games; }

// ---------- build ----------
std::shared_ptr<Job> build_job(const Game &g0, bool force) {
    Game g = g0;
    std::string log = P.logs + "/build-" + g.tid + "-" + now_stamp() + ".log";
    return start_job("Building " + g.name, log, {
        [g, force](Job &j) {
            if (!engine_ok()) { j.add_line("[RED] the build engine is not ready: restart Peanuts Native"); return 1; }
            mkdirs(g.build_dir);
            std::vector<std::string> argv = {P.python, P.engine + "/peanuts/scripts/peanuts_build.py"};
            if (g.is_nup) argv.push_back(g.base);
            else {
                if (g.base.empty()) { j.add_line("[RED] the base game's file is not in your games folder: the build needs it with the update"); return 1; }
                argv.push_back(g.base);
                for (auto &u : g.updates) if (u.version == g.version) argv.push_back(u.path);
                for (auto &d : g.dlcs) argv.push_back(d);
            }
            auto env = tool_env();
            if (C.on("nsp_direct", false) && !g.is_nup) {
                // An XCI may contain its own update or DLC. Pass each container once.
                std::vector<std::string> files;
                bool eligible = true;
                for (size_t i = 2; i < argv.size(); ++i) {
                    auto ext = lower(argv[i]);
                    bool supported = ext.ends_with(".nsp") || ext.ends_with(".xci");
#ifdef DM_NCZ_DIRECT
                    supported |= ext.ends_with(".nsz") || ext.ends_with(".xcz");
#endif
                    if (!supported) eligible = false;
                    if (std::find(files.begin(), files.end(), argv[i]) == files.end()) files.push_back(argv[i]);
                }
                if (eligible) {
                    std::string dir = g.build_dir + "/direct [" + g.tid + "]";
                    std::vector<std::string> cmd = {P.bin + "/nximport_cli", "--keys", C.get("keys"), "exefs", dir, g.tid};
                    cmd.insert(cmd.end(), files.begin(), files.end());
                    j.set_phase("Reading game code");
                    bool compressed = false;
                    int rc = job_run(j, cmd, env, [&](Job &, const std::string &line) {
                        if (line.find("compressed dump") != std::string::npos) compressed = true;
                    });
                    if (j.cancelled || (rc && !compressed)) return rc ? rc : 130;
                    // The importer always takes the latest embedded update. Respect a different selection.
                    auto manifest = split(read_file(dir + "/nsp-direct.tsv"), '\n');
                    if (!rc && std::find(manifest.begin(), manifest.end(), "version\t" + std::to_string(g.version)) != manifest.end()) {
                        argv.resize(2);
                        argv.push_back(dir);
                        env.push_back("DM_NX_KEYS=" + C.get("keys"));
                        env.push_back("DM_NXIMPORT_LIB=" + dirname_of(P.bin) + "/lib/libnximport.so");
                        j.add_line("Direct build. Keep the original game, updates, DLC and keys in place.");
                    } else j.add_line("Compressed data or a different embedded update. Using a full .nup.");
                } else j.add_line("Compressed input. Using a full .nup.");
            }
            unlink((g.build_dir + "/.pnl-built").c_str());
            argv.insert(argv.end(), {"--keys", C.get("keys"), "--nup", g.build_dir});
            if (!g.is_nup && g.version) { argv.push_back("--update"); argv.push_back(std::to_string(g.version)); }
            if (force) argv.push_back("--force-nup");
            if (!g.version_supported) argv.push_back("--any-version");
            // code mods (exefs / exefs_patches of the mods that are on): pack_android.py patches the modules before it rewrites them
            {
                std::vector<std::string> modules;
                for (auto &l : split(read_file(P.engine + "/dm/games/" + g.tid + "/game.tsv"), '\n')) if (l.rfind("modules\t", 0) == 0) modules = split(trim(l.substr(8)), ' ');
                std::vector<std::string> extra;
                for (auto &m : mods_of(g.tid)) {
                    if (!m.enabled || !m.code) continue;
                    std::vector<std::string> patch_dirs;
                    std::string ex = m.dir + "/exefs";
                    if (is_dir(ex)) {
                        bool ips = false;
                        if (DIR *d = opendir(ex.c_str())) { while (dirent *e = readdir(d)) {
                            std::string n = e->d_name, ln = lower(n);
                            if (ln.size() > 4 && (ln.compare(ln.size() - 4, 4, ".ips") == 0 || (ln.size() > 6 && ln.compare(ln.size() - 6, 6, ".ips32") == 0))) ips = true;
                            else if (std::find(modules.begin(), modules.end(), n) != modules.end() && is_file(ex + "/" + n)) { extra.push_back("--mod-exefs"); extra.push_back(n + "=" + ex + "/" + n); }
                          } closedir(d); }
                        if (ips) patch_dirs.push_back(ex);
                        // IPSwitch text patches (yuzu / Eden's exefs/*.pchtxt): made into IPS32 files, one folder each, for the builder
                        int nth = 0;
                        if (DIR *d = opendir(ex.c_str())) { while (dirent *e = readdir(d)) {
                            std::string n = e->d_name, ln = lower(n);
                            if (ln.size() <= 7 || ln.compare(ln.size() - 7, 7, ".pchtxt") != 0) continue;
                            std::string od = g.build_dir + "/.mod-pchtxt/" + m.name + "/" + std::to_string(nth++), o;
                            run_capture({"rm", "-rf", od}, {}, o);
                            int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "pchtxt", ex + "/" + n, od}, tool_env(), o);
                            j.add_line((rc ? "[RED] " : "") + std::string("code mod ") + m.name + ": " + n + ": " + trim(o));
                            if (!rc) patch_dirs.push_back(od);
                          } closedir(d); }
                    }
                    std::string ep = m.dir + "/exefs_patches";
                    if (DIR *d = opendir(ep.c_str())) { while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n[0] != '.' && is_dir(ep + "/" + n)) patch_dirs.push_back(ep + "/" + n); } closedir(d); }
                    for (auto &pd : patch_dirs) for (auto &mod : modules) { extra.push_back("--mod-patches"); extra.push_back(mod + "=" + pd); }
                    j.add_line("code mod: " + m.name);
                }
                if (!extra.empty()) { argv.push_back("--"); argv.insert(argv.end(), extra.begin(), extra.end()); }
            }
            j.set_phase("Starting");
            auto on_line = [](Job &jj, const std::string &l) {
                // the steps peanuts_build.py and pack_android.py print, as phases for the screen
                static const std::pair<const char *, const char *> marks[] = {
                    {"building the importer", "Preparing the importer"}, {"import", "Importing your game files"}, {"nximport_cli", "Importing your game files"},
                    {"pack_android.py", "Rewriting the game's code"}, {"rewrit", "Rewriting the game's code"}, {"patch_nso", "Rewriting the game's code"},
                    {"shader", "Translating shaders (the longest step)"}, {"split", "Reading the game's shaders"}, {"translat", "Translating shaders (the longest step)"},
                    {"done:", "Finishing"}};
                std::string ll = lower(l);
                for (auto &m : marks) if (ll.find(m.first) != std::string::npos) { jj.set_phase(m.second); break; }
                unsigned d = 0, t = 0; char ph[128];
                if (sscanf(l.c_str(), "progress %u %u %127[^\n]", &d, &t, ph) >= 2 && t) jj.progress = (float)d / (float)t;
                else { size_t pct = l.find('%'); if (pct != std::string::npos && pct >= 1 && pct <= 5) { float v = (float)atof(l.c_str()); if (v > 0 && v <= 100) jj.progress = v / 100.f; } }
            };
            int rc = job_run(j, argv, env, on_line);
            if (rc) return rc;
            Game t = g; refresh_build(t);
            std::string pack = g.build_dir + "/" + g.tid + "-work/android-pack";
            if (!is_file(pack + "/pack.tsv")) { j.add_line("[RED] the builder finished without making " + pack + "/pack.tsv"); return 1; }
            { std::string mk = code_mods_key(g.tid); write_file(g.build_dir + "/.pnl-built", P.engine_version + " " + std::to_string(g.version) + (mk.empty() ? "" : " " + mk) + "\n"); }
            // the title's icon the builder writes beside the .nup
            std::string icon = P.cache + "/icons/" + g.tid + ".png";
            if (!is_file(icon)) { std::string o; run_capture({"sh", "-c", "for f in \"$1\"/*.png; do [ -f \"$f\" ] && cp \"$f\" \"$2\" && break; done", "sh", g.build_dir, icon}, {}, o); }
            j.set_phase("Ready to play"); j.progress = 1.f;
            return 0;
        }});
}

// ---------- clocks ----------
static const char *CLOCKS_HELPER = "/etc/peanuts-native/pn-clocks";
bool clocks_helper_installed() { return is_file(CLOCKS_HELPER) && is_file("/etc/sudoers.d/peanuts-native-clocks"); }
std::string clocks_installer_path() {
    std::string src = read_file(P.share + "/install-max-clocks.sh");
    std::string dst = P.data + "/install-max-clocks.sh";
    write_file(dst, src); chmod(dst.c_str(), 0755); return dst;
}
void clocks(bool on) {
    if (!clocks_helper_installed()) return;
    std::string out; run_capture({"sudo", "-n", CLOCKS_HELPER, on ? "on" : "off"}, {}, out);
}

// The benchmark guard lives outside Steam. If Steam kills the launcher, its
// pidfd becomes readable and the guard rolls back even without play_poll().
static std::string benchmark_lease;
static bool normal_clocks = false;
static const char *bench_unit = "peanuts-benchmark.service";
static bool start_benchmark(RunMode run_mode, const std::string &log, std::string &error) {
    std::string script = P.data + "/benchmark-clocks.py";
    auto body = read_file(P.share + "/benchmark-clocks.py");
    if (body.empty() || !write_file(script, body)) { error = "Cannot prepare the clock monitor."; return false; }
    std::string out;
    std::string lease = log + ".running";
    if (!write_file(lease, "running")) { error = "Cannot create the benchmark marker."; return false; }
    int rc = run_capture({"/usr/bin/systemd-run", "--user", "--quiet", "--collect",
                          "--unit", bench_unit, "--service-type=notify", "--property=TimeoutStartSec=8",
                          "/usr/bin/python3", script, std::to_string(getpid()),
                          run_mode == RunMode::MaxClocks ? "max" : "normal", log, lease}, {"LD_LIBRARY_PATH="}, out);
    if (rc) {
        unlink(lease.c_str());
        error = "Could not start the benchmark. Check the device clock permissions and game log. " + trim(out);
        return false;
    }
    benchmark_lease = lease;
    return true;
}
static void finish_clocks() {
    if (!benchmark_lease.empty()) {
        unlink(benchmark_lease.c_str());
        std::string out;
        run_capture({"/usr/bin/systemctl", "--user", "stop", bench_unit}, {"LD_LIBRARY_PATH="}, out);
        benchmark_lease.clear();
    }
    if (normal_clocks) { clocks(false); normal_clocks = false; }
}

// ---------- play ----------
// Games whose own Unreal allocator the build keeps (scripts/patch_upstream.py, patch_nso.py PNL_UE_OWN_MALLOC): part of the build's stamp, so a game built before asks for a build
static bool ue_own_malloc(const std::string &tid) { return tid == "0100606026F12000"; }
std::string latest_capture(const std::string &tid) {
    std::string dir = P.data + "/captures", best; time_t bt = 0;
    if (DIR *d = opendir(dir.c_str())) { while (dirent *e = readdir(d)) { std::string n = e->d_name;
        if (n.rfind(tid + "-", 0) != 0 || n.size() < 8 || n.compare(n.size() - 7, 7, ".nvncap") != 0) continue;
        struct stat st; std::string f = dir + "/" + n; if (stat(f.c_str(), &st) == 0 && st.st_mtime >= bt) { bt = st.st_mtime; best = f; } } closedir(d); }
    return best;
}
pid_t play_start(const Game &g, std::string &log_path, std::string &error, const std::string &replay, RunMode run_mode) {
    const bool benchmark = run_mode != RunMode::Play;
    const bool baseline = benchmark && !g.nup.empty();
    const std::string runner = P.bin + (baseline ? "/peanuts-run-upstream" : "/peanuts-run");
    if (benchmark && access(runner.c_str(), X_OK)) { error = "Benchmark runtime missing."; return -1; }
    const auto &source = g.direct_manifest.empty() ? g.nup : g.direct_manifest;
    if (g.pack_dir.empty() || source.empty()) { error = "This game is not built yet."; return -1; }
    std::string out;
    int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "launch", g.pack_dir, source, P.data}, tool_env(), out);
    std::vector<std::string> env; std::string save_id = g.tid;
    for (auto &l : split(out, '\n')) {
        if (l.rfind("error: ", 0) == 0) { error = l.substr(7); return -1; }
        if (l.rfind("PNL_SAVE_ID=", 0) == 0) save_id = l.substr(12);
        if (l.find('=') != std::string::npos && (l.rfind("DM_", 0) == 0 || l.rfind("PNL_", 0) == 0)) env.push_back(l);
    }
    if (rc) { error = "The game could not be prepared (" + std::to_string(rc) + "): " + trim(out); return -1; }
    std::string save = P.data + "/saves/" + save_id, temp = P.data + "/temp/" + g.tid, root = P.data + "/root", tmp = P.cache + "/tmp";
    mkdirs(save); mkdirs(temp); mkdirs(root); mkdirs(tmp);
    env.insert(env.end(), {"DM_SAVE=" + save, "DM_TEMP=" + temp, "DM_ROOT=" + root, "TMPDIR=" + tmp, "DM_FONT_DIR=" + P.data + "/fonts",
                           "DM_BUILD_COMMIT=peanuts-native-linux " + P.version, "PNL_TITLE=" + g.name});
    // mods: the romfs folders of the mods that are on, first one wins (the host's DM_ROMFS_OVERLAY; the companion reads the same files)
    { std::string ov; for (auto &m : mods_of(g.tid)) if (m.enabled && m.romfs && m.dir.find(':') == std::string::npos) ov += (ov.empty() ? "" : ":") + m.dir + "/romfs";
      if (!ov.empty()) env.push_back("DM_ROMFS_OVERLAY=" + ov); }
    // the bottom screen: the game's companion package in place, or off
    if (benchmark || C.on("performance_log", false)) {
        env.push_back("PNL_PERFORMANCE_LOG=1");
        env.push_back("PN_COMPANION=off");
        env.push_back("PNL_BOTTOM_STATS=1");
        env.push_back("PNL_BOTTOM_LOG=" + P.logs + "/" + g.tid + "-bottom.log");
    } else if (C.game(g.tid, "bottom_screen", "1") == "1" && companion_install(g)) env.push_back("PNL_BOTTOM_LOG=" + P.logs + "/" + g.tid + "-bottom.log");
    else {
        env.push_back("PN_COMPANION=off");
        // no companion: the stats page there instead (Settings > Bottom screen stats; the game's own Bottom screen switch off leaves the screen alone)
        if (C.game(g.tid, "bottom_screen", "1") == "1" && C.get("bottom_stats", "1") == "1") {
            env.push_back("PNL_BOTTOM_STATS=1"); env.push_back("PNL_BOTTOM_LOG=" + P.logs + "/" + g.tid + "-bottom.log");
        }
    }
    std::string fw = P.data + "/firmware/fonts";
    if (is_file(fw + "/standard.ttf")) { env.push_back("DM_SHARED_FONT=" + fw + "/standard.ttf"); if (is_file(fw + "/nintendo_ext.ttf")) env.push_back("DM_SHARED_FONT_EXT=" + fw + "/nintendo_ext.ttf"); }
    if (is_file(P.data + "/firmware/miimodel/ShapeHigh.dat")) env.push_back("DM_MII_MODEL=" + P.data + "/firmware/miimodel");
    // the game's settings (Game settings in the launcher), each with its global default
    // "Android's way" (a game setting, off by default): none of this port's own graphics and memory defaults below, and the host's Linux-only changes that have a
    // switch turned back to upstream's behavior (texel buffers read as upstream reads them, pool memory given back as upstream gives it back), so a game runs as
    // Peanuts Native runs it on Android, as far as Linux allows: the GPU driver (Turnip, not Qualcomm's), the C library's malloc and Unreal's allocator (kept: the
    // host heap on glibc is not Android's either) stay this port's
    const bool aw = C.game(g.tid, "android_way", "0") == "1";
    if (aw) { env.push_back("PNL_TBUF_OPAQUE=0"); env.push_back("PNL_UNPLACE_OPEN=1"); }
    // Mesa 26.3's Turnip draws some games' scenery wrong from pipelines linked out of graphics pipeline libraries (Mystery Dungeon DX: the world broken, the
    // Pokémon fine; DM_VK_GPL=0 fixed it on the Thor). Whole pipelines instead, on Linux by default; "DM_VK_GPL=1" in a game's extra environment turns them back on
    if (!aw) env.push_back("DM_VK_GPL=0");
    // The game's GPU pools in uncached memory, every game: on the Thor (Turnip, mainline msm) the "coherent" CPU-cached memory type is not coherent, and what
    // the GPU and the game write reached the other one stale (Mystery Dungeon DX: spikes and torn text; Kirby's Return to Dream Land Deluxe: its shader programs'
    // control sections read as garbage, then a crash). "DM_VK_GUEST_UNCACHED=0" in a game's extra environment goes back
    if (!aw) env.push_back("DM_VK_GUEST_UNCACHED=1");
    // Every game too (first found in Mystery Dungeon DX, then FINAL FANTASY RESONANCE: text and sprites scrambled, models bursting into spikes and flickering
    // the longer it ran): the texture pool reads off, and compute work (skinning, particles) not run beside the draws. "DM_VK_POOL_FB=1" / "DM_VK_CS_ASYNC=1"
    // in a game's extra environment turn them back on
    if (!aw) { env.push_back("DM_VK_POOL_FB=0"); env.push_back("DM_VK_CS_ASYNC=0"); }
    // Every game: copies into a texture are not mirrored into its storage in the game's memory. On the Thor the mirror wrote over memory the game had moved on to
    // using (FINAL FANTASY RESONANCE: its shader code changed under it, models broke and the render thread crashed; with it off, no shader code changed at all).
    // "DM_VK_B2T_MIRROR=1" in a game's extra environment turns it back on (LEGO CITY UNDERCOVER moves its textures that way)
    if (!aw) env.push_back("DM_VK_B2T_MIRROR=0");
    // FINAL FANTASY RESONANCE: the game profile recommends DM_VK_IMG_FLOAT on every driver (its lighting volumes wrote NaN on Turnip: the picture and the HUD strobed,
    // upstream issue #489). The profile's "recommend" rows are not read by this launcher, so it is set here; "DM_VK_IMG_FLOAT=0" in the game's extra environment turns it off
    if (g.tid == "0100606026F12000") env.push_back("DM_VK_IMG_FLOAT=1");
    // FINAL FANTASY RESONANCE on the Thor: storage buffers that compute work writes count as GPU writes (DM_VK_SB_GW, the profile key sb_gw), so a draw does not read
    // them through a copy of the CPU's bytes taken before the dispatch wrote them; with the copy, models burst into huge stretched shapes (orange smears over the
    // screen) now and then in the Earth Shrine, with it none in 10 minutes of going in and out. Occlusion queries off (every query reports visible): the HUD
    // flickered with them. "DM_VK_SB_GW=0" / "DM_VK_OCCLUSION=1" in the game's extra environment turn them back
    if (!aw && g.tid == "0100606026F12000") { env.push_back("DM_VK_SB_GW=1"); env.push_back("DM_VK_OCCLUSION=0"); }
    // and image loads and stores past an image's edge as on the Switch (read 0, dropped): scripts/patch_upstream.py, vka_dev.c (PNL_ROBUST_IMG=0 in the extra environment: off)
    if (g.tid == "0100606026F12000") env.push_back("PNL_ROBUST_IMG=1");
    if (g.tid == "0100606026F12000") env.push_back("PNL_ROBUST_BUF=1");   // vertex fetches past a buffer read 0, as on the Switch (patch_upstream.py; PNL_ROBUST_BUF=0: off)
    // Buffer textures read where they are, never through a snapshot of the CPU's bytes taken before the GPU's own copies into them ran (patch_upstream.py PNL_TBUF_GW_ALL)
    if (g.tid == "0100606026F12000") { env.push_back("PNL_TBUF_GW_ALL=1"); env.push_back("DM_VK_TBUF_COPY=0"); }
    // Its game and render threads take turns (never run at the same moment): the render thread read objects the game thread had freed (patch_upstream.py PNL_SERIAL_THREADS)
    if (g.tid == "0100606026F12000") env.push_back("PNL_SERIAL_THREADS=GameThread,RenderThread");
    // Pokémon Mystery Dungeon: Rescue Team DX on the Thor: DM_VK_SB_GW=1 as above (Pokémon models burst into spikes without it); the replay inline on the game's thread
    // (DM_VK_WORKER=0): with the replay thread the game wrote its next frame's commands over command memory the thread had not read yet ("command record of size 0 ...
    // the list is cut here"), effects drew as boxes of static and a texture copy read a garbage texture address and crashed (vka_tex_get). Inline: 12 minutes at 60 fps,
    // no cut list, no static, no crash. "DM_VK_WORKER=1" / "DM_VK_SB_GW=0" in the game's extra environment turn them back
    if (!aw && g.tid == "01003D200BAA2000") { env.push_back("DM_VK_SB_GW=1"); env.push_back("DM_VK_WORKER=0"); }
    // A build that kept Unreal's own allocator (its main's fixups table names no UE_MALLOC_VT: the constructor was not cut) gets a Switch-sized alias region, 65 GB of address space
    // (only address space: nothing is used until the game maps it), so the engine's 62 GB region, and the allocator's 38 GB inside it, are whole as on the Switch
    if (ue_own_malloc(g.tid)) {
        std::string fx = read_file(g.pack_dir + "/main.fixups.tsv");
        if (!fx.empty() && fx.find("UE_MALLOC_VT") == std::string::npos) env.push_back("DM_ALIAS_SIZE=0x1040000000");
    }
    // The Vulkan driver: the system's (ArmadaOS's Turnip) or one bundled in the AppImage (ci/build_turnip.sh: "stable", the newest Mesa release; "newest", Mesa's main).
    // A game's own choice wins over Settings'. The loader reads only the bundled manifest, whose library path is relative to it
    { std::string drv = C.game(g.tid, "gpu_driver", C.get("gpu_driver", "system"));
      std::string icd = P.share + "/turnip/" + drv + "/freedreno_icd.json";
      if (drv != "system" && is_file(icd)) { env.push_back("VK_DRIVER_FILES=" + icd); env.push_back("VK_ICD_FILENAMES=" + icd); } }
    // Per game, found on the Thor (ArmadaOS, Mesa 26.3 Turnip); a game's extra environment comes later and wins
    env.push_back("DM_VK_PSO_ASYNC=" + std::string(C.game(g.tid, "pso_async", "1") == "1" ? "2" : "0"));
    std::string mode = C.game(g.tid, "console_mode", "auto"); if (mode == "handheld") env.push_back("DM_OPMODE=0"); else if (mode == "docked") env.push_back("DM_OPMODE=1");
    if (C.game(g.tid, "ram_saver", "0") == "1") { env.push_back("DM_MEM_FILEBACK=1"); env.push_back("DM_MEM_FILEBACK_KINDS=shader,texture"); }
    // the Upscaler (as the Android app's GameUpscaler): what runs in place of a game's own neural upscaler and how a smaller picture is scaled to the screen.
    // nearest, bilinear, fsr (FSR 1, with its sharpness), native (the game's network), sgsr (Snapdragon Game Super Resolution 1, the default)
    { std::string up = C.game(g.tid, "upscaler", "sgsr"), sh = C.game(g.tid, "upscaler_sharp", "0.25");
      int nd = up == "nearest" ? 3 : up == "bilinear" ? 1 : up == "fsr" ? 2 : up == "native" ? 0 : 4;
      env.push_back("DM_VK_NDSR=" + std::to_string(nd)); env.push_back("DM_VK_NDSR_SHARP=" + sh);
      env.push_back(std::string("DM_VK_FSR=") + (nd == 2 ? "1" : "0")); env.push_back("DM_VK_FSR_SHARP=" + sh);
      env.push_back(std::string("DM_VK_PRESENT_NEAREST=") + (nd == 3 ? "1" : "0")); env.push_back(std::string("DM_VK_PRESENT_SGSR=") + (nd == 4 ? "1" : "0")); }
    // the player's Miis (Settings › Miis): the games list them as the console's own
    if (is_file(mii_database_path())) env.push_back("DM_MII_DB=" + mii_database_path());
    // amiibo (the game's settings): Peanuts' stand takes the game's nfc and nfp; the in-game menu places one of the player's own
    if (amiibo_on(g.tid)) { env.push_back("PN_AMIIBO=1"); env.push_back("PNL_AMIIBO_DIR=" + amiibo_dir()); env.push_back("PNL_AMIIBO_DB=" + P.share + "/amiibo_db.tsv"); }
    env.push_back("PNL_BOTTOM_VIDEO=" + C.get("bottom_video", "wayland"));   // the bottom screen window: X11 or Wayland (Settings)
    env.push_back("PNL_LAYOUT=" + C.game(g.tid, "layout", "switch"));
    env.push_back("PNL_DISPLAY=" + C.game(g.tid, "display", "0"));
    env.push_back("PNL_WINDOWED=" + C.game(g.tid, "windowed", "0"));
    { std::string l = C.game(g.tid, "language", ""); if (l.empty()) l = system_lang_code();   // Game settings › Game language: the system's by default
      uint32_t flags = 0; for (auto &e : env) if (e.rfind("PNL_NACP_LANGS=", 0) == 0) flags = (uint32_t)strtoul(e.c_str() + 15, nullptr, 16);
      if (l.empty() && flags) l = "en-US";   // the host's default must fit the game too
      std::string r = game_language_supported(l, flags);   // a language the game lacks becomes one it has, as the console does (issue #3: XC3's European release has no en-US)
      if (!r.empty()) env.push_back("DM_LANG=" + r); }
    { std::string crt = C.game(g.tid, "crt", "0");   // the CRT filter (Peanuts Native 0.1.11: DM_VK_CRT 1-5), and on the bottom screen too
      if (crt != "0" && !crt.empty()) { env.push_back("DM_VK_CRT=" + crt); if (C.get("crt_bottom", "0") == "1") env.push_back("PNL_BOTTOM_CRT=" + crt); } }
    env.push_back("PNL_COMPANION_FAST_READS=" + C.game(g.tid, "companion_fast", "1"));   // off: every companion read through the kernel (game settings)
    env.push_back("PNL_COMPANION_WRITES=" + C.game(g.tid, "companion_writes", "1"));   // off: the companion's writes are logged, not made (game settings)
    env.push_back("PNL_GYRO=" + C.game(g.tid, "gyro", "1"));
    env.push_back("PNL_RUMBLE=" + C.game(g.tid, "rumble", "1"));
    env.push_back("PNL_QUIT_COMBO=" + C.get("quit_combo", "1"));
    for (auto &l : split(C.get(g.tid + ".env"), '\n')) { std::string t = trim(l); if (!t.empty() && t[0] != '#' && t.find('=') != std::string::npos) env.push_back(t); }   // extra lines win
    if (!replay.empty()) env.push_back("PNL_REPLAY=" + replay);   // peanuts-run replays the capture instead of playing (pnl_run.c)
    log_path = P.logs + "/" + g.tid + (replay.empty() ? "-" : "-replay-") + now_stamp() + ".log";
    int fd = open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) { error = "Cannot write the log " + log_path; return -1; }
    std::string head = "Peanuts Native " + P.version + " (engine " + P.engine_version + ") — " + g.name + " [" + g.tid + "] " + version_display(g.version) + "\n";
    if (benchmark) {
        head += "[benchmark] title=" + g.tid + " version=" + g.built_version +
                " build=" + game_main_build(g) + " source=" + (baseline ? "nup" : "direct") +
                " clocks=" + (run_mode == RunMode::MaxClocks ? "max" : "normal") +
                " runner=" + basename_of(runner) + "\n";
    }
    for (auto &e : env) head += "  " + e + "\n";
    if (write(fd, head.data(), head.size()) < 0) {}
    if (benchmark) {
        if (!start_benchmark(run_mode, log_path, error)) { close(fd); return -1; }
    } else if (replay.empty() && !is_file(P.bin + "/peanuts-run-upstream") &&
               C.game(g.tid, "max_clocks", "1") == "1" && clocks_helper_installed()) {
        clocks(true);
        normal_clocks = true;
    }
    std::vector<std::string> e2 = env; e2.push_back("LD_LIBRARY_PATH=" + dirname_of(P.bin) + "/lib" + (getenv("LD_LIBRARY_PATH") ? std::string(":") + getenv("LD_LIBRARY_PATH") : ""));
    pid_t pid = spawn({runner, g.pack_dir}, e2, fd, true);
    close(fd);
    if (pid < 0) { error = "The game player did not start."; finish_clocks(); return -1; }
    return pid;
}
bool play_poll(pid_t pid, int &rc) {
    int st = 0; pid_t r = waitpid(pid, &st, WNOHANG);
    if (r == 0) return false;
    rc = r < 0 ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    finish_clocks();
    return true;
}

// ---------- the bottom screen ----------
static std::string json_str(const std::string &j, const std::string &key) {   // a top-level "key": "value" (package.json is small and flat where we read it)
    size_t k = j.find("\"" + key + "\""); if (k == std::string::npos) return "";
    k = j.find(':', k); if (k == std::string::npos) return "";
    k = j.find('"', k); if (k == std::string::npos) return "";
    std::string out; for (size_t i = k + 1; i < j.size() && j[i] != '"'; i++) { if (j[i] == '\\' && i + 1 < j.size()) i++; out += j[i]; }
    return out;
}
// The game's main build ID, from its build (pack.tsv's "build	main=<id>"), upper case; "" when not built
std::string game_main_build(const Game &g) {
    if (g.pack_dir.empty()) return "";
    for (auto &l : split(read_file(g.pack_dir + "/pack.tsv"), '\n')) if (l.rfind("build\tmain=", 0) == 0) { std::string v = trim(l.substr(11)); for (auto &c : v) c = (char)toupper((unsigned char)c); return v; }
    return "";
}
// The companion packages a game can use: the imported one (Game settings › Import), the bundled one, and the bundled variants (another package for the same title,
// <bundled>.variants/<package>: Tears of the Kingdom's companion and its Purah Pad edition). key: "imported", "bundled", "variant:<package>"
std::vector<CompanionChoice> companion_choices(const Game &g) {
    std::vector<CompanionChoice> r;
    auto ok = [](const std::string &d) { return is_file(d + "/package.json") && is_file(d + "/dualscreen/manifest.json"); };
    std::string build = game_main_build(g);
    auto add = [&](const std::string &key, const std::string &dir) {
        if (!ok(dir)) return;
        CompanionChoice c; c.key = key; c.dir = dir;
        std::string pj = read_file(dir + "/package.json"), man = read_file(dir + "/dualscreen/manifest.json");
        c.name = json_str(pj, "display_name"); if (c.name.empty()) c.name = json_str(pj, "name"); if (c.name.empty()) c.name = "Companion";
        c.version = json_str(pj, "version");
        c.converted = man.find("\"converted_from\"") != std::string::npos;
        // the builds its reader module takes (manifest module.build_ids): fits when it lists none, the game's build is unknown, or one matches the first 16 digits
        std::vector<std::string> ids; size_t k = man.find("\"build_ids\"");
        if (k != std::string::npos) { size_t e = man.find(']', k); std::string list = man.substr(k, e == std::string::npos ? std::string::npos : e - k);
            for (size_t q = list.find('"', 11); q != std::string::npos; q = list.find('"', q + 1)) { size_t q2 = list.find('"', q + 1); if (q2 == std::string::npos) break; ids.push_back(list.substr(q + 1, q2 - q - 1)); q = q2; } }
        c.fits = ids.empty() || build.size() < 16;
        for (auto id : ids) { for (auto &ch : id) ch = (char)toupper((unsigned char)ch); if (id.size() >= 16 && build.size() >= 16 && id.compare(0, 16, build, 0, 16) == 0) c.fits = true; }
        r.push_back(c);
    };
    add("imported", P.data + "/companions/" + g.tid);
    std::string bun = P.share + "/companions/" + g.tid;
    add("bundled", bun);
    if (DIR *d = opendir((bun + ".variants").c_str())) {
        std::vector<std::string> names; while (struct dirent *e = readdir(d)) if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d); std::sort(names.begin(), names.end());
        for (auto &n : names) add("variant:" + n, bun + ".variants/" + n);
    }
    return r;
}
// The one the next start uses: the player's pick (Game settings › Companion package), else automatic: the imported one when it fits the game's build (an import is the
// player's choice; issue #4: the bundled Purah Pad edition was used over an imported Tears of the Kingdom companion), unless it is an Android module converted here and a
// bundled package of the same name, with a real Linux module, fits too; then the bundled one, then a bundled variant that fits; then anything there is
static int companion_pick(const Game &g, const std::vector<CompanionChoice> &cs) {
    std::string want = C.game(g.tid, "companion_pick", "");
    for (size_t i = 0; i < cs.size(); i++) if (!want.empty() && cs[i].key == want) return (int)i;
    int imp = -1; for (size_t i = 0; i < cs.size(); i++) if (cs[i].key == "imported") imp = (int)i;
    if (imp >= 0 && cs[imp].fits) {
        if (cs[imp].converted) for (size_t i = 0; i < cs.size(); i++) if ((int)i != imp && cs[i].fits && cs[i].name == cs[imp].name) return (int)i;
        return imp;
    }
    for (size_t i = 0; i < cs.size(); i++) if (cs[i].key != "imported" && cs[i].fits) return (int)i;
    for (size_t i = 0; i < cs.size(); i++) if (cs[i].key == "bundled") return (int)i;
    return cs.empty() ? -1 : 0;
}
std::string companion_source(const Game &g) {
    auto cs = companion_choices(g); int i = companion_pick(g, cs);
    return i < 0 ? "" : cs[i].dir;
}
std::string companion_label(const Game &g) {
    auto cs = companion_choices(g); int i = companion_pick(g, cs);
    if (i < 0) return "";
    std::string l = cs[i].name; if (!cs[i].version.empty()) l += " " + cs[i].version;
    if (cs[i].key == "imported") l += " (imported)";
    if (!cs[i].fits) l += " (made for another update of the game)";
    return l;
}
bool companion_install(const Game &g, std::string *why) {
    std::string src = companion_source(g);
    if (src.empty()) { if (why) *why = "no companion package for this game"; return false; }
    std::string root = g.build_dir + "/" + g.tid + "-work/peanuts", dst = root + "/DualScreen-" + g.tid;
    std::string stamp = src + "\n" + read_file(src + "/package.json") + read_file(src + "/dualscreen/manifest.json");
    if (trim(read_file(dst + "/.pnl-source")) == trim(stamp) && is_file(dst + "/package.json")) return true;   // already in place
    mkdirs(root);
    std::string tmp = dst + ".new", old = dst + ".old", out;   // .new/.old: the host skips these while they exist
    run_capture({"rm", "-rf", tmp, old}, {}, out);
    if (run_capture({"cp", "-a", src, tmp}, {}, out) != 0) { if (why) *why = "could not copy the companion: " + trim(out); return false; }
    write_file(tmp + "/.pnl-source", stamp + "\n");
    if (is_dir(dst)) rename(dst.c_str(), old.c_str());
    if (rename(tmp.c_str(), dst.c_str()) != 0) { if (why) *why = "could not put the companion in place"; return false; }
    run_capture({"rm", "-rf", old}, {}, out);
    return true;
}
// ---------- saves ----------
std::vector<EmuSave> saves_from_emus(const std::string &tid) {
    std::string out; std::vector<EmuSave> r;
    run_capture({P.python, P.engine + "/pnl_tool.py", "saves-emu", tid}, tool_env(), out);
    for (auto &l : split(out, '\n')) { auto f = split(l, '\t'); if (f.size() >= 4 && (f[0] == "main" || f[0] == "device")) r.push_back({f[0], f[1], f[2], atoll(f[3].c_str())}); }
    std::sort(r.begin(), r.end(), [](const EmuSave &a, const EmuSave &b) { return a.mtime > b.mtime; });
    return r;
}
static bool save_tool(const std::vector<std::string> &args, std::string &msg) {
    std::vector<std::string> a = {P.python, P.engine + "/pnl_tool.py"}; a.insert(a.end(), args.begin(), args.end());
    std::string out; int rc = run_capture(a, tool_env(), out); msg.clear();
    for (auto &l : split(out, '\n')) {
        if (l.rfind("error: ", 0) == 0) { msg = l.substr(7); return false; }
        if (l.rfind("backup=", 0) == 0) msg += "Your old save was backed up to " + l.substr(7) + ". ";
        if (l.rfind("out=", 0) == 0) msg += "Saved to " + l.substr(4) + ". ";
        if (l.rfind("files=", 0) == 0) msg += l.substr(6) + " files imported. ";
    }
    if (rc) { msg = "It did not work (" + std::to_string(rc) + "): " + trim(out); return false; }
    return true;
}
bool save_import(const std::string &tid, const std::string &src, const std::string &dev, std::string &msg) {
    std::vector<std::string> a = {"save-import", tid, P.data, src}; if (!dev.empty()) a.push_back(dev);
    return save_tool(a, msg);
}
bool save_export(const std::string &tid, const std::string &out, std::string &msg) { return save_tool({"save-export", tid, P.data, out}, msg); }
std::vector<std::pair<std::string, std::string>> save_backups(const std::string &tid) {
    std::string out; std::vector<std::pair<std::string, std::string>> r;
    run_capture({P.python, P.engine + "/pnl_tool.py", "save-backups", tid, P.data}, tool_env(), out);
    for (auto &l : split(out, '\n')) { auto f = split(l, '\t'); if (f.size() >= 2) r.push_back({f[0], f[1]}); }
    return r;
}
bool save_exists(const std::string &tid) {
    DIR *d = opendir((P.data + "/saves/" + tid).c_str()); if (!d) return false;
    bool any = false; while (struct dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { any = true; break; }
    closedir(d); return any;
}

// ---------- the game's language ----------
const std::vector<std::pair<std::string, std::string>> GAME_LANGUAGES = {
    {"en-US", "English (US)"}, {"en-GB", "English (UK)"}, {"ja", "Japanese"}, {"fr", "French"}, {"fr-CA", "French (Canada)"}, {"de", "German"}, {"it", "Italian"},
    {"es", "Spanish (Spain)"}, {"es-419", "Spanish (Latin America)"}, {"nl", "Dutch"}, {"pt", "Portuguese"}, {"pt-BR", "Portuguese (Brazil)"}, {"ru", "Russian"},
    {"ko", "Korean"}, {"zh-Hans", "Chinese (Simplified)"}, {"zh-Hant", "Chinese (Traditional)"}, {"pl", "Polish"}, {"th", "Thai"}};
// As the Android app's GameLanguage.supported: the code itself when the game's NACP SupportedLanguageFlag (bit i: NACP_LANGS[i]) has it, else the same language's other
// variant (en-US → en-GB), else the game's first; flags 0 (unknown): as it is. Polish and Thai (outside the NACP's sixteen) only from a NACP that marks more than sixteen
static const char *NACP_LANGS[16] = {"en-US", "en-GB", "ja", "fr", "de", "es-419", "es", "it", "nl", "fr-CA", "pt", "ru", "ko", "zh-Hant", "zh-Hans", "pt-BR"};
std::string game_language_supported(const std::string &code, uint32_t flags) {
    if (code.empty() || !flags) return code;
    int i = -1; for (int j = 0; j < 16; j++) if (code == NACP_LANGS[j]) i = j;
    if (i < 0 && (flags >> 16)) return code;
    if (i >= 0 && (flags >> i & 1)) return code;
    std::string lang = code.substr(0, code.find('-'));
    for (int j = 0; j < 16; j++) if ((flags >> j & 1) && std::string(NACP_LANGS[j]).substr(0, std::string(NACP_LANGS[j]).find('-')) == lang) return NACP_LANGS[j];
    for (int j = 0; j < 16; j++) if (flags >> j & 1) return NACP_LANGS[j];
    return code;
}
// As the Android app's GameLanguage.code: fr_CA.UTF-8 is fr-CA, en_GB is en-GB, pt_BR is pt-BR, es_MX is es-419, zh_TW is zh-Hant
std::string system_lang_code() {
    const char *v = nullptr;
    for (const char *k : {"LC_ALL", "LC_MESSAGES", "LANG"}) { const char *e = getenv(k); if (e && *e && strcmp(e, "C") && strcmp(e, "POSIX")) { v = e; break; } }
    if (!v) return "";
    std::string t = v; t = t.substr(0, t.find('.')); t = t.substr(0, t.find('@'));
    std::string lang = lower(t.substr(0, t.find('_'))), region = t.find('_') != std::string::npos ? lower(t.substr(t.find('_') + 1)) : "";
    if (lang == "ja") return "ja";
    if (lang == "en") return region.empty() || region == "us" || region == "ca" || region == "ph" ? "en-US" : "en-GB";
    if (lang == "fr") return region == "ca" ? "fr-CA" : "fr";
    if (lang == "de" || lang == "it" || lang == "nl" || lang == "ru" || lang == "ko" || lang == "pl" || lang == "th") return lang;
    if (lang == "es") return region.empty() || region == "es" ? "es" : "es-419";
    if (lang == "pt") return region == "br" ? "pt-BR" : "pt";
    if (lang == "zh") return region == "tw" || region == "hk" || region == "mo" ? "zh-Hant" : "zh-Hans";
    return "";
}

std::string companion_import(const std::string &zip, std::string &why) {
    std::string out;
    int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "import-dsmod", zip, P.data + "/companions"}, tool_env(), out);
    std::string tid;
    for (auto &l : split(out, '\n')) { if (l.rfind("title_id=", 0) == 0) tid = trim(l.substr(9)); if (l.rfind("error: ", 0) == 0) why = l.substr(7); }
    if (rc != 0 || tid.empty()) { if (why.empty()) why = trim(out); return ""; }
    return tid;
}

// .dsmod.zip packages dropped into the games folder or the updates & DLC folder (or a folder one level down) import themselves on every scan;
// a package already imported (same path, size and time) is not done again. Android-only packages are converted by import-dsmod.
void companion_autoimport() {
    std::string seen_file = P.data + "/companions/.auto-imported", seen = read_file(seen_file), add;
    std::vector<std::string> roots; for (auto k : {"games_dir", "updates_dir"}) { std::string d = C.get(k); if (!d.empty() && is_dir(d)) roots.push_back(d); }
    std::vector<std::string> zips;
    std::function<void(const std::string &, int)> look = [&](const std::string &dir, int depth) {
        DIR *d = opendir(dir.c_str()); if (!d) return;
        while (dirent *e = readdir(d)) {
            std::string n = e->d_name; if (n[0] == '.') continue; std::string f = dir + "/" + n;
            if (is_dir(f)) { if (depth < 1) look(f, depth + 1); continue; }
            if (lower(n).size() > 10 && lower(n).compare(lower(n).size() - 10, 10, ".dsmod.zip") == 0) zips.push_back(f);
        }
        closedir(d);
    };
    for (auto &r : roots) look(r, 0);
    for (auto &z : zips) {
        struct stat st{}; if (stat(z.c_str(), &st) != 0) continue;
        std::string line = z + "|" + std::to_string((long long)st.st_size) + "|" + std::to_string((long long)st.st_mtime);
        bool done = false; for (auto &l : split(seen, '\n')) if (l == line) done = true;
        if (done) continue;
        std::string why, tid = companion_import(z, why);
        fprintf(stderr, "[launcher] companion package %s: %s\n", z.c_str(), tid.empty() ? ("not imported: " + why).c_str() : ("imported for " + tid).c_str());
        add += line + "\n";   // a package that fails is not tried again until it changes
    }
    if (!add.empty()) { mkdirs(P.data + "/companions"); write_file(seen_file, seen + add); }
}

// ---------- mods ----------
static std::string mods_root(const std::string &tid) { return P.data + "/mods/" + tid; }
std::vector<ModInfo> mods_of(const std::string &tid) {
    std::vector<ModInfo> out; std::string root = mods_root(tid);
    if (DIR *d = opendir(root.c_str())) {
        while (dirent *e = readdir(d)) {
            std::string n = e->d_name; if (n[0] == '.' || (n.size() > 8 && n.compare(n.size() - 8, 8, ".partial") == 0)) continue;
            ModInfo m; m.name = n; m.dir = root + "/" + n; if (!is_dir(m.dir)) continue;
            m.romfs = is_dir(m.dir + "/romfs"); m.code = is_dir(m.dir + "/exefs") || is_dir(m.dir + "/exefs_patches"); m.cheats = is_dir(m.dir + "/cheats");
            m.enabled = C.get(tid + ".mod:" + n, "1") == "1";
            out.push_back(m);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end(), [](const ModInfo &a, const ModInfo &b) { return lower(a.name) < lower(b.name); });
    return out;
}
std::string mod_import(const std::string &tid, const std::string &path, std::string &why, const std::string &game_nup, std::string *note) {
    std::string out;
    std::vector<std::string> cmd = {P.python, P.engine + "/pnl_tool.py", "import-mod", tid, path, mods_root(tid)};
    if (!game_nup.empty()) { cmd.push_back("--game"); cmd.push_back(game_nup); }   // a mod port reads the game's own archives (CTGP Deluxe)
    int rc = run_capture(cmd, tool_env(), out);
    std::string name;
    for (auto &l : split(out, '\n')) {
        if (l.rfind("name=", 0) == 0) name = trim(l.substr(5)); if (l.rfind("error: ", 0) == 0) why = l.substr(7);
        if (note && l.rfind("port=", 0) == 0) *note += "It was converted for this version of the game (mod port " + trim(l.substr(5)) + "). ";
        if (note && l.rfind("warning: ", 0) == 0) *note += l.substr(9) + ". ";
    }
    if (rc != 0 || name.empty()) { if (why.empty()) why = trim(out); return ""; }
    return name;
}
bool mod_remove(const std::string &tid, const std::string &name) {
    if (name.empty() || name.find('/') != std::string::npos || name == "." || name == "..") return false;
    std::string out; return run_capture({"rm", "-rf", "--", mods_root(tid) + "/" + name}, {}, out) == 0;
}
void mod_enable(const std::string &tid, const std::string &name, bool on) { C.set(tid + ".mod:" + name, on ? "1" : "0"); }
static void tree_sig(const std::string &dir, uint64_t &h) {   // names, sizes and times of a folder's files
    if (DIR *d = opendir(dir.c_str())) {
        std::vector<std::string> names; while (dirent *e = readdir(d)) if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d); std::sort(names.begin(), names.end());
        for (auto &n : names) {
            std::string p = dir + "/" + n; struct stat st; if (stat(p.c_str(), &st)) continue;
            for (char c : n) h = (h ^ (unsigned char)c) * 1099511628211ull;
            if (S_ISDIR(st.st_mode)) tree_sig(p, h); else { h = (h ^ (uint64_t)st.st_size) * 1099511628211ull; h = (h ^ (uint64_t)st.st_mtime) * 1099511628211ull; }
        }
    }
}
static std::string code_mods_key_(const std::string &tid);
std::string code_mods_key(const std::string &tid) {
    std::string k = code_mods_key_(tid);
    if (ue_own_malloc(tid)) k += k.empty() ? "ue-own-malloc-3" : " ue-own-malloc-3";   // -2: FINAL FANTASY RESONANCE's Free cut (patch_upstream.py ffr_patches); -3: its shaders made again with Maxwell .FMZ (ryu_fmz)
    return k;
}
static std::string code_mods_key_(const std::string &tid) {
    uint64_t h = 1469598103934665603ull; bool any = false;
    for (auto &m : mods_of(tid)) {
        if (!m.enabled || !m.code) continue;
        any = true; for (char c : m.name) h = (h ^ (unsigned char)c) * 1099511628211ull;
        tree_sig(m.dir + "/exefs", h); tree_sig(m.dir + "/exefs_patches", h);
    }
    if (!any) return "";
    char b[32]; snprintf(b, sizeof b, "mods-%016llx", (unsigned long long)h); return b;
}
// ---------- versions ----------
std::vector<uint32_t> versions_available(const Game &g) {
    std::vector<uint32_t> v; if (g.is_nup) { v.push_back(g.version); return v; }
    if (!g.base.empty()) v.push_back(0);
    for (auto &u : g.updates) if (std::find(v.begin(), v.end(), u.version) == v.end()) v.push_back(u.version);
    return v;
}

// ---------- updates ----------
#ifndef PNL_UPDATE_REPO
#define PNL_UPDATE_REPO "christianball123/peanuts-native-linux"
#endif
std::string update_repo() { const char *r = getenv("PNL_UPDATE_REPO"); return r && *r ? r : PNL_UPDATE_REPO; }
bool version_newer(const std::string &a, const std::string &b) {
    auto parts = [](const std::string &v) { std::vector<long> o; std::string t = v; if (!t.empty() && (t[0] == 'v' || t[0] == 'V')) t = t.substr(1);
                                            for (auto &x : split(t, '.')) o.push_back(strtol(x.c_str(), nullptr, 10)); return o; };
    auto x = parts(a), y = parts(b); size_t n = std::max(x.size(), y.size()); x.resize(n, 0); y.resize(n, 0);
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}
// The string value of "key" in a JSON text from pos on (GitHub's release JSON; escapes \" \\ \n \/ \uXXXX handled enough for names, URLs and notes)
static std::string json_value(const std::string &j, const std::string &key, size_t &pos) {
    size_t k = j.find("\"" + key + "\"", pos); if (k == std::string::npos) return "";
    size_t c = j.find(':', k); if (c == std::string::npos) return "";
    size_t i = c + 1; while (i < j.size() && isspace((unsigned char)j[i])) i++;
    if (i >= j.size()) return "";
    std::string out;
    if (j[i] != '"') { while (i < j.size() && j[i] != ',' && j[i] != '}' && !isspace((unsigned char)j[i])) out += j[i++]; pos = i; return out; }
    for (i++; i < j.size() && j[i] != '"'; i++) {
        if (j[i] == '\\' && i + 1 < j.size()) { char e = j[++i]; if (e == 'n') out += '\n'; else if (e == 't') out += ' '; else if (e == 'r') continue; else if (e == 'u' && i + 4 < j.size()) { out += '?'; i += 4; } else out += e; }
        else out += j[i];
    }
    pos = i; return out;
}
bool update_check(UpdateInfo &out, std::string &why) {
    std::string body;
    int rc = run_capture({"curl", "-fsSL", "--max-time", "12", "-H", "Accept: application/vnd.github+json", "-H", "User-Agent: peanuts-native-linux/" + P.version,
                          "https://api.github.com/repos/" + update_repo() + "/releases/latest"}, {}, body);
    if (rc != 0) { why = rc == 127 || rc == -1 ? "curl is not installed" : "GitHub could not be reached (offline, or no release yet)"; return false; }
    size_t p = 0; out.version = json_value(body, "tag_name", p);
    if (out.version.empty()) { why = "GitHub's answer had no release in it"; return false; }
    if (!out.version.empty() && (out.version[0] == 'v' || out.version[0] == 'V')) out.version = out.version.substr(1);
    p = 0; out.notes = json_value(body, "body", p);
    // the assets: the AppImage and its .sha256, by name
    size_t a = body.find("\"assets\""); if (a == std::string::npos) { why = "the release has no files"; return false; }
    for (size_t q = a;;) {
        size_t before = q; std::string name = json_value(body, "name", q); if (name.empty() || q <= before) break;
        size_t q2 = q; std::string url = json_value(body, "browser_download_url", q2);
        size_t q3 = q; std::string size = json_value(body, "size", q3);
        if (name == "PeanutsNative-aarch64.AppImage") { out.url = url; if (q3 < q2 + 2000) out.size = strtoull(size.c_str(), nullptr, 10); }
        else if (name == "PeanutsNative-aarch64.AppImage.sha256") out.sha_url = url;
        q = std::max(q, q2);
    }
    if (out.url.empty()) { why = "the newest release (" + out.version + ") has no PeanutsNative-aarch64.AppImage"; return false; }
    return true;
}
bool update_possible(std::string &why) {
    const char *ai = getenv("APPIMAGE");
    if (!ai || !*ai || !is_file(ai)) { why = "this copy is not running from an AppImage file"; return false; }
    if (access(dirname_of(ai).c_str(), W_OK) != 0) { why = "the folder of " + std::string(ai) + " is read-only for you"; return false; }
    return true;
}
std::shared_ptr<Job> update_job(const UpdateInfo &u) {
    return start_job("Updating Peanuts Native to " + u.version, P.logs + "/update-" + now_stamp() + ".log", {[u](Job &j) {
        std::string why; if (!update_possible(why)) { j.add_line("[RED] " + why); return 1; }
        std::string ai = getenv("APPIMAGE"), tmp = ai + ".download";
        unlink(tmp.c_str());
        j.set_phase("Downloading " + u.version);
        int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
        pid_t pid = spawn({"curl", "-fsSL", "--retry", "3", "--connect-timeout", "20", "-o", tmp, u.url}, {}, devnull, true);
        if (devnull >= 0) close(devnull);
        if (pid < 0) { j.add_line("[RED] curl could not start"); return 1; }
        int st = 0;
        auto sample = std::chrono::steady_clock::now();
        off_t previous = 0;
        for (;;) {
            pid_t r = waitpid(pid, &st, WNOHANG);
            if (r == pid) break;
            if (j.cancelled) { kill(-pid, SIGTERM); waitpid(pid, &st, 0); unlink(tmp.c_str()); j.add_line("cancelled"); return 1; }
            struct stat sb;
            auto now = std::chrono::steady_clock::now();
            double seconds = std::chrono::duration<double>(now - sample).count();
            if (seconds >= 2 && stat(tmp.c_str(), &sb) == 0) {
                double rate = (sb.st_size - previous) / seconds;
                sample = now;
                previous = sb.st_size;
                char status[160];
                snprintf(status, sizeof status, "Downloading  %.1f MB", sb.st_size / 1e6);
                std::string phase = status;
                if (u.size) {
                    j.progress = std::min(0.95f, (float)sb.st_size / (float)u.size * 0.95f);
                    snprintf(status, sizeof status, " of %.1f MB", u.size / 1e6);
                    phase += status;
                }
                if (rate > 0) {
                    snprintf(status, sizeof status, "  ·  %.0f KB/s", rate / 1000);
                    phase += status;
                    if (u.size > (uint64_t)sb.st_size) {
                        long long left = (long long)((u.size - sb.st_size) / rate);
                        snprintf(status, sizeof status, "  ·  ~%lld:%02lld left", left / 60, left % 60);
                        phase += status;
                    }
                } else phase += "  ·  Waiting for data";
                j.set_phase(phase);
            }
            usleep(200000);
        }
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) { unlink(tmp.c_str()); j.add_line("[RED] the download failed (curl " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1) + ")"); return 1; }
        j.set_phase("Checking the download");
        if (!u.sha_url.empty()) {
            std::string want, got;
            if (run_capture({"curl", "-fsSL", "--max-time", "30", u.sha_url}, {}, want) != 0) { unlink(tmp.c_str()); j.add_line("[RED] the checksum file could not be downloaded"); return 1; }
            run_capture({"sha256sum", tmp}, {}, got);
            want = trim(want).substr(0, 64); got = trim(got).substr(0, 64);
            if (want.size() != 64 || want != got) { unlink(tmp.c_str()); j.add_line("[RED] the download is damaged (SHA-256 " + got + ", expected " + want + "): nothing was changed"); return 1; }
            j.add_line("SHA-256 " + got + ": correct");
        }
        struct stat sb; if (stat(tmp.c_str(), &sb) != 0 || sb.st_size < (1 << 20)) { unlink(tmp.c_str()); j.add_line("[RED] the download is too small to be the AppImage"); return 1; }
        chmod(tmp.c_str(), 0755);
        std::string old = ai + ".old"; unlink(old.c_str());
        if (link(ai.c_str(), old.c_str()) != 0) j.add_line("(could not keep the old version as " + old + ")");
        if (rename(tmp.c_str(), ai.c_str()) != 0) { j.add_line("[RED] could not replace " + ai + ": " + strerror(errno)); return 1; }
        j.add_line("Peanuts Native " + u.version + " is in place: " + ai + " (the previous version: " + old + ")");
        j.set_phase("Updated to " + u.version); j.progress = 1.f;
        return 0;
    }});
}

}  // namespace pn

namespace pn {
bool amiibo_on(const std::string &tid) { return C.game(tid, "amiibo", amiibo_fitting(tid).empty() ? "0" : "1") == "1"; }
}
