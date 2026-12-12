// Run the real library scan and ImGui navigation with generated files and controller events.
// Configure launcher with -DPNL_TEST_LAUNCHER=ON in a separate build directory.
#define main launcher_main
#include "../launcher/src/ui.cpp"
#undef main
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;
static void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

static void test_installed(const std::string &base) {
    const std::string tid = "0100000000000001", builds = base + "/builds", title = builds + "/" + tid;
    C.kv["games_dir"] = base + "/empty";
    C.kv["builds_dir"] = builds;
    P.cache = base + "/cache";
    P.data = base + "/data";
    P.engine_version = "current";
    CAT.by_tid[tid] = {tid, "Test", {{"1.1", 65536}}, false};
    mkdirs(P.cache); mkdirs(P.data); mkdirs(C.get("games_dir"));
    const auto pack = title + "/" + tid + "-work/android-pack";
    mkdirs(pack);
    write_file(title + "/test.nup", "fixture");
    write_file(pack + "/pack.tsv", "title_id\t" + tid + "\nversion\t65536\nromfs\ttest.nup:base/romfs\n");
    auto scan = [] {
        LIB.rescan();
        for (int i = 0; i < 500 && LIB.scanning; ++i) usleep(10000);
        check(!LIB.scanning, "scan timed out");
        return LIB.snapshot();
    };
    check(scan().empty(), "unfinished package listed");
    write_file(title + "/.pnl-built", "previous 65536\n");
    auto games = scan();
    check(games.size() == 1 && games[0].is_nup && games[0].version == 65536 &&
          games[0].state == GameState::NeedsRebuild && games[0].base == title + "/test.nup",
          "older package missing from library");
    write_file(title + "/.pnl-built", "current 65536\n");
    check(scan().at(0).state == GameState::Ready, "current package not ready");
    Game direct = scan().at(0), baseline;
    std::string ref = P.data + "/upstream/" + tid;
    std::string refpack = ref + "/" + tid + "-work/android-pack";
    std::string fields = "title_id\t" + tid + "\nversion\t65536\nbuild\tmain=abc\npacker\t123\nshaders\tv1/lib\n";
    mkdirs(refpack);
    write_file(ref + "/.pnl-built", "current 65536\n");
    write_file(ref + "/test.nup", "fixture");
    write_file(refpack + "/pack.tsv", fields + "romfs\ttest.nup:base/romfs\n");
    check(!benchmark_pair(direct, baseline), "accepted two NUPs");
    direct.direct_manifest = "manifest";
    direct.nup.clear();
    write_file(pack + "/pack.tsv", fields + "romfs\tnsp-direct.tsv:romfs\n");
    check(benchmark_pair(direct, baseline) && baseline.nup == ref + "/test.nup" &&
          baseline.direct_manifest.empty(), "wrong upstream source");
    write_file(refpack + "/pack.tsv", fields + "romfs\ttest.nup:base/romfs\npacker\t456\n");
    check(!benchmark_pair(direct, baseline), "accepted different packer");
    write_file(ref + "/.pnl-built", "previous 65536\n");
    write_file(refpack + "/pack.tsv", fields + "romfs\ttest.nup:base/romfs\n");
    check(!benchmark_pair(direct, baseline), "accepted stale engine");
    fs::remove(title + "/test.nup");
    check(scan().empty(), "missing package listed");
}

static void frame() {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    if (cur() == Screen::Browser) screen_browser();
    else if (cur() == Screen::Settings) screen_settings();
    else if (cur() == Screen::Benchmark) screen_benchmark();
    else screen_library();
    drawing_message = true;
    draw_message();
    drawing_message = false;
    ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, ImGui::GetID("launcher shortcuts"));
    ImGui::End();
    ImGui::Render();
}

static void tap(ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(key, true);
    frame();
    ImGui::GetIO().AddKeyEvent(key, false);
    for (int i = 0; i < 4; ++i) frame();
}

static void test_browser(const std::string &folder) {
    for (int i = 0; i < 20; ++i) mkdirs(folder + "/" + std::to_string(i));
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures;
    io.DisplaySize = {1920, 1080};
    F_REG = F_SEMI = F_DISP = io.Fonts->AddFontDefault();
    apply_style();
    go(Screen::Library);
    std::string selected;
    auto open = [&](bool dirs) {
        selected.clear();
        browse("Test", folder, dirs, {}, [&](const auto &path) { selected = path; });
        for (int i = 0; i < 5; ++i) frame();
    };
    auto down = [] { tap(ImGuiKey_GamepadDpadDown); };
    auto accept = [] { tap(ImGuiKey_GamepadFaceDown); };
    auto cancel = [] { tap(ImGuiKey_GamepadFaceRight); };
    open(true);
    down(); accept();
    check(B.cwd != folder, "did not enter folder");
    cancel();
    check(cur() == Screen::Library && selected.empty(), "Back must cancel at any depth");
    for (bool dirs : {true, false}) {
        open(dirs);
        for (int i = 0; i < 21; ++i) down();
        accept();
        check(cur() == Screen::Library, "footer unreachable");
        check(selected == (dirs ? folder : ""), "wrong footer action");
    }
    message("Test", std::string(1600, 'x'));
    for (int i = 0; i < 5; ++i) frame();
    accept();
    check(!g_message_open, "cannot activate OK");
    cancel();
    check(g_message_open, "Back closed the quit popup on its opening frame");
    cancel();
    check(!g_message_open, "cannot cancel quit");
    go(Screen::Settings);
    g_focus_first = true;
    for (int i = 0; i < 5; ++i) frame();
    for (int i = 0; i < 45; ++i) down();
    auto *window = GImGui->NavWindow;
    check(window && GImGui->NavId == window->GetID("about-text"), "About unreachable");
    check(window->ScrollMax.y - window->Scroll.y < 60, "About is clipped");
    accept();
    check(!g_message_open && cur() == Screen::Settings, "About should have no action");
    tap(ImGuiKey_GamepadDpadUp);
    check(GImGui->NavId == window->GetID("Quit Peanuts Native"), "cannot leave About");
    cancel();
    Game game;
    game.tid = g_sel_tid = "0100000000000001";
    game.name = "Benchmark fixture";
    LIB.games = {game};
    go(Screen::Benchmark);
    g_focus_first = true;
    for (int i = 0; i < 5; ++i) frame();
    for (auto label : {"Upstream NUP  /  Normal", "Direct  /  Normal",
                       "Upstream NUP  /  Max clocks", "Direct  /  Max clocks"}) {
        check(GImGui->NavId == GImGui->NavWindow->GetID(label), "wrong benchmark action");
        down();
    }
    cancel();
    check(cur() == Screen::Library, "cannot leave benchmark");
    ImGui::DestroyContext();
}

int main() {
    char tmp[] = "/tmp/pnl-test-XXXXXX";
    check(mkdtemp(tmp) != nullptr, "mkdtemp");
    setenv("HOME", tmp, 1);
    test_installed(tmp);
    test_browser(std::string(tmp) + "/picker");
    fs::remove_all(tmp);
    puts("Installed library, picker navigation and quit confirmation passed");
}
