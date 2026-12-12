// Run the real ImGui navigation with generated files and controller events.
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

static void frame() {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    if (cur() == Screen::Browser) screen_browser();
    else if (cur() == Screen::Settings) screen_settings();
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
    ImGui::DestroyContext();
}

int main() {
    char tmp[] = "/tmp/pnl-test-XXXXXX";
    check(mkdtemp(tmp) != nullptr, "mkdtemp");
    setenv("HOME", tmp, 1);
    test_browser(std::string(tmp) + "/picker");
    fs::remove_all(tmp);
    puts("Picker navigation, About and quit confirmation passed");
}
