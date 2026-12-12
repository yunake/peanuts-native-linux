// Peanuts Native for Linux — the launcher: setup, the library, builds and play, made for the AYN Thor's top screen and its controller (touch and mouse work too).
#include "core.hpp"
#include "extras.hpp"
#include "mii_render.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <cstring>
#include <dirent.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#include <csignal>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

using namespace pn;

// ---------- look ----------
static float S = 1.f;   // scale: 1 at 1080 pixels of height
static ImFont *F_REG, *F_SEMI, *F_DISP;
static const ImU32 C_BG = IM_COL32(12, 18, 30, 255), C_PANEL = IM_COL32(19, 29, 45, 255), C_CARD = IM_COL32(25, 36, 54, 255), C_CARD_HI = IM_COL32(34, 55, 71, 255),
    C_ACCENT = IM_COL32(90, 230, 200, 255), C_ACCENT_SOFT = IM_COL32(164, 245, 225, 255), C_TEXT = IM_COL32(236, 239, 244, 255), C_DIM = IM_COL32(178, 193, 212, 255),
    C_FAINT = IM_COL32(136, 155, 180, 255), C_OK = IM_COL32(91, 209, 139, 255), C_WARN = IM_COL32(242, 166, 90, 255), C_ERR = IM_COL32(242, 109, 109, 255);
static ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
static float px(float v) { return std::round(v * S); }

static void apply_style() {
    ImGuiStyle &st = ImGui::GetStyle(); st = ImGuiStyle();
    st.WindowRounding = px(18); st.ChildRounding = px(16); st.FrameRounding = px(12); st.GrabRounding = px(12); st.PopupRounding = px(16); st.ScrollbarRounding = px(10);
    st.WindowPadding = ImVec2(px(28), px(24)); st.FramePadding = ImVec2(px(22), px(14)); st.ItemSpacing = ImVec2(px(16), px(14)); st.ItemInnerSpacing = ImVec2(px(12), px(10));
    st.ScrollbarSize = px(22); st.ScrollbarPadding = px(7); st.WindowBorderSize = 0; st.ChildBorderSize = 0; st.FrameBorderSize = 0; st.PopupBorderSize = 0;
    st.FontSizeBase = px(26); st.FontScaleMain = 1.f;
    ImVec4 *c = st.Colors;
    c[ImGuiCol_Text] = v4(C_TEXT); c[ImGuiCol_TextDisabled] = v4(C_FAINT); c[ImGuiCol_WindowBg] = v4(C_BG); c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = v4(C_PANEL); c[ImGuiCol_FrameBg] = v4(C_CARD); c[ImGuiCol_FrameBgHovered] = v4(C_CARD_HI); c[ImGuiCol_FrameBgActive] = v4(C_CARD_HI);
    c[ImGuiCol_Button] = v4(C_CARD); c[ImGuiCol_ButtonHovered] = v4(C_CARD_HI); c[ImGuiCol_ButtonActive] = v4(IM_COL32(48, 54, 68, 255));
    c[ImGuiCol_Header] = v4(C_CARD); c[ImGuiCol_HeaderHovered] = v4(C_CARD_HI); c[ImGuiCol_HeaderActive] = v4(IM_COL32(48, 54, 68, 255));
    c[ImGuiCol_CheckMark] = v4(C_ACCENT); c[ImGuiCol_SliderGrab] = v4(C_ACCENT); c[ImGuiCol_SliderGrabActive] = v4(C_ACCENT_SOFT);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = v4(IM_COL32(86, 107, 131, 255)); c[ImGuiCol_ScrollbarGrabHovered] = v4(IM_COL32(130, 164, 182, 255));
    c[ImGuiCol_NavCursor] = v4(C_ACCENT); c[ImGuiCol_Separator] = v4(IM_COL32(40, 45, 57, 255)); c[ImGuiCol_TextSelectedBg] = v4(IM_COL32(90, 230, 200, 90));
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.6f); c[ImGuiCol_PlotHistogram] = v4(C_ACCENT);
}

// ---------- textures ----------
static SDL_Renderer *R;
static std::map<std::string, SDL_Texture *> g_tex;
static SDL_Texture *texture(const std::string &path) {
    if (path.empty()) return nullptr;
    auto it = g_tex.find(path); if (it != g_tex.end()) return it->second;
    int w, h, n; unsigned char *px_ = stbi_load(path.c_str(), &w, &h, &n, 4); SDL_Texture *t = nullptr;
    if (px_) { t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h); if (t) { SDL_UpdateTexture(t, nullptr, px_, w * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR); } stbi_image_free(px_); }
    g_tex[path] = t; return t;
}

// ---------- drawing helpers ----------
static void text_at(ImDrawList *dl, ImFont *f, float size, ImVec2 p, ImU32 col, const char *s, float wrap = 0) { dl->AddText(f, px(size), p, col, s, nullptr, wrap); }
static ImVec2 text_size(ImFont *f, float size, const char *s, float wrap = -1) { return f->CalcTextSizeA(px(size), FLT_MAX, wrap < 0 ? 0 : wrap, s); }
static void draw_peanut(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {   // the mark: a peanut shell, tilted, two lobes with a waist, a little texture
    float ang = -0.5f, ca = std::cos(ang), sa = std::sin(ang);
    auto P_ = [&](float x, float y) { return ImVec2(c.x + (x * ca - y * sa) * r, c.y + (x * sa + y * ca) * r); };
    dl->AddCircleFilled(P_(-0.42f, 0.f), r * 0.56f, col, 40);
    dl->AddCircleFilled(P_(0.44f, 0.f), r * 0.52f, col, 40);
    dl->AddCircleFilled(P_(0.0f, 0.f), r * 0.40f, col, 40);
    ImU32 dot = IM_COL32(12, 18, 30, 70);
    const float d[][2] = {{-0.62f, -0.18f}, {-0.40f, 0.16f}, {-0.22f, -0.22f}, {0.30f, 0.16f}, {0.52f, -0.20f}, {0.66f, 0.12f}};
    for (auto &q : d) dl->AddCircleFilled(P_(q[0], q[1]), r * 0.07f, dot, 12);
    dl->AddCircleFilled(P_(-0.52f, -0.30f), r * 0.12f, IM_COL32(255, 255, 255, 50), 16);
}
static void button_glyph(ImDrawList *dl, ImVec2 c, float r, const char *label, ImU32 bg) {
    dl->AddCircleFilled(c, r, bg, 32);
    ImVec2 ts = text_size(F_SEMI, 18, label); text_at(dl, F_SEMI, 18, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), IM_COL32(12, 18, 30, 255), label);
}
static void pill(ImDrawList *dl, ImVec2 p, const char *s, ImU32 fg, ImU32 bg) {
    ImVec2 ts = text_size(F_SEMI, 18, s); ImVec2 q(p.x + ts.x + px(24), p.y + ts.y + px(10));
    dl->AddRectFilled(p, q, bg, px(100)); text_at(dl, F_SEMI, 18, ImVec2(p.x + px(12), p.y + px(5)), fg, s);
}
static ImU32 alpha(ImU32 c, float a) { return (c & 0x00FFFFFF) | ((ImU32)(a * 255) << 24); }

static void restore_focus();
static bool nav_button(const char *id, ImVec2 size) {
    // Custom rows draw their own focus outline. Keep ImGui's for standard buttons.
    ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32(0, 0, 0, 0));
    bool pressed = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    restore_focus();
    return pressed;
}

// A big button: accent (primary) or plain. Returns true when pressed (click, tap, A on the controller)
static bool big_button(const char *label, float w, bool primary = false, bool enabled = true) {
    ImGui::PushFont(F_SEMI, px(26));
    ImGui::BeginDisabled(!enabled);
    if (primary) { ImGui::PushStyleColor(ImGuiCol_Button, v4(C_ACCENT)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, v4(C_ACCENT_SOFT)); ImGui::PushStyleColor(ImGuiCol_ButtonActive, v4(C_ACCENT_SOFT)); ImGui::PushStyleColor(ImGuiCol_Text, v4(IM_COL32(8, 32, 35, 255))); }
    bool r = ImGui::Button(label, ImVec2(w, px(68)));
    if (enabled) restore_focus();
    if (primary) ImGui::PopStyleColor(4);
    ImGui::EndDisabled(); ImGui::PopFont();
    return r && enabled;
}

// ---------- state ----------
enum class Screen { Prepare, Setup, Library, Game, Benchmark, Build, Settings, GameSettings, Browser, Log, Miis, MiiEdit, Amiibo, AmiiboAdd };
static std::vector<Screen> g_stack;
static Screen cur() { return g_stack.empty() ? Screen::Library : g_stack.back(); }
// Remember the source control by stable widget ID, even if the library reorders.
static bool g_message_open = false;
static std::map<Screen, ImGuiID> return_to;
static ImGuiID restore_id;
static void go(Screen s) {
    if (!g_stack.empty() && !g_message_open) return_to[cur()] = ImGui::GetCurrentContext()->NavId;
    g_stack.push_back(s);
}
static void back() { if (g_stack.size() > 1) g_stack.pop_back(); }
static std::string g_sel_tid;              // the game the Game page shows
static std::shared_ptr<Job> g_job;         // the build or setup job on screen
static std::string g_job_tid;              // the game it builds

static std::string g_message, g_message_title;
static std::string g_log_path, g_log_text;
static std::function<void()> g_steam_run;   // waiting for Steam to close (a job)
static pid_t g_play_pid = -1; static std::string g_play_log; static double g_play_start = 0; static std::string g_play_name;
static SDL_Window *W;
static bool g_focus_first = true;          // put the controller's cursor on the first item of a new screen
static std::vector<Mii> g_miis; static int g_mii_at = -1; static bool g_miis_loaded = false; static std::string g_mii_section = "Profile";

static std::string g_confirm_label; static std::function<void()> g_confirm;   // a second button on the message box
static void message(const std::string &title, const std::string &text) { g_message_title = title; g_message = text; g_message_open = true; g_confirm = nullptr; }
static void confirm(const std::string &title, const std::string &text, const std::string &yes, std::function<void()> on_yes) { message(title, text); g_confirm_label = yes; g_confirm = std::move(on_yes); }

// ---------- the file browser (a page of its own: works with the controller, in Game Mode and on the desktop alike) ----------
struct Browser { std::string title, cwd; bool dirs = false; std::vector<std::string> exts; std::function<void(const std::string &)> pick; } B;
static void browse(const std::string &title, const std::string &start, bool dirs, std::vector<std::string> exts, std::function<void(const std::string &)> pick) {
    B.title = title; B.dirs = dirs; B.exts = std::move(exts); B.pick = std::move(pick);
    B.cwd = is_dir(start) ? start : is_file(start) ? dirname_of(start) : home();
    go(Screen::Browser); g_focus_first = true;
}

// ---------- frame pieces ----------
static void topbar(const char *subtitle) {
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 o = ImGui::GetWindowPos(); float w = ImGui::GetWindowWidth();
    bool library = cur() == Screen::Library;
    const char *heading = library ? "Library" : (subtitle && *subtitle ? subtitle : "Peanuts Native");
    draw_peanut(dl, ImVec2(o.x + px(79), o.y + px(59)), px(28), C_ACCENT);
    std::string meta = "Peanuts Native   /   " + P.version;
    ImVec2 vs = text_size(F_SEMI, 23, meta.c_str());
    float right = o.x + w - px(56) - vs.x;
    text_at(dl, F_SEMI, 23, ImVec2(right, o.y + px(48)), C_DIM, meta.c_str());
    dl->PushClipRect(o, ImVec2(right - px(32), o.y + px(100)), true);
    text_at(dl, F_DISP, 46, ImVec2(o.x + px(124), o.y + px(34)), C_TEXT, heading);
    if (library && subtitle)
        text_at(dl, F_REG, 24, ImVec2(o.x + px(152) + text_size(F_DISP, 46, heading).x, o.y + px(49)), C_DIM, subtitle);
    dl->PopClipRect();
    ImGui::SetCursorPosY(px(124)); ImGui::Dummy(ImVec2(0, 0)); ImGui::SetCursorPosY(px(124));
}
static void hints(std::initializer_list<std::pair<const char *, const char *>> items) {
    ImDrawList *dl = ImGui::GetForegroundDrawList(); ImVec2 ds = ImGui::GetIO().DisplaySize;
    float y = ds.y - px(48), x = ds.x - px(48);
    std::vector<std::pair<const char *, const char *>> v(items); std::reverse(v.begin(), v.end());
    dl->AddRectFilled(ImVec2(0, ds.y - px(88)), ds, C_PANEL);
    dl->AddLine(ImVec2(0, ds.y - px(88)), ImVec2(ds.x, ds.y - px(88)), alpha(C_DIM, 0.16f));
    for (auto &it : v) {
        ImVec2 ts = text_size(F_REG, 22, it.second); x -= ts.x; text_at(dl, F_REG, 22, ImVec2(x, y - ts.y / 2), C_DIM, it.second);
        x -= px(30); ImU32 bg = !strcmp(it.first, "A") ? C_OK : !strcmp(it.first, "B") ? C_ERR : !strcmp(it.first, "X") ? IM_COL32(110, 160, 255, 255) : C_ACCENT;
        button_glyph(dl, ImVec2(x, y), px(18), it.first, bg); x -= px(40);
    }
}
static bool drawing_message;
static bool pad_pressed(ImGuiKey k) { return (!g_message_open || drawing_message) && ImGui::IsKeyPressed(k, false); }
static bool back_pressed() { return pad_pressed(ImGuiKey_GamepadFaceRight) || pad_pressed(ImGuiKey_Escape) || ((!g_message_open || drawing_message) && ImGui::IsMouseClicked(3)); }
// Called right after the widget that should hold the controller's cursor when a screen opens
static void restore_focus() {
    if (restore_id && ImGui::GetItemID() == restore_id) {
        ImGui::SetKeyboardFocusHere(-1);
        restore_id = 0;
        g_focus_first = false;
    }
}
static void focus_here() { if (g_focus_first && !restore_id) { ImGui::SetItemDefaultFocus(); ImGui::SetKeyboardFocusHere(-1); g_focus_first = false; } }

// ---------- Prepare: the build engine copy on first start ----------
static void screen_prepare() {
    topbar("");
    ImVec2 ds = ImGui::GetIO().DisplaySize; ImDrawList *dl = ImGui::GetWindowDrawList();
    if (!g_job) { g_job = prepare_engine_job(); }
    float t = (float)ImGui::GetTime();
    draw_peanut(dl, ImVec2(ds.x / 2, ds.y / 2 - px(80) + std::sin(t * 3) * px(6)), px(70), C_ACCENT);
    std::string ph = g_job->get_phase(); if (ph.empty()) ph = "Getting ready";
    ImVec2 ts = text_size(F_SEMI, 30, ph.c_str()); text_at(dl, F_SEMI, 30, ImVec2((ds.x - ts.x) / 2, ds.y / 2 + px(30)), C_TEXT, ph.c_str());
    const char *sub = "Peanuts Native is setting up its build tools. This happens once per release.";
    ts = text_size(F_REG, 22, sub); text_at(dl, F_REG, 22, ImVec2((ds.x - ts.x) / 2, ds.y / 2 + px(80)), C_DIM, sub);
    float bw = px(520), bx = (ds.x - bw) / 2, by = ds.y / 2 + px(140);
    dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + px(10)), C_CARD, px(5));
    float seg = std::fmod(t * 0.6f, 1.4f) - 0.4f; dl->AddRectFilled(ImVec2(bx + bw * std::max(0.f, seg), by), ImVec2(bx + bw * std::min(1.f, seg + 0.4f), by + px(10)), C_ACCENT, px(5));
    if (g_job->done) {
        if (g_job->rc == 0 && engine_ok()) { g_job.reset(); g_stack.clear(); go((keys_ok() && is_dir(C.get("games_dir"))) ? Screen::Library : Screen::Setup); if (cur() == Screen::Library) LIB.rescan(); }
        else { std::string err; { std::lock_guard<std::mutex> g(g_job->mu); for (auto &l : g_job->lines) err += l + "\n"; }
               message("The build tools could not be set up", "Peanuts Native needs about 1 GB free in your home folder.\n\n" + err + "\nLog: " + g_job->log_path); g_job.reset(); }
    }
}

// ---------- Setup: keys, firmware, games folder ----------
// One card per step, side by side: its number (a tick once done), what it is, where it stands, and its button(s)
static void setup_card_begin(int n, const char *title, const char *text, bool done, const std::string &status, float w, float h) {
    ImGui::BeginChild(title, ImVec2(w, h), 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 p = ImGui::GetWindowPos();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), C_PANEL, px(20));
    if (done) dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(C_OK, 0.5f), px(20), 0, px(2));
    ImVec2 c(p.x + px(52), p.y + px(56));
    dl->AddCircleFilled(c, px(26), done ? C_OK : C_ACCENT, 40);
    if (done) { dl->AddLine(ImVec2(c.x - px(11), c.y + px(1)), ImVec2(c.x - px(3), c.y + px(9)), IM_COL32(12, 18, 30, 255), px(4)); dl->AddLine(ImVec2(c.x - px(3), c.y + px(9)), ImVec2(c.x + px(12), c.y - px(8)), IM_COL32(12, 18, 30, 255), px(4)); }
    else { char t[4]; snprintf(t, sizeof t, "%d", n); ImVec2 ts = text_size(F_SEMI, 26, t); text_at(dl, F_SEMI, 26, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), IM_COL32(12, 18, 30, 255), t); }
    text_at(dl, F_SEMI, 30, ImVec2(p.x + px(96), p.y + px(36)), C_TEXT, title);
    text_at(dl, F_REG, 21, ImVec2(p.x + px(28), p.y + px(110)), C_DIM, text, w - px(56));
    if (!status.empty()) {
        dl->PushClipRect(ImVec2(p.x + px(28), p.y), ImVec2(p.x + w - px(28), p.y + h), true);
        text_at(dl, F_SEMI, 20, ImVec2(p.x + px(28), p.y + h - px(196)), done ? C_OK : C_WARN, status.c_str());
        dl->PopClipRect();
    }
    ImGui::SetCursorPosY(h - px(162)); ImGui::Indent(px(24));
}
static void setup_card_end() { ImGui::Unindent(px(24)); ImGui::EndChild(); }
static void screen_setup() {
    topbar("Setup");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(72), gap = px(28), w = ds.x - 2 * m, cw = (w - 2 * gap) / 3, ch = std::min(px(450), ds.y - px(470));
    ImGui::SetCursorPos(ImVec2(m, px(132)));
    ImGui::PushFont(F_DISP, px(50)); ImGui::TextUnformatted("Welcome"); ImGui::PopFont();
    ImGui::SetCursorPosX(m); ImGui::PushFont(F_REG, px(25)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(m + w);
    ImGui::TextUnformatted("Peanuts Native turns Switch games you own into native apps for this handheld: each game is rebuilt for its own CPU and GPU, with no emulator in between. Set up these three things once.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    float y = ImGui::GetCursorPosY() + px(26), bw = cw - px(48);

    bool k = keys_ok(); std::string ks = C.get("keys");
    ImGui::SetCursorPos(ImVec2(m, y));
    std::vector<std::string> found = k ? std::vector<std::string>{} : detect_keys();
    setup_card_begin(1, "Your keys", "prod.keys from your own console. Peanuts Native never downloads keys and never sends them anywhere.", k,
                     k ? basename_of(dirname_of(ks)) + "/" + basename_of(ks) : found.empty() ? "Not set" : "Found one on this system", cw, ch);
    if (!found.empty()) { std::string l = "Use " + basename_of(dirname_of(dirname_of(found[0]))) + "'s keys"; if (big_button(l.c_str(), bw, true)) C.set("keys", found[0]); focus_here(); }
    else ImGui::Dummy(ImVec2(bw, px(68)));
    if (big_button(k ? "Choose another file" : "Choose prod.keys", bw, !k && found.empty())) browse("Choose your prod.keys", ks.empty() ? home() : ks, false, {".keys"}, [](const std::string &p) { C.set("keys", p); });
    if (!k && found.empty()) focus_here();
    setup_card_end();

    std::string fw = C.get("firmware"); bool f = is_file(P.data + "/firmware/fonts/standard.ttf");
    ImGui::SetCursorPos(ImVec2(m + cw + gap, y));
    setup_card_begin(2, "Your firmware", "Optional. A firmware dump from your console, as a folder or a .zip: games then show their own fonts and Miis.", f,
                     f ? "Fonts read" : "Not set (games use stand-in fonts)", cw, ch);
    ImGui::Dummy(ImVec2(bw, px(68)));
    ImGui::BeginDisabled(!k);
    if (big_button(f ? "Read another firmware" : "Choose firmware", bw)) browse("Choose your firmware folder or .zip", fw.empty() ? home() : fw, false, {".zip", "/"}, [](const std::string &p) {
        C.set("firmware", p); g_job = extract_fonts_job(p); g_job_tid.clear(); go(Screen::Build); g_focus_first = true; });
    ImGui::EndDisabled();
    setup_card_end();

    std::string gd = C.get("games_dir"); bool g = is_dir(gd);
    ImGui::SetCursorPos(ImVec2(m + 2 * (cw + gap), y));
    setup_card_begin(3, "Your games", "The folder with your dumps: .nsp, .xci, .nsz, .xcz or .nup, with their updates and DLC. Sub-folders count too.", g,
                     g ? gd : "Not set", cw, ch);
    ImGui::Dummy(ImVec2(bw, px(68)));
    if (big_button(g ? "Choose another folder" : "Choose games folder", bw, k && !g)) browse("Choose your games folder", gd.empty() ? home() : gd, true, {}, [](const std::string &p) { C.set("games_dir", p); });
    if (k && !g) focus_here();
    setup_card_end();

    ImGui::SetCursorPos(ImVec2((ds.x - px(560)) / 2, y + ch + px(34)));
    if (big_button("Go to my games", px(560), true, k && g)) { C.set("setup_done", "1"); g_stack.clear(); go(Screen::Library); LIB.rescan(); g_focus_first = true; }
    if (k && g) focus_here();
    hints({{"A", "Select"}});
}

// ---------- Library ----------
static const char *state_text(const Game &g, ImU32 &fg, ImU32 &bg) {
    switch (g.state) {
    case GameState::Ready: fg = C_OK; bg = alpha(C_OK, 0.16f); return "Ready";
    case GameState::NeedsRebuild: fg = C_WARN; bg = alpha(C_WARN, 0.16f); return "Installed · older build";
    case GameState::NeedsBuild: fg = C_ACCENT_SOFT; bg = alpha(C_ACCENT, 0.16f); return g.version_supported ? "Build" : "Build · update?";
    case GameState::Building: fg = C_ACCENT_SOFT; bg = alpha(C_ACCENT, 0.16f); return "Building";
    default: fg = C_DIM; bg = alpha(C_DIM, 0.14f); return "Not supported yet";
    }
}
static void draw_cover(ImDrawList *dl, const Game &g, ImVec2 a, ImVec2 b, float rounding) {
    SDL_Texture *t = texture(g.icon_path);
    if (t) dl->AddImageRounded((ImTextureID)(intptr_t)t, a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, rounding);
    else {
        dl->AddRectFilledMultiColor(a, b, IM_COL32(44, 50, 64, 255), IM_COL32(34, 38, 50, 255), IM_COL32(26, 29, 38, 255), IM_COL32(34, 38, 50, 255));
        dl->AddRect(a, b, IM_COL32(0, 0, 0, 0), rounding);
        std::string ini; for (auto &w : split(g.name, ' ')) if (!w.empty() && isalnum((unsigned char)w[0]) && ini.size() < 2) ini += (char)toupper((unsigned char)w[0]);
        float sz = (b.y - a.y) * 0.32f / S; ImVec2 ts = text_size(F_DISP, sz, ini.c_str());
        text_at(dl, F_DISP, sz, ImVec2((a.x + b.x - ts.x) / 2, (a.y + b.y - ts.y) / 2), IM_COL32(120, 130, 150, 255), ini.c_str());
    }
}
// ---------- updates ----------
static std::atomic<int> g_upd_state{0};   // 0 not checked, 1 checking, 2 a newer one, 3 up to date, 4 could not check
static UpdateInfo g_upd; static std::string g_upd_why; static std::mutex g_upd_mu; static bool g_upd_offered = false;
static void update_check_async() {
    if (g_upd_state == 1) return;
    g_upd_state = 1;
    std::thread([] {
        UpdateInfo u; std::string why; bool ok = update_check(u, why);
        std::lock_guard<std::mutex> l(g_upd_mu);
        if (!ok) { g_upd_why = why; g_upd_state = 4; return; }
        g_upd = u; g_upd_state = version_newer(u.version, P.version) ? 2 : 3;
    }).detach();
}
static void restart_self() {
    const char *ai = getenv("APPIMAGE");
    if (!ai) return;
    fflush(nullptr);
    execl(ai, ai, (char *)nullptr);
    message("Restart Peanuts Native", std::string("The update is installed. Close Peanuts Native and open it again (") + strerror(errno) + ").");
}
static void update_start() {
    UpdateInfo u; { std::lock_guard<std::mutex> l(g_upd_mu); u = g_upd; }
    std::string why; if (!update_possible(why)) { message("Cannot update here", "Peanuts Native can only update itself when it runs from its AppImage file: " + why + ".\n\nDownload it from github.com/" + update_repo() + "/releases instead."); return; }
    g_job = update_job(u); g_job_tid.clear();
    std::string ver = u.version;
    g_steam_run = [ver] { confirm("Updated to " + ver, "Peanuts Native " + ver + " is installed. Restart now to use it? Your games, settings and Steam shortcuts stay as they are.", "Restart now", [] { restart_self(); }); };
    go(Screen::Build); g_focus_first = true;
}
static void update_offer() {
    UpdateInfo u; { std::lock_guard<std::mutex> l(g_upd_mu); u = g_upd; }
    std::string notes = u.notes.size() > 700 ? u.notes.substr(0, 700) + "…" : u.notes;
    confirm("Update available: " + u.version, "You have " + P.version + ". " + (notes.empty() ? std::string("") : "What's new:\n" + notes + "\n\n") + "The update downloads the new AppImage and puts it in place of this one.",
            "Update now", [] { update_start(); });
}

static void request_quit() {
    if (g_job && g_job->running) {
        message("Build in progress", "Finish or cancel the current job before quitting.");
        return;
    }
    confirm("Quit Peanuts Native?", "Return to Steam.", "Quit", [] {
        SDL_Event e{}; e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e);
    });
}
static void screen_library() {
    if (g_upd_state == 2 && !g_upd_offered && !g_message_open && !(g_job && g_job->running)) { g_upd_offered = true; update_offer(); }
    std::string selected;
    char sub[96]; auto games = LIB.snapshot(); int nsup = 0, nready = 0; for (auto &g : games) { if (g.cat) nsup++; if (!g.pack_dir.empty()) nready++; }
    snprintf(sub, sizeof sub, "%d games · %d installed", (int)games.size(), nready); topbar(sub);
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (LIB.scanning) {
        char s[96]; snprintf(s, sizeof s, "Looking through your games… %d / %d", LIB.scan_done.load(), LIB.scan_total.load());
        ImVec2 o = ImGui::GetWindowPos(); text_at(dl, F_REG, 22, ImVec2(o.x + px(56), o.y + px(96)), C_ACCENT_SOFT, s);
    } else if (LIB.unreadable > 0) {
        char s[200]; int n = LIB.unreadable; snprintf(s, sizeof s, "%d file%s could not be read: are your keys from the console these games were dumped on, and new enough for them?", n, n == 1 ? "" : "s");
        ImVec2 o = ImGui::GetWindowPos(); text_at(dl, F_REG, 22, ImVec2(o.x + px(56), o.y + px(96)), C_WARN, s);
    }
    if (games.empty() && !LIB.scanning) {
        const char *t = LIB.scan_error.empty() ? "No games found yet" : "Your games folder is missing";
        std::string s = LIB.scan_error.empty() ? "Put your .nsp, .xci, .nsz, .xcz or .nup files in\n" + C.get("games_dir") + "\nand rescan." : LIB.scan_error;
        draw_peanut(dl, ImVec2(ds.x / 2, ds.y / 2 - px(120)), px(60), IM_COL32(122, 94, 46, 255));
        ImVec2 ts = text_size(F_SEMI, 34, t); text_at(dl, F_SEMI, 34, ImVec2((ds.x - ts.x) / 2, ds.y / 2 - px(30)), C_TEXT, t);
        for (int i = 0; auto &l : split(s, '\n')) { ts = text_size(F_REG, 22, l.c_str()); text_at(dl, F_REG, 22, ImVec2((ds.x - ts.x) / 2, ds.y / 2 + px(24) + i++ * px(32)), C_DIM, l.c_str()); }
        ImGui::SetCursorPos(ImVec2((ds.x - px(640)) / 2, ds.y / 2 + px(140)));
        ImGui::BeginGroup();
        if (big_button("Rescan", px(310), true)) LIB.rescan();
        focus_here();
        ImGui::SameLine(); if (big_button("Change folder", px(310))) browse("Choose your games folder", C.get("games_dir"), true, {}, [](const std::string &p) { C.set("games_dir", p); LIB.rescan(); });
        ImGui::EndGroup();
    } else {
        float gap = px(32), avail = ds.x - px(112);
        int cols = std::max(1, (int)std::round((avail + gap) / px(308)));
        float cw = std::min(px(286), std::floor((avail - (cols - 1) * gap) / cols));
        float ch = cw + px(102);
        float total = cols * cw + (cols - 1) * gap, x0 = (ImGui::GetWindowWidth() - total) / 2;
        ImGui::SetCursorPos(ImVec2(0, px(150)));
        ImGui::BeginChild("grid", ImVec2(ImGui::GetWindowWidth(), ds.y - px(150) - px(92)), 0, ImGuiWindowFlags_NoBackground);
        bool shown_unsupported_header = false; int col = 0; float y = px(12);
        for (size_t i = 0; i < games.size(); i++) {
            const Game &g = games[i];
            if (!g.cat && !shown_unsupported_header) {
                if (col) { y += ch + gap; col = 0; }
                shown_unsupported_header = true;
                ImGui::SetCursorPos(ImVec2(x0, y)); ImGui::PushFont(F_SEMI, px(26)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
                ImGui::TextUnformatted(nsup ? "Not supported yet" : "None of these games is supported yet"); ImGui::PopStyleColor(); ImGui::PopFont();
                y += px(52);
            }
            ImGui::SetCursorPos(ImVec2(x0 + col * (cw + gap), y));
            ImGui::PushID(g.tid.c_str());
            bool pressed = nav_button("card", ImVec2(cw, ch));
            if (i == 0) focus_here();
            bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); ImDrawList *gdl = ImGui::GetWindowDrawList();
            if (hov) gdl->AddRect(ImVec2(a.x - px(6), a.y - px(6)), ImVec2(b.x + px(6), b.y + px(6)), C_ACCENT, px(20), 0, px(4));
            gdl->AddRectFilled(a, b, hov ? C_CARD_HI : C_CARD, px(16));
            ImVec2 art_end(b.x, a.y + cw);
            draw_cover(gdl, g, a, art_end, px(16));
            if (!g.cat) gdl->AddRectFilled(a, art_end, alpha(C_BG, 0.55f), px(16));
            float tx = a.x + px(16), ty = art_end.y + px(10);
            gdl->PushClipRect(ImVec2(tx, ty), ImVec2(b.x - px(12), ty + 2 * px(23)), true);
            text_at(gdl, F_SEMI, 23, ImVec2(tx, ty), C_TEXT, g.name.c_str(), cw - px(28));
            gdl->PopClipRect();
            ImU32 fg, bg; const char *st = state_text(g, fg, bg);
            if (g_job && g_job->running && g_job_tid == g.tid) { st = "Building"; fg = C_ACCENT_SOFT; }
            gdl->AddCircleFilled(ImVec2(tx + px(5), b.y - px(23)), px(5), fg);
            text_at(gdl, F_SEMI, 19, ImVec2(tx + px(20), b.y - px(33)), fg, st);
            if (ImGui::IsItemFocused()) selected = g.name;
            if (pressed) { g_sel_tid = g.tid; go(Screen::Game); g_focus_first = true; }
            ImGui::PopID();
            if (++col == cols) { col = 0; y += ch + gap; }
        }
        ImGui::SetCursorPos(ImVec2(0, y + (col ? ch + gap : 0) + px(40))); ImGui::Dummy(ImVec2(1, 1));
        ImGui::EndChild();
    }
    if (pad_pressed(ImGuiKey_GamepadFaceUp) || pad_pressed(ImGuiKey_F2)) { go(Screen::Settings); g_focus_first = true; }
    if (pad_pressed(ImGuiKey_GamepadFaceLeft) || pad_pressed(ImGuiKey_F5)) LIB.rescan();
    if (back_pressed()) request_quit();
    hints({{"A", "Open"}, {"X", "Rescan"}, {"Y", "Settings"}, {"B", "Quit"}});
    if (!selected.empty() && ds.x > px(680)) {
        auto *footer = ImGui::GetForegroundDrawList();
        footer->PushClipRect(ImVec2(0, ds.y - px(88)), ImVec2(ds.x - px(740), ds.y), true);
        text_at(footer, F_SEMI, 26, ImVec2(px(56), ds.y - px(60)), C_TEXT, selected.c_str());
        footer->PopClipRect();
    }
}

// ---------- Game page ----------
static std::string version_label(const Game &g, uint32_t v) {   // the catalog's own name for an update ("1.3.0"), else its number
    if (g.cat) for (auto &b : g.cat->builds) if (b.second == v) return v ? "update " + b.first : "base game " + b.first;
    return v ? "update v" + std::to_string(v) : "base game";
}
static bool find_game(const std::string &tid, Game &out) { for (auto &g : LIB.snapshot()) if (g.tid == tid) { out = g; return true; } return false; }
static void start_build(const Game &g, bool force) { g_job = build_job(g, force); g_job_tid = g.tid; go(Screen::Build); g_focus_first = true; }
static void start_play(const Game &g, RunMode mode = RunMode::Play) {
    std::string err;
    pid_t pid = play_start(g, g_play_log, err, "", mode);
    if (pid < 0) { message("The game could not start", err); return; }
    if (mode != RunMode::Play) return_to[Screen::Benchmark] = ImGui::GetItemID();
    g_play_pid = pid; g_play_start = ImGui::GetTime(); g_play_name = g.name;
    SDL_HideWindow(W);   // the game takes the screen; the launcher comes back when it ends
}
// Add to Steam: straight away when Steam is closed; in Desktop Mode it can close Steam first (a job: Steam takes a few seconds to go)
static void add_to_steam(const std::vector<Game> &games) {
    auto run = [games] {
        std::string msg, all; int ok = 0;
        for (auto &g : games) { if (steam_add(g, msg)) ok++; else { message("Not added to Steam", msg); return; } all = msg; }
        if (games.size() == 1) message("Added to Steam", all);
        else message("Added to Steam", std::to_string(ok) + " games were added with their artwork. They show up the next time Steam starts: in Game Mode they are under Library → Non-Steam.");
    };
    if (steam_users().empty()) { message("Steam is not set up", "No Steam account was found on this handheld. Open Steam once and sign in, then try again."); return; }
    if (!steam_running()) { run(); return; }
    if (steam_game_mode()) { std::string m; steam_add(games[0], m); message("Switch to Desktop Mode first", m); return; }
    confirm("Close Steam first?", "Steam is open, and it rewrites its list of shortcuts when it closes, which would undo this. Peanuts Native can close Steam now, add the "
            + std::string(games.size() == 1 ? "game" : "games") + ", and you start Steam again afterwards (or switch back to Game Mode).", "Close Steam and add", [games, run] {
        g_job = start_job("Adding to Steam", P.logs + "/steam-" + now_stamp() + ".log", {[](Job &j) {
            j.set_phase("Closing Steam");
            std::string out; run_capture({"steam", "-shutdown"}, {}, out);
            if (steam_running()) run_capture({"flatpak", "run", "com.valvesoftware.Steam", "-shutdown"}, {}, out);
            for (int i = 0; i < 300 && steam_running(); i++) { if (j.cancelled) return 1; usleep(100000); }
            if (steam_running()) { j.add_line("[RED] Steam did not close within 30 seconds. Close it yourself (Steam menu → Exit) and try again."); return 1; }
            j.add_line("Steam is closed"); return 0; }});
        g_job_tid.clear(); g_steam_run = run; go(Screen::Build); g_focus_first = true; });
}
static void info_row(const char *k, const std::string &v, ImU32 col = C_TEXT) {
    ImGui::PushFont(F_REG, px(22)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted(k); ImGui::PopStyleColor();
    ImGui::SameLine(px(260)); ImGui::PushStyleColor(ImGuiCol_Text, v4(col)); ImGui::TextWrapped("%s", v.c_str()); ImGui::PopStyleColor(); ImGui::PopFont();
}
static void screen_benchmark() {
    Game g;
    if (!find_game(g_sel_tid, g)) { back(); return; }
    auto launch = [&](bool nup, RunMode mode) {
        Game upstream;
        refresh_build(g);
        if (!benchmark_pair(g, upstream)) {
            message("Comparison unavailable", "Both builds must match the game, update, engine and shader version.");
            return;
        }
        start_play(nup ? upstream : g, mode);
    };
    topbar("Performance test");
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    float w = std::min(px(1060), ds.x - px(112));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(130)));
    ImGui::BeginChild("bench", ImVec2(w + px(20), ds.y - px(230)), 0, ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(F_DISP, px(36));
    ImGui::TextWrapped("%s", g.name.c_str());
    ImGui::PopFont();
    ImGui::TextWrapped("Both builds use the same test saves. Keep the same Steam frame limit and repeat the same scene.");
    ImGui::Dummy(ImVec2(0, px(18)));
    if (big_button("Upstream NUP  /  Normal", w)) launch(true, RunMode::Normal);
    focus_here();
    if (big_button("Direct  /  Normal", w)) launch(false, RunMode::Normal);
    ImGui::Dummy(ImVec2(0, px(22)));
    ImGui::TextWrapped("Max clocks raise CPU and GPU speeds for one run. Expect more heat and fan noise.");
    if (big_button("Upstream NUP  /  Max clocks", w)) launch(true, RunMode::MaxClocks);
    if (big_button("Direct  /  Max clocks", w)) launch(false, RunMode::MaxClocks);
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Start test"}, {"B", "Back"}});
}

static void screen_game() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; }
    topbar("Game details");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56), cover = std::min(px(420), ds.y - px(330));
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 o = ImGui::GetWindowPos();
    // a soft wash of the accent behind the cover
    dl->AddRectFilledMultiColor(ImVec2(o.x, o.y + px(110)), ImVec2(o.x + ds.x, o.y + ds.y), alpha(C_ACCENT, 0.08f), alpha(C_ACCENT, 0.02f), alpha(C_ACCENT, 0.0f), alpha(C_ACCENT, 0.0f));
    draw_cover(dl, g, ImVec2(o.x + m, o.y + px(140)), ImVec2(o.x + m + cover, o.y + px(140) + cover), px(22));
    float x = m + cover + px(56), w = ds.x - x - m;
    ImGui::SetCursorPos(ImVec2(x, px(132)));
    ImGui::BeginChild("info", ImVec2(w, ds.y - px(132) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(F_DISP, px(44)); ImGui::PushTextWrapPos(w); ImGui::TextUnformatted(g.name.c_str()); ImGui::PopTextWrapPos(); ImGui::PopFont();
    ImU32 fg, bg; const char *st = state_text(g, fg, bg);
    bool building = g_job && g_job->running && g_job_tid == g.tid;
    ImVec2 pp = ImGui::GetCursorScreenPos(); pill(ImGui::GetWindowDrawList(), pp, building ? "Building" : st, fg, bg); ImGui::Dummy(ImVec2(0, px(44)));
    std::string files = g.is_nup ? basename_of(g.base) : (g.base.empty() ? "no base game file" : "base game");
    if (!g.is_nup) { for (auto &u : g.updates) files += ", " + version_label(g, u.version); if (!g.dlcs.empty()) files += ", " + std::to_string(g.dlcs.size()) + " DLC"; }
    info_row("Title ID", g.tid);
    info_row("Your files", files);
    if (!g.direct_manifest.empty()) info_row("Storage", "Direct · Keep original files and keys in place", C_ACCENT_SOFT);
    if (g.cat) {
        info_row("Supported", g.supported_versions().empty() ? "base game" : "update " + g.supported_versions());
        info_row("Builds with", version_label(g, g.version) + (g.version_supported ? "" : "  (not a supported update: it may not work)"), g.version_supported ? C_TEXT : C_WARN);
        { std::string lab = companion_label(g);
          if (!lab.empty()) info_row("Bottom screen", C.game(g.tid, "bottom_screen", "1") == "1" ? lab : lab + " (off in Game settings)", C.game(g.tid, "bottom_screen", "1") == "1" ? C_OK : C_DIM);
          else if (g.cat->companion) info_row("Bottom screen", "Has an Eden Duo companion that is not bundled yet: import its .dsmod.zip in Game settings", C_DIM); }
    } else info_row("Status", "Peanuts Native has no profile for this game yet. Supported games are listed on the Peanuts Native page.", C_DIM);
    if (!g.pack_dir.empty()) info_row("Build", g.state == GameState::Ready ? "ready, made from your " + version_label(g, g.version) : "older build available to play", g.state == GameState::Ready ? C_OK : C_WARN);
    ImGui::Dummy(ImVec2(0, px(18)));
    float bw = std::min(w, px(560));
    if (g.cat) {
        if (building) { if (big_button("Show the build", bw, true)) { go(Screen::Build); g_focus_first = true; } focus_here(); }
        else if (g.state == GameState::Ready) {
            if (big_button("Play", bw, true)) start_play(g);
            focus_here();
            if (!g.direct_manifest.empty() && is_file(P.bin + "/peanuts-run-upstream") &&
                is_file(P.data + "/upstream/" + g.tid + "/.pnl-built") && big_button("Performance test", bw)) {
                go(Screen::Benchmark); g_focus_first = true;
            }
            if (big_button(steam_has(g) ? "Update Steam shortcut" : "Add to Steam", bw)) add_to_steam({g});
            if (big_button("Game settings", bw)) { go(Screen::GameSettings); g_focus_first = true; }
            if (big_button("Build again", bw)) start_build(g, false);
            { std::string q = C.get("quit_combo", "1");
              const char *qt = q == "1" ? "To quit: hold Select + Start" : q == "2" ? "To quit: hold L + R + Select + Start" : q == "3" ? "To quit: hold L3 + R3 (press both sticks)" : "";
              std::string ts = std::string("In-game menu: press Select + Start together") + (*qt ? std::string("\n") + qt : std::string()); const char *t = ts.c_str();
              { ImGui::PushFont(F_REG, px(20)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + bw); ImGui::TextWrapped("%s", t); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont(); } }
        } else {
            bool can = !(g_job && g_job->running);
            if (!g.pack_dir.empty()) {
                if (big_button("Play installed build", bw, true)) start_play(g);
                focus_here();
            }
            if (big_button(g.state == GameState::NeedsRebuild ? "Build again" : "Build", bw, g.pack_dir.empty(), can && (g.is_nup || !g.base.empty()))) start_build(g, g.state == GameState::NeedsRebuild);
            focus_here();
            if (!can) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted("Another build is running."); ImGui::PopStyleColor(); }
            if (!g.is_nup && g.base.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_WARN)); ImGui::TextWrapped("The base game's file is not in your games folder. Add it and rescan."); ImGui::PopStyleColor(); }
            if (big_button("Game settings", bw)) { go(Screen::GameSettings); g_focus_first = true; }
            ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
            ImGui::TextWrapped("A build reads your game files, rewrites the game's code for this CPU and translates its shaders for this GPU. Most games take 5 to 40 minutes; you can keep using the handheld meanwhile.");
            ImGui::PopStyleColor(); ImGui::PopFont();
        }
    } else { if (big_button("Back to my games", bw)) back(); focus_here(); }
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Build progress (a game's build, or a setup job) ----------
static void screen_build() {
    if (!g_job) { back(); return; }
    topbar(g_job->title.c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56), w = ds.x - 2 * m;
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 o = ImGui::GetWindowPos();
    bool done = g_job->done, ok = done && g_job->rc == 0;
    if (done && g_steam_run) {   // Steam has closed (or not): add the games now, or leave the job's message on screen
        auto f = g_steam_run; g_steam_run = nullptr;
        if (ok) { g_job.reset(); back(); f(); return; }
    }
    std::string ph = done ? (ok ? (g_job_tid.empty() ? "Done" : "Ready to play") : (g_job->cancelled ? "Stopped" : "The build stopped")) : g_job->get_phase();
    double el = (done ? g_job->ended : std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count()) - g_job->started;
    char tm[64]; snprintf(tm, sizeof tm, "%d:%02d", (int)el / 60, (int)el % 60);
    text_at(dl, F_DISP, 40, ImVec2(o.x + m, o.y + px(136)), done ? (ok ? C_OK : C_ERR) : C_TEXT, ph.c_str());
    ImVec2 ts = text_size(F_REG, 26, tm); text_at(dl, F_REG, 26, ImVec2(o.x + ds.x - m - ts.x, o.y + px(148)), C_DIM, tm);
    float by = o.y + px(206), p = g_job->progress;
    dl->AddRectFilled(ImVec2(o.x + m, by), ImVec2(o.x + m + w, by + px(12)), C_CARD, px(6));
    if (done) dl->AddRectFilled(ImVec2(o.x + m, by), ImVec2(o.x + m + w, by + px(12)), ok ? C_OK : C_ERR, px(6));
    else if (p >= 0) dl->AddRectFilled(ImVec2(o.x + m, by), ImVec2(o.x + m + w * std::min(1.f, p), by + px(12)), C_ACCENT, px(6));
    else { float t = std::fmod((float)ImGui::GetTime() * 0.5f, 1.3f) - 0.3f; dl->AddRectFilled(ImVec2(o.x + m + w * std::max(0.f, t), by), ImVec2(o.x + m + w * std::min(1.f, t + 0.3f), by + px(12)), C_ACCENT, px(6)); }
    // the output, newest at the bottom
    ImGui::SetCursorPos(ImVec2(m, px(246)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(C_PANEL));
    ImGui::BeginChild("log", ImVec2(w, ds.y - px(246) - px(200)), 0, 0);
    ImGui::PushFont(F_REG, px(19));
    { std::lock_guard<std::mutex> g(g_job->mu);
      for (auto &l : g_job->lines) { bool red = l.find("[RED]") != std::string::npos; if (red) ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ERR)); else ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("%s", l.c_str()); ImGui::PopStyleColor(); } }
    if (!done) ImGui::SetScrollHereY(1.0f);
    ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor();
    ImGui::SetCursorPos(ImVec2(m, ds.y - px(178)));
    if (!done) { if (big_button("Stop", px(300))) g_job->cancel(); focus_here(); ImGui::SameLine(); if (big_button("Back (keeps building)", px(420))) back(); }
    else {
        if (ok && !g_job_tid.empty()) {
            static Job *refreshed = nullptr; if (refreshed != g_job.get()) { LIB.refresh_builds(); refreshed = g_job.get(); }   // once per finished build
            Game g;
            if (find_game(g_job_tid, g) && g.state == GameState::Ready) { if (big_button("Play now", px(300), true)) { g_job.reset(); back(); start_play(g); return; } focus_here(); ImGui::SameLine(); }
        }
        if (big_button("Done", px(300), g_job_tid.empty() || !ok)) { if (!ok && !g_job->cancelled) {} g_job.reset(); back(); g_focus_first = true; return; }
        if (!ok || g_job_tid.empty()) focus_here();
        ImGui::SameLine(); if (big_button("Open the full log", px(380))) { g_log_path = g_job->log_path; g_log_text = read_file(g_log_path, 4 << 20); go(Screen::Log); g_focus_first = true; }
        if (!ok) { ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::Text("Log: %s", g_job->log_path.c_str()); ImGui::PopStyleColor(); ImGui::PopFont(); }
    }
    if (back_pressed() && !g_stack.empty()) { if (done) g_job.reset(); back(); }
    hints({{"A", "Select"}, {"B", done ? "Close" : "Back"}});
}

// ---------- Log viewer ----------
static void screen_log() {
    topbar(basename_of(g_log_path).c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56);
    ImGui::SetCursorPos(ImVec2(m, px(130)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(C_PANEL));
    ImGui::BeginChild("logv", ImVec2(ds.x - 2 * m, ds.y - px(130) - px(110)), 0, 0);
    ImGui::PushFont(F_REG, px(18));
    ImGui::TextUnformatted(g_log_text.c_str(), g_log_text.c_str() + g_log_text.size());
    if (g_focus_first) { ImGui::SetScrollHereY(1.0f); g_focus_first = false; }
    float sy = ImGui::GetScrollY(), step = px(60);
    if (ImGui::IsKeyDown(ImGuiKey_GamepadDpadDown) || ImGui::IsKeyDown(ImGuiKey_DownArrow) || ImGui::IsKeyDown(ImGuiKey_GamepadLStickDown)) ImGui::SetScrollY(sy + step * 0.5f);
    if (ImGui::IsKeyDown(ImGuiKey_GamepadDpadUp) || ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_GamepadLStickUp)) ImGui::SetScrollY(sy - step * 0.5f);
    ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor();
    if (back_pressed()) back();
    hints({{"B", "Back"}});
}

// ---------- Browser ----------
static void screen_browser() {
    topbar(B.title.c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56), w = ds.x - 2 * m;
    ImGui::SetCursorPos(ImVec2(m, px(124)));
    ImGui::PushFont(F_SEMI, px(24)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT)); ImGui::TextUnformatted(B.cwd.c_str()); ImGui::PopStyleColor(); ImGui::PopFont();
    // places
    std::vector<std::pair<std::string, std::string>> places = {{"Home", home()}};
    const char *user = getenv("USER");
    for (std::string base : {std::string("/run/media/") + (user ? user : ""), std::string("/run/media"), std::string("/media/") + (user ? user : ""), std::string("/mnt")}) {
        DIR *d = opendir(base.c_str()); if (!d) continue;
        while (auto *e = readdir(d)) { if (e->d_name[0] == '.') continue; std::string p = base + "/" + e->d_name; if (is_dir(p) && base != "/run/media") places.push_back({e->d_name, p}); }
        closedir(d);
    }
    for (auto &n : {"Downloads", "Emulation", "Games", "ROMs"}) if (is_dir(home() + "/" + n)) places.push_back({n, home() + "/" + n});
    ImGui::SetCursorPosX(m);
    for (size_t i = 0; i < places.size() && i < 8; i++) { if (i) ImGui::SameLine(); ImGui::PushFont(F_REG, px(22)); if (ImGui::Button(places[i].first.c_str())) B.cwd = places[i].second; ImGui::PopFont(); }
    // entries
    std::vector<std::pair<std::string, bool>> ents;
    if (DIR *d = opendir(B.cwd.c_str())) {
        while (auto *e = readdir(d)) {
            std::string n = e->d_name; if (n == "." || n == ".." || n[0] == '.') continue;
            std::string p = B.cwd + "/" + n; bool dir = is_dir(p);
            if (!dir) { if (B.dirs) continue; bool okx = B.exts.empty(); for (auto &x : B.exts) if (x != "/" && lower(n).size() >= x.size() && lower(n).compare(n.size() - x.size(), x.size(), x) == 0) okx = true; if (!okx) continue; }
            ents.push_back({n, dir});
        }
        closedir(d);
    }
    std::sort(ents.begin(), ents.end(), [](auto &a, auto &b) { if (a.second != b.second) return a.second; return lower(a.first) < lower(b.first); });
    float listh = ds.y - ImGui::GetCursorPosY() - px(200);
    ImGui::SetCursorPosX(m);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(C_PANEL));
    ImGui::BeginChild("ents", ImVec2(w, listh), ImGuiChildFlags_NavFlattened);
    ImGui::PushFont(F_REG, px(24));
    bool first = true; float rw = w - px(44);
    auto row = [&](const std::string &name, int kind) -> bool {   // kind: 0 up, 1 folder, 2 file
        ImGui::PushID(name.c_str()); ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(58);
        bool pressed = nav_button("r", ImVec2(rw, h));
        bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(); ImDrawList *dl = ImGui::GetWindowDrawList();
        if (hov) { dl->AddRectFilled(p, ImVec2(p.x + rw, p.y + h), C_CARD_HI, px(10)); dl->AddRect(p, ImVec2(p.x + rw, p.y + h), C_ACCENT, px(10), 0, px(2)); }
        float ix = p.x + px(22), iy = p.y + h / 2;
        if (kind == 1) { dl->AddRectFilled(ImVec2(ix, iy - px(10)), ImVec2(ix + px(30), iy + px(12)), C_ACCENT, px(3)); dl->AddRectFilled(ImVec2(ix, iy - px(14)), ImVec2(ix + px(13), iy - px(8)), C_ACCENT, px(2)); }
        else if (kind == 2) { dl->AddRectFilled(ImVec2(ix + px(4), iy - px(14)), ImVec2(ix + px(26), iy + px(14)), C_DIM, px(3)); dl->AddRectFilled(ImVec2(ix + px(8), iy - px(6)), ImVec2(ix + px(22), iy - px(4)), C_PANEL); dl->AddRectFilled(ImVec2(ix + px(8), iy + px(1)), ImVec2(ix + px(22), iy + px(3)), C_PANEL); }
        else { dl->AddTriangleFilled(ImVec2(ix + px(15), iy - px(12)), ImVec2(ix + px(3), iy + px(6)), ImVec2(ix + px(27), iy + px(6)), C_DIM); }
        ImVec2 ts = text_size(F_REG, 24, name.c_str());
        text_at(dl, kind == 2 ? F_SEMI : F_REG, 24, ImVec2(p.x + px(72), iy - ts.y / 2), kind == 2 ? C_ACCENT_SOFT : C_TEXT, name.c_str());
        ImGui::PopID(); return pressed;
    };
    if (B.cwd != "/") { if (row("Up one folder", 0)) { B.cwd = dirname_of(B.cwd); g_focus_first = true; } if (first) focus_here(); first = false; }
    for (auto &e : ents) {
        if (row(e.first, e.second ? 1 : 2)) {
            std::string p = B.cwd + "/" + e.first;
            if (e.second) { B.cwd = p; g_focus_first = true; }
            else { auto pick = B.pick; back(); g_focus_first = true; pick(p); ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor(); return; }
        }
        if (first) focus_here();
        first = false;
    }
    if (ents.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_FAINT)); ImGui::TextUnformatted(B.dirs ? "No folders here." : "No matching files here."); ImGui::PopStyleColor(); }
    ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor();
    ImGui::SetCursorPos(ImVec2(m, ds.y - px(170)));
    bool want_dir = B.dirs || std::find(B.exts.begin(), B.exts.end(), "/") != B.exts.end();
    if (want_dir) { if (big_button("Use this folder", px(380), true)) { auto pick = B.pick; std::string p = B.cwd; back(); g_focus_first = true; pick(p); return; } ImGui::SameLine(); }
    if (big_button("Cancel", px(260))) { back(); g_focus_first = true; return; }
    if (back_pressed()) { back(); return; }
    if (pad_pressed(ImGuiKey_GamepadFaceLeft) && B.cwd != "/") {
        B.cwd = dirname_of(B.cwd); g_focus_first = true;
    }
    if (pad_pressed(ImGuiKey_GamepadFaceUp) && want_dir) { auto pick = B.pick; std::string p = B.cwd; back(); pick(p); return; }
    hints(want_dir ? std::initializer_list<std::pair<const char *, const char *>>{{"A", "Open"}, {"Y", "Use this folder"}, {"X", "Up"}, {"B", "Cancel"}}
                   : std::initializer_list<std::pair<const char *, const char *>>{{"A", "Open / choose"}, {"X", "Up"}, {"B", "Cancel"}});
}

// ---------- Settings ----------
static bool toggle_row(const char *label, const char *desc, bool v, float w) {
    ImGui::PushID(label);
    float wrap = std::max(px(120), w - px(144));
    float h = desc ? px(76) + text_size(F_REG, 20, desc, wrap).y : px(70);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(); ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? C_CARD_HI : C_CARD, px(14));
    if (hov) dl->AddRect(p, ImVec2(p.x + w, p.y + h), C_ACCENT, px(14), 0, px(3));
    text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(desc ? 14 : 20)), C_TEXT, label);
    if (desc) text_at(dl, F_REG, 20, ImVec2(p.x + px(24), p.y + px(54)), C_DIM, desc, wrap);
    float sw = px(72), sh = px(38), sx = p.x + w - sw - px(24), sy = p.y + (h - sh) / 2;
    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + sw, sy + sh), v ? C_ACCENT : IM_COL32(60, 66, 80, 255), sh / 2);
    dl->AddCircleFilled(ImVec2(v ? sx + sw - sh / 2 : sx + sh / 2, sy + sh / 2), sh / 2 - px(4), v ? C_BG : C_TEXT, 24);
    ImGui::PopID();
    return pressed;
}
static bool choice_row(const char *label, const char *desc, const std::vector<std::pair<std::string, std::string>> &opts, std::string &value, float w) {
    size_t idx = 0; for (size_t i = 0; i < opts.size(); i++) if (opts[i].first == value) idx = i;
    std::string shown = "<  " + opts[idx].second + "  >";
    ImVec2 ts = text_size(F_SEMI, 24, shown.c_str());
    ImGui::PushID(label);
    float wrap = std::max(px(120), w - ts.x - px(88));
    float h = desc ? px(76) + text_size(F_REG, 20, desc, wrap).y : px(70);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(); ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? C_CARD_HI : C_CARD, px(14));
    if (hov) dl->AddRect(p, ImVec2(p.x + w, p.y + h), C_ACCENT, px(14), 0, px(3));
    text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(desc ? 14 : 20)), C_TEXT, label);
    if (desc) text_at(dl, F_REG, 20, ImVec2(p.x + px(24), p.y + px(54)), C_DIM, desc, wrap);
    text_at(dl, F_SEMI, 24, ImVec2(p.x + w - ts.x - px(28), p.y + (h - ts.y) / 2), C_ACCENT_SOFT, shown.c_str());
    bool changed = false;
    if (pressed || (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadRight) || pad_pressed(ImGuiKey_RightArrow)))) { idx = (idx + 1) % opts.size(); changed = true; }
    if (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadLeft) || pad_pressed(ImGuiKey_LeftArrow))) { idx = (idx + opts.size() - 1) % opts.size(); changed = true; }
    if (changed) value = opts[idx].first;
    ImGui::PopID();
    return changed;
}
static void detail_row(const char *label, const std::string &value, float w) {
    ImGui::PushFont(F_SEMI, px(26));
    ImGui::TextUnformatted(label);
    ImGui::PopFont();
    ImGui::PushFont(F_REG, px(24));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
static void link_row(const char *label, const std::string &value, float w, std::function<void()> on) {
    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(96);
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(); ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? C_CARD_HI : C_CARD, px(14));
    if (hov) dl->AddRect(p, ImVec2(p.x + w, p.y + h), C_ACCENT, px(14), 0, px(3));
    text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(14)), C_TEXT, label);
    dl->PushClipRect(p, ImVec2(p.x + w - px(60), p.y + h), true);
    text_at(dl, F_REG, 20, ImVec2(p.x + px(24), p.y + px(54)), value.empty() ? C_FAINT : C_DIM, value.empty() ? "not set" : value.c_str());
    dl->PopClipRect();
    text_at(dl, F_SEMI, 30, ImVec2(p.x + w - px(48), p.y + px(28)), C_DIM, ">");
    ImGui::PopID();
    if (pressed) on();
}
static void section(const char *t, bool first = false) { if (!first) ImGui::Dummy(ImVec2(0, px(10))); ImGui::PushFont(F_SEMI, px(22)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT)); ImGui::TextUnformatted(t); ImGui::PopStyleColor(); ImGui::PopFont(); }

static void screen_settings() {
    topbar("Settings");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("set", ImVec2(w + px(48), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    section("Your files", true);
    link_row("Keys", C.get("keys"), w, [] { browse("Choose your prod.keys", C.get("keys").empty() ? home() : C.get("keys"), false, {".keys"}, [](const std::string &p) { C.set("keys", p); LIB.rescan(); }); });
    focus_here();
    link_row("Games folder", C.get("games_dir"), w, [] { browse("Choose your games folder", C.get("games_dir"), true, {}, [](const std::string &p) { C.set("games_dir", p); LIB.rescan(); }); });
    link_row("Updates & DLC folder", C.get("updates_dir").empty() ? std::string("Optional: a folder of updates and DLC, matched to the games in your games folder") : C.get("updates_dir"), w, [] {
        browse("Choose your updates & DLC folder", C.get("updates_dir").empty() ? C.get("games_dir") : C.get("updates_dir"), true, {}, [](const std::string &p) { C.set("updates_dir", p); LIB.rescan(); }); });
    if (!C.get("updates_dir").empty()) link_row("Stop using the updates & DLC folder", C.get("updates_dir"), w, [] { C.set("updates_dir", ""); LIB.rescan(); });
    link_row("Firmware (fonts)", is_file(P.data + "/firmware/fonts/standard.ttf") ? C.get("firmware") : std::string(), w, [] {
        browse("Choose your firmware folder or .zip", C.get("firmware").empty() ? home() : C.get("firmware"), false, {".zip", "/"}, [](const std::string &p) { C.set("firmware", p); g_job = extract_fonts_job(p); g_job_tid.clear(); go(Screen::Build); g_focus_first = true; }); });
    link_row("Build folder", builds_root(), w, [] { browse("Choose where builds are kept", builds_root(), true, {}, [](const std::string &p) { C.set("builds_dir", p); LIB.rescan(); }); });
#ifdef DM_NCZ_DIRECT
    if (toggle_row("Load originals directly", "Keep files and keys. Supports NSP, XCI and block NSZ / XCZ. Solid files use .nup.", C.on("nsp_direct", false), w))
#else
    if (toggle_row("Load NSP / XCI directly", "Keep original files and keys in place. Compressed games use a full .nup.", C.on("nsp_direct", false), w))
#endif
        C.set("nsp_direct", C.on("nsp_direct", false) ? "0" : "1");
    section("Play defaults");
    { std::string v = C.get("layout", "switch");
      if (choice_row("Button layout", "Switch: A is the right button, as on the Switch. Labels: A is the button labelled A.", {{"switch", "Switch"}, {"xbox", "Labels"}}, v, w)) C.set("layout", v); }
    { std::string v = C.get("quit_combo", "1");
      if (choice_row("Quit a game", "Hold these buttons for 1.5 seconds while playing to close the game", {{"1", "Select + Start"}, {"2", "L + R + Select + Start"}, {"3", "L3 + R3"}, {"0", "Off"}}, v, w)) C.set("quit_combo", v); }
    if (is_file(P.bin + "/peanuts-run-upstream")) {
        detail_row("Test clocks", "Play uses your current power profile. Choose Max clocks under Performance test for a single run.", w);
    } else {
        if (toggle_row("Max clocks while playing", clocks_helper_installed() ? "CPU and GPU held at their highest speed while a game runs" : "Needs a one-time setup with your password (below)", C.on("max_clocks", true), w)) C.set("max_clocks", C.on("max_clocks", true) ? "0" : "1");
        if (!clocks_helper_installed()) link_row("Set up max clocks", "Installs a small helper so no password is asked each time", w, [] {
            std::string inst = clocks_installer_path(); std::string out; const char *user = getenv("USER");
            int rc = run_capture({"pkexec", "env", std::string("PN_USER=") + (user ? user : ""), "sh", inst}, {}, out);
            if (rc == 0 && clocks_helper_installed()) message("Max clocks are set up", "Games now run with the CPU and GPU at full speed. You can turn it off here or per game.");
            else message("Set up max clocks in a terminal", "Open a terminal (Konsole) in Desktop Mode and run:\n\n    sudo sh " + inst + "\n\nThen come back here." + (out.empty() ? "" : "\n\n" + trim(out))); });
    }
    if (toggle_row("Motion controls", "The controller's gyro, for games that use it", C.on("gyro", true), w)) C.set("gyro", C.on("gyro", true) ? "0" : "1");
    if (toggle_row("Rumble", nullptr, C.on("rumble", true), w)) C.set("rumble", C.on("rumble", true) ? "0" : "1");
    if (toggle_row("Background shader builds", "Smoother start; a few effects may pop in late the first time", C.on("pso_async", true), w)) C.set("pso_async", C.on("pso_async", true) ? "0" : "1");
    { std::vector<std::pair<std::string, std::string>> o = {{"system", "ArmadaOS's"}};
      for (const char *d : {"stable", "newest"}) { std::string ver = trim(read_file(P.share + "/turnip/" + d + "/VERSION")); if (!ver.empty()) o.push_back({d, std::string(d[0] == 's' ? "Stable " : "Newest ") + ver}); }
      std::string v = C.get("gpu_driver", "system");
      if (o.size() > 1 && choice_row("Graphics driver", "The Turnip GPU driver games use. Try another if models stretch or the picture flickers: Stable is Mesa's newest release, Newest its development version", o, v, w)) C.set("gpu_driver", v); }
    { std::string v = C.get("display", "0");
      if (choice_row("Screen", "Which display games open on (the Thor's top screen is the first)", {{"0", "First"}, {"1", "Second"}}, v, w)) C.set("display", v); }
    if (toggle_row("Play in a window", "For Desktop Mode; F11 switches while playing", C.on("windowed", false), w)) C.set("windowed", C.on("windowed", false) ? "0" : "1");
    { std::string v = C.get("crt", "0");
      if (choice_row("CRT filter", "How every game's picture is drawn: as an old TV, a handheld's dots or an LCD's stripes (each game can pick its own)", {{"0", "Off"}, {"1", "Scanlines"}, {"2", "CRT"}, {"3", "Curved CRT"}, {"4", "Dot matrix"}, {"5", "LCD3x"}}, v, w)) C.set("crt", v); }
    if (toggle_row("Record performance", "Show stats instead of the companion and log one sample per second while the stats screen is visible.", C.on("performance_log", false), w))
        C.set("performance_log", C.on("performance_log", false) ? "0" : "1");
    if (toggle_row("Bottom screen stats", "Games without a companion show frame rate, GPU, CPU, temperature, power and RAM on the bottom screen", C.on("bottom_stats", true), w)) C.set("bottom_stats", C.on("bottom_stats", true) ? "0" : "1");
    if (toggle_row("CRT filter on the bottom screen too", "The companion's page gets the game's CRT look as well", C.on("crt_bottom", false), w)) C.set("crt_bottom", C.on("crt_bottom", false) ? "0" : "1");
    { std::string v = C.get("bottom_video", "wayland");
      if (choice_row("Bottom screen window", "How the companion's window joins ArmadaOS's bottom screen. Wayland: the way ArmadaOS's own apps join it (touch works). X11: the old way", {{"x11", "X11"}, {"wayland", "Wayland"}}, v, w)) C.set("bottom_video", v); }
    section("Miis");
    link_row("Your Miis", "Make Miis that games list as the console's own (Mario Kart, Tomodachi Life, ...)", w, [] { g_miis_loaded = false; go(Screen::Miis); g_focus_first = true; });
    section("Steam");
    link_row("Add all built games to Steam", steam_users().empty() ? "Steam is not set up on this handheld" : "Shortcuts with artwork, so they can be played from Game Mode", w, [] {
        std::vector<Game> ready; for (auto &g : LIB.snapshot()) if (g.state == GameState::Ready) ready.push_back(g);
        if (ready.empty()) message("No games to add", "Build a game first; built games can then be added to Steam."); else add_to_steam(ready); });
    if (P.version.find("-handheld") == std::string::npos) {
    section("Updates");
    if (toggle_row("Check for updates when it starts", "Asks GitHub for a newer Peanuts Native for Linux; it never updates without asking you", C.get("update_check", "1") == "1", w))
        C.set("update_check", C.get("update_check", "1") == "1" ? "0" : "1");
    { int st = g_upd_state; std::string v; { std::lock_guard<std::mutex> l(g_upd_mu); v = st == 2 ? "Version " + g_upd.version + " is available (you have " + P.version + ")" : st == 3 ? "You have the newest version (" + P.version + ")" : st == 1 ? "Checking…" : st == 4 ? "Could not check: " + g_upd_why : "You have " + P.version; }
      if (st == 2) link_row("Update now", v, w, [] { update_offer(); });
      else link_row("Check for updates", v, w, [] { update_check_async(); }); }
    }
    if (big_button("Quit Peanuts Native", px(480))) request_quit();
    // One read-only navigation stop. Let ImGui scroll the whole text into
    // view without making the individual lines look or behave like buttons.
    ImGui::Dummy(ImVec2(0, px(12)));
    ImVec2 about = ImGui::GetCursorScreenPos();
    ImGui::PushFont(F_SEMI, px(26));
    ImGui::TextColored(v4(C_ACCENT_SOFT), "About");
    ImGui::PopFont();
    { std::string why; bool t = tools_ok(&why);
      detail_row("Build tools", t ? "Python 3.14, the importer, .NET 10 and spirv-val are bundled and ready" : why, w); }
    detail_row("Logs", P.logs, w);
    ImGui::PushFont(F_REG, px(24)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(w);
    ImGui::TextUnformatted("Peanuts Native for Linux, built on Peanuts Native by igawa6 (a fork of Banana Native by moceure, built on nxnative by seedds) and the Eden Duo companion runtime. "
                           "GPL-3.0-or-later. It contains no Nintendo code, keys or firmware, and plays only games you dumped from your own console.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    ImVec2 end(about.x + w, ImGui::GetCursorScreenPos().y);
    ImGui::ItemAdd(ImRect(about, end), ImGui::GetID("about-text"));
    bool reading = ImGui::IsItemFocused();
    if (reading) {
        auto y = about.y + px(14);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(about.x + px(96), y), ImVec2(end.x, y), C_ACCENT, px(2));
    }
    ImGui::Dummy(ImVec2(0, px(16)));
    ImGui::EndChild();
    if (back_pressed()) back();
    if (reading) hints({{"B", "Back"}});
    else hints({{"A", "Change"}, {"B", "Back"}});
}

// ---------- Miis (Settings › Miis): the player's own, which games list as the console's (DM_MII_DB) ----------
static void miis_save() { if (!mii_save(g_miis)) message("Not saved", "The Miis could not be written to " + P.data + "/mii."); }
static ImU32 rgb_col(uint32_t c, int a = 255) { return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, a); }

// A drawing of a Mii from its numbers (not the console's model): the face in its skin colour, hair, eyes, eyebrows, nose, mouth, facial hair, glasses and mole
static void draw_mii(ImDrawList *dl, ImVec2 c, float r, const Mii &m) {
    ImU32 skin = rgb_col(mii_color_rgb("faceline_color", m.get("faceline_color"))), hair = rgb_col(mii_color_rgb("hair_color", m.get("hair_color")));
    ImU32 eyec = rgb_col(mii_color_rgb("eye_color", m.get("eye_color"))), brow = rgb_col(mii_color_rgb("eyebrow_color", m.get("eyebrow_color")));
    ImU32 mouth = rgb_col(mii_color_rgb("mouth_color", m.get("mouth_color"))), beard = rgb_col(mii_color_rgb("beard_color", m.get("beard_color")));
    ImU32 fav = rgb_col(mii_color_rgb("favorite_color", m.get("favorite_color"))), glass = rgb_col(mii_color_rgb("glass_color", m.get("glass_color")));
    float wide = 0.85f + m.get("build") / 127.f * 0.3f, tall = 0.9f + m.get("height") / 127.f * 0.2f;
    // shirt in the favourite colour
    dl->AddRectFilled(ImVec2(c.x - r * 0.95f * wide, c.y + r * 0.95f), ImVec2(c.x + r * 0.95f * wide, c.y + r * 1.6f), fav, r * 0.4f, ImDrawFlags_RoundCornersTop);
    // hair behind, face
    int ht = m.get("hair_type");
    if (ht != 30 && ht != 31) dl->AddEllipseFilled(ImVec2(c.x, c.y - r * 0.12f), ImVec2(r * 0.98f * wide, r * 0.98f * tall), hair, 0, 48);
    float fw = r * (0.78f + (m.get("faceline_type") % 4) * 0.03f) * wide, fh = r * 0.86f * tall;
    dl->AddEllipseFilled(ImVec2(c.x, c.y + r * 0.08f), ImVec2(fw, fh), skin, 0, 48);
    // fringe
    if (ht != 30 && ht != 31) {
        float side = m.get("hair_flip") ? -1.f : 1.f;
        dl->PathArcTo(ImVec2(c.x, c.y - r * 0.12f), r * 0.86f * wide, 3.14159f * 1.05f, 3.14159f * 1.95f, 32);
        dl->PathLineTo(ImVec2(c.x + side * r * 0.55f * wide, c.y - r * 0.30f)); dl->PathLineTo(ImVec2(c.x - side * r * 0.30f * wide, c.y - r * 0.42f));
        dl->PathFillConvex(hair);
    }
    // eyes and eyebrows
    float ex = r * (0.18f + m.get("eye_x") * 0.022f), ey = c.y + r * (-0.05f + (m.get("eye_y") - 12) * 0.03f), es = r * (0.06f + m.get("eye_scale") * 0.012f);
    for (int sgn : {-1, 1}) {
        ImVec2 e(c.x + sgn * ex, ey);
        dl->AddEllipseFilled(e, ImVec2(es * 1.1f, es * (1.1f + (m.get("eye_aspect") - 3) * 0.12f)), IM_COL32(255, 255, 255, 255), 0, 20);
        dl->AddCircleFilled(e, es * 0.62f, eyec, 16); dl->AddCircleFilled(e, es * 0.28f, IM_COL32(15, 15, 15, 255), 12);
        float bx = r * (0.18f + m.get("eyebrow_x") * 0.022f), by = c.y + r * (-0.05f + (m.get("eyebrow_y") - 10) * 0.03f) - es * 1.9f, bw = r * (0.12f + m.get("eyebrow_scale") * 0.01f);
        float tilt = (m.get("eyebrow_rotate") - 6) * 0.012f * r;
        dl->AddLine(ImVec2(c.x + sgn * (bx - bw), by + tilt), ImVec2(c.x + sgn * (bx + bw), by - tilt), brow, r * 0.05f);
    }
    // nose, mouth
    float ny = c.y + r * (0.18f + (m.get("nose_y") - 9) * 0.025f), ns = r * (0.04f + m.get("nose_scale") * 0.008f);
    dl->AddCircleFilled(ImVec2(c.x, ny), ns, IM_COL32(0, 0, 0, 40), 16);
    float my = c.y + r * (0.45f + (m.get("mouth_y") - 13) * 0.025f), mw = r * (0.12f + m.get("mouth_scale") * 0.015f), mh = r * (0.03f + m.get("mouth_aspect") * 0.01f);
    dl->AddEllipseFilled(ImVec2(c.x, my), ImVec2(mw, mh), mouth, 0, 24);
    // beard, mustache
    if (m.get("beard_type")) dl->AddEllipseFilled(ImVec2(c.x, c.y + r * 0.62f), ImVec2(fw * 0.75f, r * 0.28f), beard, 0, 32);
    if (m.get("beard_type")) dl->AddEllipseFilled(ImVec2(c.x, my), ImVec2(mw * 1.1f, mh * 1.4f), mouth, 0, 24);
    if (m.get("mustache_type")) { float yy = my - mh - r * 0.05f - (m.get("mustache_y") - 10) * r * 0.01f, ww = r * (0.12f + m.get("mustache_scale") * 0.015f);
        dl->AddEllipseFilled(ImVec2(c.x - ww * 0.5f, yy), ImVec2(ww * 0.55f, r * 0.05f), beard, 0, 16); dl->AddEllipseFilled(ImVec2(c.x + ww * 0.5f, yy), ImVec2(ww * 0.55f, r * 0.05f), beard, 0, 16); }
    // glasses, mole
    if (m.get("glass_type")) { float gs = es * (1.9f + m.get("glass_scale") * 0.15f), gy = ey + (m.get("glass_y") - 10) * r * 0.012f;
        for (int sgn : {-1, 1}) dl->AddCircle(ImVec2(c.x + sgn * ex, gy), gs, glass, 24, r * 0.035f);
        dl->AddLine(ImVec2(c.x - ex + gs, gy), ImVec2(c.x + ex - gs, gy), glass, r * 0.03f); }
    if (m.get("mole_type")) dl->AddCircleFilled(ImVec2(c.x + (m.get("mole_x") - 8) * r * 0.06f, c.y + (m.get("mole_y") - 10) * r * 0.035f), r * (0.02f + m.get("mole_scale") * 0.004f), IM_COL32(40, 25, 20, 255), 12);
}

// A number row: Left / Right (or A) step through the console's range; a colour field shows its colour
static bool num_row(const MiiField &f, Mii &m, float w) {
    ImGui::PushID(f.key);
    ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(70);
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(); ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? C_CARD_HI : C_CARD, px(14));
    if (hov) dl->AddRect(p, ImVec2(p.x + w, p.y + h), C_ACCENT, px(14), 0, px(3));
    text_at(dl, F_SEMI, 24, ImVec2(p.x + px(22), p.y + px(20)), C_TEXT, f.label);
    int v = m.get(f.key); std::string k = f.key; bool colour = k.find("color") != std::string::npos;
    std::string shown = k == "gender" ? (v ? "Female" : "Male") : (k == "hair_flip" || k == "mole_type") ? (v ? "Yes" : "No")
                      : std::to_string(v - f.min + 1) + " / " + std::to_string(f.max - f.min + 1);
    shown = "<  " + shown + "  >";
    ImVec2 ts = text_size(F_SEMI, 23, shown.c_str()); float tx = p.x + w - ts.x - px(24);
    text_at(dl, F_SEMI, 23, ImVec2(tx, p.y + (h - ts.y) / 2), C_ACCENT_SOFT, shown.c_str());
    if (colour) dl->AddRectFilled(ImVec2(tx - px(52), p.y + px(17)), ImVec2(tx - px(16), p.y + h - px(17)), rgb_col(mii_color_rgb(k, v)), px(8));
    int d = 0;
    if (pressed || (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadRight) || pad_pressed(ImGuiKey_RightArrow)))) d = 1;
    if (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadLeft) || pad_pressed(ImGuiKey_LeftArrow))) d = -1;
    if (ImGui::IsItemFocused() && pad_pressed(ImGuiKey_GamepadR1)) d = 10;
    if (ImGui::IsItemFocused() && pad_pressed(ImGuiKey_GamepadL1)) d = -10;
    if (d) { int n = f.max - f.min + 1; int x = ((v - f.min + d) % n + n) % n + f.min; m.set(f.key, x); }
    ImGui::PopID();
    return d != 0;
}

// ---------- the Mii editor, as the Android app's (dev.peanuts.mii.MiiEditor): the live Mii drawn from the firmware's parts (mii_render.cpp), the parts of the
// current tab as pictures to pick, and the tab's colours, placing and sizes. L1 / R1 change the tab, Y is Random, X is Undo, + is Done, B leaves (asking first) ----------
struct MiiPic { SDL_Texture *t = nullptr; int used = 0; };
static std::map<std::string, MiiPic> g_pics; static int g_pic_frame = 0;
// A picture of m (key names it), made off the screen thread; nullptr until it is there
static SDL_Texture *mii_pic(const std::string &key, const Mii &m, int size, float yaw, float zoom, bool front) {
    auto it = g_pics.find(key);
    if (it != g_pics.end()) { it->second.used = g_pic_frame; return it->second.t; }
    std::vector<uint8_t> rgba; int n = 0;
    if (mii_render_take(key, rgba, n)) {
        SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, n, n);
        if (t) { SDL_UpdateTexture(t, nullptr, rgba.data(), n * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND_PREMULTIPLIED); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR); }
        g_pics[key] = {t, g_pic_frame};
        return t;
    }
    mii_render_request(key, m, size, yaw, zoom, front);
    return nullptr;
}
static void mii_pics_trim() {   // at most 700 pictures: the ones not shown longest go
    g_pic_frame++;
    if (g_pics.size() <= 700) return;
    std::vector<std::pair<int, std::string>> by; for (auto &e : g_pics) by.push_back({e.second.used, e.first});
    std::sort(by.begin(), by.end());
    for (size_t i = 0; i + 600 < by.size(); i++) { auto it = g_pics.find(by[i].second); if (it->second.t) SDL_DestroyTexture(it->second.t); g_pics.erase(it); }
}
static std::string mii_key(const Mii &m) { return std::to_string(std::hash<std::string>{}(mii_charinfo(m) + m.name)); }

struct MiiGroup { const char *field; int count; const char *label; float zoom; };
struct MiiTab { const char *name; std::vector<MiiGroup> groups; const char *color; int palette; const char *across, *down; std::vector<std::array<const char *, 4>> steps; };
enum { PAL_COMMON = 0, PAL_SKIN, PAL_FAVORITE };
static const std::vector<MiiTab> &mii_tabs() {
    static const std::vector<MiiTab> t = {
        {"Hair", {{"hair_type", 132, nullptr, 0.95f}}, "hair_color", PAL_COMMON, nullptr, nullptr, {}},
        {"Eyes", {{"eye_type", 60, nullptr, 2.1f}}, "eye_color", PAL_COMMON, "eye_x", "eye_y",
         {{"eye_scale", "Size", "Smaller", "Bigger"}, {"eye_aspect", "Shape", "Rounder", "Taller"}, {"eye_rotate", "Turn", "Less", "More"}}},
        {"Mouth", {{"mouth_type", 36, nullptr, 2.1f}}, "mouth_color", PAL_COMMON, nullptr, "mouth_y", {{"mouth_scale", "Size", "Smaller", "Bigger"}, {"mouth_aspect", "Shape", "Flatter", "Taller"}}},
        {"Brows", {{"eyebrow_type", 24, nullptr, 2.1f}}, "eyebrow_color", PAL_COMMON, "eyebrow_x", "eyebrow_y",
         {{"eyebrow_scale", "Size", "Smaller", "Bigger"}, {"eyebrow_aspect", "Shape", "Flatter", "Taller"}, {"eyebrow_rotate", "Turn", "Less", "More"}}},
        {"Nose", {{"nose_type", 18, nullptr, 2.1f}}, nullptr, PAL_COMMON, nullptr, "nose_y", {{"nose_scale", "Size", "Smaller", "Bigger"}}},
        {"Face", {{"faceline_type", 12, "Shape", 1.35f}, {"faceline_wrinkle", 12, "Wrinkles", 1.6f}, {"faceline_make", 12, "Make-up", 1.6f}}, "faceline_color", PAL_SKIN, nullptr, nullptr, {}},
        {"Extras", {{"glass_type", 20, "Glasses", 1.6f}, {"beard_type", 6, "Beard", 1.4f}, {"mustache_type", 6, "Mustache", 1.8f}, {"mole_type", 2, "Mole", 1.8f}}, nullptr, PAL_COMMON, nullptr, nullptr, {}},
        {"Body", {}, "favorite_color", PAL_FAVORITE, nullptr, nullptr, {}},
    };
    return t;
}
// In Extras: the picked group's colour, across, down and size
static std::array<const char *, 4> mii_extra(const std::string &f) {
    if (f == "glass_type") return {"glass_color", nullptr, "glass_y", "glass_scale"};
    if (f == "beard_type") return {"beard_color", nullptr, nullptr, nullptr};
    if (f == "mustache_type") return {"beard_color", nullptr, "mustache_y", "mustache_scale"};
    return {nullptr, "mole_x", "mole_y", "mole_scale"};
}
static std::vector<int> mii_classic(const std::string &f) {
    if (f == "eye_color") return {8, 9, 10, 11, 12, 13};
    if (f == "mouth_color") return {19, 20, 21, 22, 23};
    if (f == "glass_color") return {8, 14, 15, 16, 17, 18};
    return {8, 1, 2, 3, 4, 5, 6, 7};
}
static struct MiiEd {
    Mii m; int index = -1; std::string original; std::vector<std::map<std::string, int>> undo; int tab = 0; std::string group; bool more = false;
    float yaw = 0, drag_yaw = 0; bool focus_tile = true; int pad_start[2] = {0, 0}; bool pad_drag = false; char name[64] = "";
} ED;
static const MiiField *mii_field_of(const std::string &k) { for (auto &f : mii_fields()) if (k == f.key) return &f; return nullptr; }
static void mii_edit_open(int index, const Mii &m) {
    ED = MiiEd(); ED.index = index; ED.m = m; ED.original = index >= 0 ? mii_charinfo(m) + m.name : ""; snprintf(ED.name, sizeof ED.name, "%s", m.name.c_str());
    mii_render_drop_pending(); go(Screen::MiiEdit); g_focus_first = true;
}
static void ed_change(const char *field, int v) {
    if (!field) return;
    if (ED.m.get(field) == v) return;
    ED.undo.push_back(ED.m.v); if (ED.undo.size() > 200) ED.undo.erase(ED.undo.begin());
    ED.m.set(field, v);
}
static const MiiGroup *ed_group() {
    auto &t = mii_tabs()[ED.tab];
    for (auto &g : t.groups) if (ED.group == g.field) return &g;
    return t.groups.empty() ? nullptr : &t.groups[0];
}
static bool ed_changed() { return ED.index < 0 || mii_charinfo(ED.m) + ED.m.name != ED.original; }
static void ed_done() {
    if (ED.index < 0 && g_miis.size() >= 100) { message("Too many Miis", "There are already 100 Miis. Delete one first."); return; }
    ED.m.name = mii_clean_name(ED.name); if (ED.m.name.empty()) ED.m.name = "Mii";
    if (ED.index >= 0 && ED.index < (int)g_miis.size()) g_miis[ED.index] = ED.m; else g_miis.push_back(ED.m);
    miis_save(); back();
}
static void ed_leave() {
    if (!ed_changed() || (ED.index < 0 && ED.undo.empty())) { back(); return; }
    confirm("Leave without saving?", "The changes to this Mii are not kept.", "Leave", [] { back(); });
}
static void ed_set_tab(int t) { int n = (int)mii_tabs().size(); ED.tab = ((t % n) + n) % n; ED.group.clear(); ED.more = false; ED.focus_tile = true; mii_render_drop_pending(); }

// A swatch: the colour, ringed when it is the field's value
static bool ed_swatch(const char *id, uint32_t rgb, bool on, ImVec2 sz) {
    ImGui::PushID(id); ImVec2 p = ImGui::GetCursorScreenPos();
    bool pr = nav_button("s", sz); bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), rgb_col(rgb), px(9));
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), on ? C_ACCENT : hov ? C_ACCENT_SOFT : IM_COL32(60, 66, 80, 255), px(9), 0, px(on ? 4 : hov ? 3 : 1));
    ImGui::PopID(); return pr;
}
static void ed_palette(const char *field, int palette, float w) {
    auto rgb = [&](int k) { return palette == PAL_SKIN ? mii_color_rgb("faceline_color", k) : palette == PAL_FAVORITE ? mii_color_rgb("favorite_color", k) : mii_color_rgb("hair_color", k); };
    auto grid = [&](const std::vector<int> &which, int cols, float h) {
        float gap = px(6), sw = (w - gap * (cols - 1)) / cols;
        for (size_t i = 0; i < which.size(); i++) {
            if (i % cols) ImGui::SameLine(0, gap);
            char id[16]; snprintf(id, sizeof id, "c%d", which[i]);
            if (ed_swatch(id, rgb(which[i]), ED.m.get(field) == which[i], ImVec2(sw, h))) ed_change(field, which[i]);
        }
    };
    if (palette == PAL_COMMON) {
        auto cl = mii_classic(field); bool in = std::find(cl.begin(), cl.end(), ED.m.get(field)) != cl.end();
        grid(cl, 8, px(46));
        if (ED.more || !in) { std::vector<int> all(100); for (int k = 0; k < 100; k++) all[k] = k; ImGui::Dummy(ImVec2(0, px(4))); grid(all, 10, px(30)); }
        else { ImGui::PushFont(F_SEMI, px(20)); if (ImGui::Button("More colours", ImVec2(w, px(44)))) ED.more = true; ImGui::PopFont(); }
    } else { std::vector<int> all(palette == PAL_SKIN ? 10 : 12); for (size_t k = 0; k < all.size(); k++) all[k] = (int)k; grid(all, palette == PAL_SKIN ? 5 : 6, px(50)); }
}
static void ed_stepper(const char *field, const char *label, const char *less, const char *more, float w) {
    const MiiField *f = mii_field_of(field); if (!f) return;
    ImGui::PushID(field); ImGui::PushFont(F_SEMI, px(20));
    float lw = px(78), vw = px(86), bw = (w - lw - vw - px(16)) / 2;
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(lw);
    if (ImGui::Button(less, ImVec2(bw, px(46)))) ed_change(field, ED.m.get(field) - 1);
    ImGui::SameLine(0, px(8));
    char v[32]; snprintf(v, sizeof v, "%d of %d", ED.m.get(field) - f->min + 1, f->max - f->min + 1);
    ImVec2 c = ImGui::GetCursorScreenPos(); ImVec2 ts = text_size(F_SEMI, 20, v);
    text_at(ImGui::GetWindowDrawList(), F_SEMI, 20, ImVec2(c.x + (vw - ts.x) / 2, c.y + (px(46) - ts.y) / 2), C_DIM, v);
    ImGui::Dummy(ImVec2(vw, px(46))); ImGui::SameLine(0, px(8));
    if (ImGui::Button(more, ImVec2(bw, px(46)))) ed_change(field, ED.m.get(field) + 1);
    ImGui::PopFont(); ImGui::PopID();
}
// Place: buttons for each way, and a pad to drag (a step every 22 px); a whole drag is one Undo
static void ed_place(const char *across, const char *down, float w) {
    ImGui::PushFont(F_SEMI, px(20));
    float bw = (w - px(24)) / 4;
    if (down) { if (ImGui::Button("Up", ImVec2(bw, px(46)))) ed_change(down, ED.m.get(down) - 1); ImGui::SameLine(0, px(8));
                if (ImGui::Button("Down", ImVec2(bw, px(46)))) ed_change(down, ED.m.get(down) + 1); }
    if (across) { if (down) ImGui::SameLine(0, px(8)); if (ImGui::Button("Closer", ImVec2(bw, px(46)))) ed_change(across, ED.m.get(across) - 1); ImGui::SameLine(0, px(8));
                  if (ImGui::Button("Apart", ImVec2(bw, px(46)))) ed_change(across, ED.m.get(across) + 1); }
    ImGui::PopFont();
    ImVec2 p = ImGui::GetCursorScreenPos(); ImVec2 sz(w, px(120));
    ImGui::InvisibleButton("pad", sz, ImGuiButtonFlags_MouseButtonLeft);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(32, 37, 48, 255), px(14)); dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(60, 66, 80, 255), px(14));
    const char *t = across && down ? "Drag here: up and down moves it, sideways spaces it" : "Drag here: up and down moves it";
    ImVec2 ts = text_size(F_REG, 19, t); text_at(dl, F_REG, 19, ImVec2(p.x + (sz.x - ts.x) / 2, p.y + (sz.y - ts.y) / 2), C_DIM, t);
    if (ImGui::IsItemActivated()) { ED.pad_start[0] = across ? ED.m.get(across) : 0; ED.pad_start[1] = down ? ED.m.get(down) : 0; ED.undo.push_back(ED.m.v); ED.pad_drag = true; }
    if (ImGui::IsItemActive()) {
        ImVec2 d = ImGui::GetMouseDragDelta(0, 0); float step = px(22);
        if (across) ED.m.set(across, ED.pad_start[0] + (int)std::lround(d.x / step));
        if (down) ED.m.set(down, ED.pad_start[1] + (int)std::lround(d.y / step));
    } else if (ED.pad_drag) { ED.pad_drag = false; if (!ED.undo.empty() && ED.undo.back() == ED.m.v) ED.undo.pop_back(); }
}

static void screen_mii_edit() {
    mii_pics_trim();
    auto &tabs = mii_tabs(); const MiiTab &t = tabs[ED.tab];
    topbar(ED.index >= 0 ? ("Edit " + ED.m.name).c_str() : "New Mii");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float W2 = std::min(ds.x - px(80), px(1760)), left = (ds.x - W2) / 2, top = px(118), bottom = ds.y - px(92);
    bool parts = mii_parts_present() && mii_render_status().empty();
    // ---- the tabs and the header's buttons
    ImGui::SetCursorPos(ImVec2(left, top));
    ImGui::PushFont(F_SEMI, px(22));
    for (int i = 0; i < (int)tabs.size(); i++) {
        bool on = i == ED.tab;
        ImGui::PushStyleColor(ImGuiCol_Button, v4(on ? C_ACCENT : C_CARD)); ImGui::PushStyleColor(ImGuiCol_Text, v4(on ? IM_COL32(12, 18, 30, 255) : C_TEXT));
        if (ImGui::Button(tabs[i].name, ImVec2(std::min(px(118), (W2 - px(3 * 156 + 20)) / tabs.size() - px(6)), px(50)))) ed_set_tab(i);
        ImGui::PopStyleColor(2); ImGui::SameLine(0, px(6));
    }
    float bx = left + W2 - px(3 * 150 + 12);
    ImGui::SetCursorPos(ImVec2(bx, top));
    if (ImGui::Button("Random (Y)", ImVec2(px(150), px(50)))) { ED.undo.push_back(ED.m.v); Mii r = mii_random(ED.m.name); ED.m.v = r.v; }
    ImGui::SameLine(0, px(6));
    ImGui::BeginDisabled(ED.undo.empty());
    if (ImGui::Button("Undo (X)", ImVec2(px(150), px(50))) && !ED.undo.empty()) { ED.m.v = ED.undo.back(); ED.undo.pop_back(); }
    ImGui::EndDisabled(); ImGui::SameLine(0, px(6));
    ImGui::PushStyleColor(ImGuiCol_Button, v4(C_ACCENT)); ImGui::PushStyleColor(ImGuiCol_Text, v4(IM_COL32(12, 18, 30, 255)));
    if (ImGui::Button("Done (+)", ImVec2(px(150), px(50)))) ed_done();
    ImGui::PopStyleColor(2); ImGui::PopFont();
    float y0 = top + px(66), h = bottom - y0;
    // ---- the live Mii: turned by the right stick or by dragging it
    float pw = std::min(px(440), W2 * 0.27f), tw = px(450), mw = W2 - pw - tw - px(40);
    {
        ImDrawList *bg = ImGui::GetWindowDrawList();
        ImVec2 a(left, y0), b(left + pw, y0 + std::min(h, pw * 1.25f));
        bg->AddRectFilled(a, b, C_PANEL, px(18));
        float rx = ImGui::GetKeyData(ImGuiKey_GamepadRStickRight)->AnalogValue - ImGui::GetKeyData(ImGuiKey_GamepadRStickLeft)->AnalogValue;
        if (std::fabs(rx) > 0.2f) ED.yaw = std::clamp(ED.yaw + rx * 3.f, -80.f, 80.f);
        ImGui::SetCursorScreenPos(a); ImGui::InvisibleButton("turn", ImVec2(b.x - a.x, b.y - a.y));
        if (ImGui::IsItemActivated()) ED.drag_yaw = ED.yaw;
        if (ImGui::IsItemActive()) ED.yaw = std::clamp(ED.drag_yaw + ImGui::GetMouseDragDelta(0, 0).x * 0.4f, -80.f, 80.f);
        if (parts) {
            int yq = (int)std::lround(ED.yaw / 5) * 5;
            static SDL_Texture *last = nullptr; static std::string last_key;
            std::string key = "p:" + mii_key(ED.m) + ":" + std::to_string(yq);
            SDL_Texture *tx = mii_pic(key, ED.m, 512, (float)yq, 1.f, true);
            if (tx) { last = tx; last_key = key; } else if (last && !g_pics.count(last_key)) last = nullptr;
            float side = std::min(b.x - a.x, b.y - a.y) - px(20);
            ImVec2 c((a.x + b.x) / 2, (a.y + b.y) / 2);
            if (last) bg->AddImage((ImTextureID)(intptr_t)last, ImVec2(c.x - side / 2, c.y - side / 2), ImVec2(c.x + side / 2, c.y + side / 2));
        } else {
            draw_mii(bg, ImVec2((a.x + b.x) / 2, a.y + (b.y - a.y) * 0.42f), (b.x - a.x) * 0.28f, ED.m);
            std::string why = mii_render_status().empty() ? "Your firmware's Mii parts are missing: import your firmware (Settings) to see your Mii as games show it. This is a sketch." : mii_render_status();
            ImGui::PushFont(F_REG, px(18)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_FAINT));
            ImGui::SetCursorScreenPos(ImVec2(a.x + px(16), b.y - px(92))); ImGui::PushTextWrapPos(b.x - px(16)); ImGui::TextUnformatted(why.c_str()); ImGui::PopTextWrapPos();
            ImGui::PopStyleColor(); ImGui::PopFont();
        }
        if (parts) text_at(bg, F_REG, 17, ImVec2(a.x + px(16), b.y - px(30)), C_FAINT, "Turn: right stick, or drag");
    }
    // ---- the tiles: this Mii with each part of the tab
    ImGui::SetCursorPos(ImVec2(left + pw + px(20), y0));
    ImGui::BeginChild("tiles", ImVec2(mw, h), 0, ImGuiWindowFlags_NoBackground);
    {
        int cols = std::max(3, (int)(mw / px(150))); float gap = px(10), ts = (mw - px(14) - gap * (cols - 1)) / cols;
        if (t.groups.empty()) {   // Body: the favourite colour, big
            section("Favourite colour");
            ed_palette("favorite_color", PAL_FAVORITE, mw - px(14));
            if (ED.focus_tile) { ED.focus_tile = false; }
        }
        for (auto &g : t.groups) {
            if (g.label) section(g.label);
            for (int k = 0; k < g.count; k++) {
                if (k % cols) ImGui::SameLine(0, gap);
                ImGui::PushID(g.field); ImGui::PushID(k);
                bool on = ED.m.get(g.field) == k, current = ed_group() == &g;
                if (on && current && ED.focus_tile) { ImGui::SetKeyboardFocusHere(); ED.focus_tile = false; g_focus_first = false; }
                ImVec2 p = ImGui::GetCursorScreenPos();
                bool pr = nav_button("t", ImVec2(ts, ts));
                bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(), vis = ImGui::IsItemVisible();
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(p, ImVec2(p.x + ts, p.y + ts), hov ? C_CARD_HI : C_CARD, px(14));
                if (vis) {
                    if (parts) {
                        Mii v = ED.m; v.set(g.field, k);
                        if (!strcmp(g.field, "mole_type") && k == 1) v.set("mole_scale", std::max(4, v.get("mole_scale")));
                        SDL_Texture *tx = mii_pic(std::string("t:") + g.field + ":" + mii_key(v) + ":" + std::to_string((int)(g.zoom * 100)), v, 160, 0, g.zoom, false);
                        if (tx) { dl->PushClipRect(p, ImVec2(p.x + ts, p.y + ts), true); dl->AddImageRounded((ImTextureID)(intptr_t)tx, p, ImVec2(p.x + ts, p.y + ts), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, px(14)); dl->PopClipRect(); }
                    } else { char n[8]; snprintf(n, sizeof n, "%d", k + 1); ImVec2 q = text_size(F_SEMI, 24, n); text_at(dl, F_SEMI, 24, ImVec2(p.x + (ts - q.x) / 2, p.y + (ts - q.y) / 2), C_DIM, n); }
                }
                dl->AddRect(p, ImVec2(p.x + ts, p.y + ts), on ? C_ACCENT : hov ? C_ACCENT_SOFT : IM_COL32(44, 50, 63, 255), px(14), 0, px(on ? 4 : hov ? 3 : 1));
                if (pr) { ED.group = g.field; ed_change(g.field, k); }
                if (ImGui::IsItemFocused() && ED.group != g.field && t.groups.size() > 1) ED.group = g.field;   // the tools follow the group the cursor is in
                ImGui::PopID(); ImGui::PopID();
            }
        }
        if (const MiiGroup *g = ed_group()) {
            const MiiField *f = mii_field_of(g->field);
            ImGui::Dummy(ImVec2(0, px(6)));
            ImGui::PushFont(F_REG, px(19)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
            ImGui::Text("%s %d of %d", g->label ? g->label : t.name, ED.m.get(g->field) + 1, f ? f->max - f->min + 1 : g->count);
            ImGui::PopStyleColor(); ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0, px(30)));
    }
    ImGui::EndChild();
    // ---- the tools: colour, placing, sizes; Body's name, gender, height and build
    ImGui::SetCursorPos(ImVec2(left + W2 - tw, y0));
    ImGui::BeginChild("tools", ImVec2(tw, h), 0, ImGuiWindowFlags_NoBackground);
    {
        float w = tw - px(16);
        const char *color = t.color, *across = t.across, *down = t.down; std::vector<std::array<const char *, 4>> steps = t.steps; std::string title = t.name;
        if (!strcmp(t.name, "Extras")) { const MiiGroup *g = ed_group(); auto x = mii_extra(g->field); color = x[0]; across = x[1]; down = x[2]; steps.clear(); if (x[3]) steps.push_back({x[3], "Size", "Smaller", "Bigger"}); title = g->label; }
        ImGui::PushFont(F_DISP, px(28)); ImGui::TextUnformatted(title.c_str()); ImGui::PopFont();
        std::vector<const char *> resets; if (across) resets.push_back(across); if (down) resets.push_back(down); for (auto &s : steps) resets.push_back(s[0]);
        if (!resets.empty()) { ImGui::SameLine(w - px(120)); ImGui::PushFont(F_SEMI, px(20));
            if (ImGui::Button("Reset", ImVec2(px(120), px(40)))) { Mii d = mii_default(0, "x"); ED.undo.push_back(ED.m.v); for (auto r : resets) ED.m.set(r, d.get(r)); }
            ImGui::PopFont(); }
        if (!strcmp(t.name, "Body")) {
            section("Name");
            ImGui::PushFont(F_SEMI, px(24)); ImGui::SetNextItemWidth(w);
            if (ImGui::InputTextWithHint("##name", "Name (10 characters)", ED.name, sizeof ED.name)) ED.m.name = mii_clean_name(ED.name);
            ImGui::PopFont();
            section("Gender");
            ImGui::PushFont(F_SEMI, px(22));
            for (int gsel = 0; gsel < 2; gsel++) {
                bool on = ED.m.get("gender") == gsel; if (gsel) ImGui::SameLine(0, px(8));
                ImGui::PushStyleColor(ImGuiCol_Button, v4(on ? C_ACCENT : C_CARD)); ImGui::PushStyleColor(ImGuiCol_Text, v4(on ? IM_COL32(12, 18, 30, 255) : C_TEXT));
                if (ImGui::Button(gsel ? "Female" : "Male", ImVec2((w - px(8)) / 2, px(50)))) ed_change("gender", gsel);
                ImGui::PopStyleColor(2);
            }
            ImGui::PopFont();
            for (const char *bf : {"height", "build"}) {
                section(!strcmp(bf, "height") ? "Height" : "Build");
                int v = ED.m.get(bf); ImGui::SetNextItemWidth(w); ImGui::PushID(bf);
                if (ImGui::SliderInt("##s", &v, 0, 127, "")) ED.m.set(bf, v);
                if (ImGui::IsItemActivated()) ED.undo.push_back(ED.m.v);
                ImGui::PopID();
            }
            if (ED.index >= 0) {
                section("This Mii");
                int at = ED.index;
                if (at > 0) link_row("Make it the first", "The first Mii owns your amiibo and comes first in games", w, [at] { std::swap(g_miis[0], g_miis[at]); miis_save(); ED.index = 0; });
                if (g_miis.size() < 100) link_row("Duplicate", "A copy to change, as a new Mii", w, [] { Mii c = ED.m; Mii n = mii_default(0, c.name + " 2"); n.v = c.v; mii_edit_open(-1, n); });
                link_row("Delete", "Removes it from your Miis", w, [at] { confirm("Delete " + g_miis[at].name + "?", "Games will no longer list it.", "Delete", [at] { g_miis.erase(g_miis.begin() + at); miis_save(); back(); }); });
            }
        }
        if (color && strcmp(t.name, "Body")) { section("Colour"); ed_palette(color, t.palette, w); }
        if (!strcmp(t.name, "Hair")) {
            ImGui::Dummy(ImVec2(0, px(6)));
            if (toggle_row("Part on the other side", "The hair's parting flipped", ED.m.get("hair_flip") != 0, w)) ed_change("hair_flip", ED.m.get("hair_flip") ? 0 : 1);
        }
        if (across || down) { section("Place"); ed_place(across, down, w); }
        if (!steps.empty()) section("Size and shape");
        for (auto &s : steps) ed_stepper(s[0], s[1], s[2], s[3], w);
        ImGui::Dummy(ImVec2(0, px(30)));
    }
    ImGui::EndChild();
    // ---- the controller
    bool typing = ImGui::GetIO().WantTextInput;
    if (!typing) {
        if (pad_pressed(ImGuiKey_GamepadL1) || pad_pressed(ImGuiKey_PageUp)) ed_set_tab(ED.tab - 1);
        if (pad_pressed(ImGuiKey_GamepadR1) || pad_pressed(ImGuiKey_PageDown)) ed_set_tab(ED.tab + 1);
        if (pad_pressed(ImGuiKey_GamepadFaceUp)) { ED.undo.push_back(ED.m.v); Mii r = mii_random(ED.m.name); ED.m.v = r.v; }
        if (pad_pressed(ImGuiKey_GamepadFaceLeft) && !ED.undo.empty()) { ED.m.v = ED.undo.back(); ED.undo.pop_back(); }
        if (pad_pressed(ImGuiKey_GamepadStart)) ed_done();
        if (back_pressed()) ed_leave();
    }
    hints({{"L1/R1", "Tab"}, {"A", "Pick"}, {"Y", "Random"}, {"X", "Undo"}, {"+", "Done"}, {"B", "Back"}});
}

static void screen_miis() {
    mii_pics_trim();
    if (!g_miis_loaded) { g_miis = mii_load(); g_miis_loaded = true; }
    topbar("Miis");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("miis", ImVec2(w + px(20), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(w);
    ImGui::TextUnformatted("Your own Miis. Games that ask for a Mii (Mario Kart 8 Deluxe, Tomodachi Life, Miitopia and others) list them as the console's own, before the six "
                           "default Miis, and the first one is the owner of your amiibo. Up to 100.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont(); ImGui::Dummy(ImVec2(0, px(8)));
    if (g_miis.size() < 100) {
        link_row("New Mii", "Starts from one of the console's default Miis", w, [] { mii_edit_open(-1, mii_default((int)(g_miis.size() % 6), "Mii " + std::to_string(g_miis.size() + 1))); });
        focus_here();
        link_row("Random Mii", "A surprise face to start from", w, [] { mii_edit_open(-1, mii_random("Mii " + std::to_string(g_miis.size() + 1))); });
    }
    if (!g_miis.empty()) section("Your Miis");
    for (int i = 0; i < (int)g_miis.size(); i++) {
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(110);
        bool pressed = nav_button("mii", ImVec2(w, h));
        bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(); ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? C_CARD_HI : C_CARD, px(14));
        if (hov) dl->AddRect(p, ImVec2(p.x + w, p.y + h), C_ACCENT, px(14), 0, px(3));
        dl->PushClipRect(p, ImVec2(p.x + w, p.y + h), true);
        SDL_Texture *pic = mii_parts_present() && mii_render_status().empty() ? mii_pic("l:" + mii_key(g_miis[i]), g_miis[i], 200, 0, 1.f, false) : nullptr;
        if (pic) dl->AddImage((ImTextureID)(intptr_t)pic, ImVec2(p.x + px(16), p.y + px(4)), ImVec2(p.x + px(118), p.y + px(106)));
        else draw_mii(dl, ImVec2(p.x + px(70), p.y + px(52)), px(40), g_miis[i]);
        dl->PopClipRect();
        text_at(dl, F_SEMI, 27, ImVec2(p.x + px(140), p.y + px(22)), C_TEXT, g_miis[i].name.c_str());
        text_at(dl, F_REG, 20, ImVec2(p.x + px(140), p.y + px(62)), C_DIM, i == 0 ? "First: your amiibo's owner. A: edit" : "A: edit");
        if (pressed) { g_mii_at = i; mii_edit_open(i, g_miis[i]); }
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Open"}, {"B", "Back"}});
}

// ---------- amiibo (a game's settings › amiibo): the player's own, added from the list or from .bin dumps ----------
static std::string g_amiibo_tid;
static void screen_amiibo() {
    Game g; if (!find_game(g_amiibo_tid, g)) { back(); return; }
    topbar(("amiibo · " + g.name).c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("amb", ImVec2(w + px(20), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    std::string tid = g.tid; bool on = amiibo_on(tid);
    if (toggle_row("amiibo for this game", "Peanuts' stand takes the game's amiibo reader; place one from the in-game menu (Start + Select)", on, w)) C.set(tid + ".amiibo", on ? "0" : "1");
    focus_here();
    link_row("Add an amiibo", "From the list of every amiibo (the ones that work in this game first)", w, [] { go(Screen::AmiiboAdd); g_focus_first = true; });
    link_row("Import amiibo dumps", "A .bin file or a folder of them (only the figure's ID and UID are read)", w, [] {
        browse("Choose an amiibo .bin or a folder", home() + "/Downloads", false, {".bin", "/"}, [](const std::string &p) {
            std::string why; int n = amiibo_import(p, why);
            if (n) message("amiibo added", std::to_string(n) + (n == 1 ? " amiibo is" : " amiibo are") + " now yours, for every game."); else message("Nothing added", why); }); });
    auto own = amiibo_own();
    section(own.empty() ? "You have no amiibo yet" : "Your amiibo (for every game)");
    for (auto &o : own) {
        std::string uses = amiibo_uses(tid, o.id);
        std::string d = (uses.empty() ? std::string("Not listed for this game") : "In this game: " + uses) + (o.areas ? " · keeps game data" : "");
        std::string key = o.key, nm = amiibo_title(o.name);
        ImGui::PushID(key.c_str());
        link_row(nm.c_str(), amiibo_series_of(o.id) + " series · " + d, w, [key, nm] { confirm("Remove " + nm + "?", "It is taken out of your amiibo, with the data games kept on it.", "Remove", [key] { amiibo_remove(key); }); });
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Select"}, {"B", "Back"}});
}
static void screen_amiibo_add() {
    Game g; if (!find_game(g_amiibo_tid, g)) { back(); return; }
    topbar("Add an amiibo");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("amba", ImVec2(w + px(20), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    static char q[64] = "";
    ImGui::PushFont(F_SEMI, px(24)); ImGui::SetNextItemWidth(w); ImGui::InputTextWithHint("##q", "Search every amiibo by name", q, sizeof q); ImGui::PopFont();
    std::string ql = lower(trim(q));
    auto add = [](const AmiiboInfo &a) {
        std::string nm = amiibo_title(a.name);
        if (amiibo_add_listed(a.id).empty()) message("Not added", "It could not be saved in " + amiibo_dir() + ".");
        else message("amiibo added", nm + " is yours now: place it from the in-game menu (Start + Select, then amiibo).");
    };
    int shown = 0;
    if (ql.empty()) {
        auto fit = amiibo_fitting(g.tid);
        section(fit.empty() ? "AmiiboAPI lists no amiibo for this game: search above" : "amiibo that work in this game");
        for (auto &a : fit) { ImGui::PushID(a.id.c_str()); std::string u = amiibo_series_of(a.id) + " series · " + amiibo_uses(g.tid, a.id);
                              link_row(amiibo_title(a.name).c_str(), u, w, [a, add] { add(a); }); ImGui::PopID(); if (!shown++) focus_here(); if (shown > 300) break; }
    } else {
        section("Found");
        for (auto &a : amiibo_db().all) {
            if (lower(a.name).find(ql) == std::string::npos) continue;
            std::string u = amiibo_uses(g.tid, a.id); ImGui::PushID(a.id.c_str());
            link_row(amiibo_title(a.name).c_str(), amiibo_series_of(a.id) + " series · " + (u.empty() ? "not listed for this game" : "in this game: " + u), w, [a, add] { add(a); });
            ImGui::PopID();
            if (++shown >= 80) break;
        }
        if (!shown) { ImGui::PushFont(F_REG, px(21)); ImGui::TextUnformatted("No amiibo by that name."); ImGui::PopFont(); }
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (!ImGui::GetIO().WantTextInput && back_pressed()) back();
    hints({{"A", "Add"}, {"B", "Back"}});
}

static void screen_game_settings() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; }
    topbar(("Settings · " + g.name).c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("gset", ImVec2(w + px(48), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));   // screenshots of the lower rows
    w -= px(4);
    auto key = [&](const char *k) { return g.tid + "." + k; };
    auto gv = [&](const char *k, const char *def) { return C.game(g.tid, k, def); };
    { std::string v = gv("layout", "switch"); if (choice_row("Button layout", nullptr, {{"switch", "Switch"}, {"xbox", "Labels"}}, v, w)) C.set(key("layout"), v); focus_here(); }
    { std::string sys = system_lang_code(), sysname = "English (US)";
      for (auto &l : GAME_LANGUAGES) if (l.first == sys) sysname = l.second;
      std::vector<std::pair<std::string, std::string>> opts = {{"", "System (" + sysname + ")"}};
      for (auto &l : GAME_LANGUAGES) opts.push_back(l);
      std::string v = gv("language", "");
      if (choice_row("Game language", "The language the game is told the console uses. A game without it picks one of its own", opts, v, w)) C.set(key("language"), v); }
    { std::string v = gv("upscaler", "sgsr");
      if (choice_row("Upscaler", "How the picture is scaled up to the screen (and what replaces a game's own upscaler)", {{"sgsr", "SGSR 1"}, {"fsr", "FSR 1"}, {"bilinear", "Bilinear"}, {"nearest", "Nearest"}, {"native", "Game's own"}}, v, w)) C.set(key("upscaler"), v); }
    if (gv("upscaler", "sgsr") == "fsr") { std::string v = gv("upscaler_sharp", "0.25");
      if (choice_row("FSR sharpness", nullptr, {{"-1", "Off"}, {"1", "Softer"}, {"0.5", "Soft"}, {"0.25", "Default"}, {"0", "Max"}}, v, w)) C.set(key("upscaler_sharp"), v); }
    { std::string v = gv("console_mode", "auto"); if (choice_row("Console mode", "Docked games render at a higher resolution; handheld runs lighter", {{"auto", "Game default"}, {"handheld", "Handheld"}, {"docked", "Docked"}}, v, w)) C.set(key("console_mode"), v); }
    { std::string v = gv("crt", "0");
      if (choice_row("CRT filter", "An old TV's scanlines, a handheld's dots or an LCD's stripes over the picture", {{"0", "Off"}, {"1", "Scanlines"}, {"2", "CRT"}, {"3", "Curved CRT"}, {"4", "Dot matrix"}, {"5", "LCD3x"}}, v, w)) C.set(key("crt"), v); }
    if (!is_file(P.bin + "/peanuts-run-upstream") && toggle_row("Max clocks while playing", nullptr, gv("max_clocks", "1") == "1", w)) C.set(key("max_clocks"), gv("max_clocks", "1") == "1" ? "0" : "1");
    { std::string lab = companion_label(g);
      std::string d = lab.empty() ? (C.on("bottom_stats", true) ? "No companion yet (import one below): the bottom screen shows the stats page" : "No companion package for this game yet (import one below)") : lab + ", on the Thor's bottom screen";
      if (toggle_row("Bottom screen companion", d.c_str(), gv("bottom_screen", "1") == "1", w)) C.set(key("bottom_screen"), gv("bottom_screen", "1") == "1" ? "0" : "1");
      if (gv("bottom_screen", "1") == "1" && toggle_row("Fast companion", "Reads the game's memory directly: a smooth bottom screen. Turn off if the game crashes only with it on", gv("companion_fast", "1") == "1", w)) C.set(key("companion_fast"), gv("companion_fast", "1") == "1" ? "0" : "1");
      if (gv("bottom_screen", "1") == "1" && toggle_row("Companion can change the game", "Lets the companion write into the game (some hide the game's HUD). Turn off if a game crashes only with the companion on", gv("companion_writes", "1") == "1", w)) C.set(key("companion_writes"), gv("companion_writes", "1") == "1" ? "0" : "1");
      std::string tid = g.tid;
      link_row("Import a companion package", "An Eden Duo .dsmod.zip (Android-only ones are converted). Tip: a .dsmod.zip put in your games folder imports itself", w, [tid] {
          browse("Choose a .dsmod.zip", home() + "/Downloads", false, {".zip"}, [tid](const std::string &p) {
              std::string why; std::string got = companion_import(p, why);
              if (got.empty()) message("Not imported", why);
              else if (got != tid) message("Imported for another game", "That package is for title " + got + ", not this game. It is kept and used when you play that game.");
              else { Game gg; C.set(tid + ".companion_pick", "");   // a new import: automatic again, so the import is used when it fits
                     std::string lab = find_game(tid, gg) ? companion_label(gg) : "It";
                     message("Companion imported", lab + " is used on the bottom screen from the next time you play."); } }); });
      { auto cs = companion_choices(g);
        if (cs.size() > 1) {
            std::vector<std::pair<std::string, std::string>> opts = {{"", "Automatic"}};
            for (auto &c : cs) opts.push_back({c.key, c.name + (c.key == "imported" ? " (imported)" : "") + (c.fits ? "" : " (other update)")});
            std::string v = gv("companion_pick", "");
            if (choice_row("Companion package", "This game has more than one. Automatic: your imported one, else the one made for your update", opts, v, w)) C.set(key("companion_pick"), v);
        } } }
    { std::string tid = g.tid; bool fits = !amiibo_fitting(tid).empty();
      link_row("amiibo", std::string(amiibo_on(tid) ? "On" : "Off") + (fits ? " · this game uses amiibo" : "") + " · your amiibo and the stand", w, [tid] { g_amiibo_tid = tid; go(Screen::Amiibo); g_focus_first = true; }); }
    if (toggle_row("Background shader builds", nullptr, gv("pso_async", "1") == "1", w)) C.set(key("pso_async"), gv("pso_async", "1") == "1" ? "0" : "1");
    if (toggle_row("RAM saver", "Keeps big texture pools in a file instead of memory (for the largest games)", gv("ram_saver", "0") == "1", w)) C.set(key("ram_saver"), gv("ram_saver", "0") == "1" ? "0" : "1");
    { std::string cap = latest_capture(g.tid);   // a debug capture saved from the in-game menu (PNL_CAPTURE_MENU=1): replayed here, pictures of each drawing step beside it
      if (!cap.empty()) { Game gg = g; link_row("Replay the debug capture", basename_of(cap) + " · writes a picture of each drawing step", w, [gg, cap] {
          std::string log, err; pid_t pid = play_start(gg, log, err, cap);
          if (pid < 0) message("The replay could not start", err);
          else message("Replaying the capture", "This takes a few minutes. When the game's log in the logs folder ends with \"replay ended\", send that log and the folder " + basename_of(cap) + ".out (zip it) from the captures folder."); }); } }
    if (toggle_row("Android's way", "Runs the game with Peanuts Native's Android settings instead of this port's Linux fixes (for comparing)", gv("android_way", "0") == "1", w)) C.set(key("android_way"), gv("android_way", "0") == "1" ? "0" : "1");
    if (toggle_row("Motion controls", nullptr, gv("gyro", "1") == "1", w)) C.set(key("gyro"), gv("gyro", "1") == "1" ? "0" : "1");
    if (toggle_row("Rumble", nullptr, gv("rumble", "1") == "1", w)) C.set(key("rumble"), gv("rumble", "1") == "1" ? "0" : "1");
    { std::string v = gv("display", "0"); if (choice_row("Screen", nullptr, {{"0", "First"}, {"1", "Second"}}, v, w)) C.set(key("display"), v); }
    if (toggle_row("Play in a window", nullptr, gv("windowed", "0") == "1", w)) C.set(key("windowed"), gv("windowed", "0") == "1" ? "0" : "1");
    // saves: from and to Eden (and its relatives), as a .zip, and the backups made before each import
    { section("Saves");
      std::string tid = g.tid, name = g.name;
      static std::string s_tid; static std::vector<EmuSave> s_emu; static std::vector<std::pair<std::string, std::string>> s_bk; static int s_gen = -1; static int s_dirty = 0;
      if (s_tid != tid || s_gen != s_dirty) { s_tid = tid; s_gen = s_dirty; s_emu = saves_from_emus(tid); s_bk = save_backups(tid); }
      bool have = save_exists(tid);
      const EmuSave *emain = nullptr, *edev = nullptr;
      for (auto &e : s_emu) { if (e.kind == "main" && !emain) emain = &e; }
      if (emain) for (auto &e : s_emu) if (e.kind == "device" && e.emu == emain->emu && !edev) edev = &e;
      auto when = [](long long t) { char b[64]; time_t tt = (time_t)t; strftime(b, sizeof b, "%Y-%m-%d %H:%M", localtime(&tt)); return std::string(b); };
      if (emain) {
          std::string emu = emain->emu; emu[0] = (char)toupper((unsigned char)emu[0]);
          std::string src = emain->path, dev = edev ? edev->path : "";
          link_row(("Import save from " + emu).c_str(), emu + "'s save of this game, last changed " + when(emain->mtime) + (have ? ". Yours is backed up first" : ""), w, [tid, src, dev, emu] {
              confirm("Import " + emu + "'s save?", "This game's save here is replaced by " + emu + "'s (yours is backed up first, and can be restored below).", "Import", [tid, src, dev] {
                  std::string m; bool ok = save_import(tid, src, dev, m); message(ok ? "Save imported" : "Not imported", m); s_dirty++; }); });
          std::string dst = emain->path;
          if (have) link_row(("Export save to " + emu).c_str(), "Puts this save in " + emu + " (" + emu + "'s is kept beside it as a backup)", w, [tid, dst, emu] {
              confirm("Export to " + emu + "?", "Close " + emu + " first. Its save of this game is replaced by this one; the old one is kept beside it.", "Export", [tid, dst] {
                  std::string m; bool ok = save_export(tid, dst, m); message(ok ? "Save exported" : "Not exported", m); s_dirty++; }); });
      } else detail_row("Import save from Eden", "No Eden save of this game found (Eden, yuzu, citron, sudachi, suyu, torzu). Play it once in Eden, or pick a .zip or folder below", w);
      link_row("Import save from a .zip or folder", "An Eden save folder (right-click the game › Open Save Data Location), or a .zip exported here", w, [tid] {
          browse("Choose a save .zip or folder", home(), false, {".zip", "/"}, [tid](const std::string &p) {
              confirm("Import this save?", p + "\n\nThis game's save here is replaced (yours is backed up first).", "Import", [tid, p] {
                  std::string m; bool ok = save_import(tid, p, "", m); message(ok ? "Save imported" : "Not imported", m); s_dirty++; }); }); });
      if (have) link_row("Export save as a .zip", "To your Downloads folder. Unzip it into Eden's save folder of this game to use it there", w, [tid, name] {
          char b[32]; time_t t = time(nullptr); strftime(b, sizeof b, "%Y%m%d-%H%M%S", localtime(&t));
          std::string out = home() + "/Downloads/save-" + tid + "-" + b + ".zip";
          std::string m; bool ok = save_export(tid, out, m); message(ok ? "Save exported" : "Not exported", m); });
      for (size_t i = 0; i < s_bk.size() && i < 5; i++) {
          std::string dir = s_bk[i].first, nm = s_bk[i].second;
          link_row(("Restore backup " + std::to_string(i + 1)).c_str(), nm, w, [tid, dir, nm] {
              confirm("Restore this backup?", nm + "\n\nThe save you have now is backed up first.", "Restore", [tid, dir] {
                  std::string m; bool ok = save_import(tid, dir, "", m); message(ok ? "Backup restored" : "Not restored", m); s_dirty++; }); });
      }
    }
    // the game's version: which update the next build uses
    { auto vs = versions_available(g);
      if (!g.is_nup && vs.size() > 1) {
          section("Game version");
          std::vector<std::pair<std::string, std::string>> opts = {{"", "Automatic"}};
          for (auto v : vs) { bool sup = false; if (g.cat) for (auto &b : g.cat->builds) if (b.second == v) sup = true;
                              opts.push_back({std::to_string(v), version_label(g, v) + (sup ? "" : " (untested)")}); }
          std::string cur = gv("version_pick", "");
          std::string d = "Next build: " + version_label(g, g.version) + (g.version_supported ? "" : ". Peanuts Native has no profile row for it, so it may not start");
          if (choice_row("Update to build with", d.c_str(), opts, cur, w)) { C.set(key("version_pick"), cur); LIB.rescan(); }
      } }
    // mods: romfs (files) at every start, code (exefs) at the next build
    { section("Mods");
      std::string tid = g.tid;
      for (auto &m : mods_of(g.tid)) {
          std::string d = std::string(m.romfs ? "game files" : "") + (m.code ? std::string(m.romfs ? " + " : "") + "code (applied when the game is built)" : "") +
                          (m.cheats && !m.romfs && !m.code ? "cheats only (not used yet)" : "");
          if (toggle_row(m.name.c_str(), d.c_str(), m.enabled, w)) { mod_enable(tid, m.name, !m.enabled); if (m.code) LIB.refresh_builds(); }
          std::string nm = m.name;
          link_row(("Remove " + m.name).c_str(), "Deletes this mod from Peanuts Native's mods folder", w, [tid, nm] {
              confirm("Remove " + nm + "?", "The mod's files are deleted from Peanuts Native's mods folder. Your original download is not touched.", "Remove", [tid, nm] {
                  mod_remove(tid, nm); LIB.refresh_builds(); }); });
      }
      std::string gnup = !g.nup.empty() ? g.nup : g.is_nup ? g.base : std::string();
      link_row("Add a mod", "A mod folder or .zip (romfs / exefs / atmosphere/contents/" + g.tid + "/...). CTGP Deluxe: add the download as it is", w, [tid, gnup] {
          browse("Choose a mod folder or .zip", home() + "/Downloads", false, {".zip", "/"}, [tid, gnup](const std::string &p) {
              std::string why, note; std::string got = mod_import(tid, p, why, gnup, &note);
              if (got.empty()) message("Not added", why);
              else { bool code = false; for (auto &m : mods_of(tid)) if (m.name == got) code = m.code;
                     message("Mod added", got + (code ? " changes the game's code, so the game needs to be built again (the game's page offers it)." : " is used from the next time you play.") + (note.empty() ? "" : "\n" + note));
                     LIB.refresh_builds(); } }); }); }
    section("Advanced: extra environment (one KEY=value per line, the host's DM_* switches)");
    static char buf[4096]; static std::string loaded_for;
    if (loaded_for != g.tid) { snprintf(buf, sizeof buf, "%s", C.get(key("env")).c_str()); loaded_for = g.tid; }
    ImGui::PushFont(F_REG, px(22));
    if (ImGui::InputTextMultiline("##env", buf, sizeof buf, ImVec2(w, px(200)))) C.set(key("env"), buf);
    ImGui::PopFont();
    if (big_button("Reset this game's settings", px(520))) {
        for (auto it = C.kv.begin(); it != C.kv.end();) { if (it->first.rfind(g.tid + ".", 0) == 0) it = C.kv.erase(it); else ++it; }
        C.save(); loaded_for.clear();
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (back_pressed() && !ImGui::GetIO().WantTextInput) back();
    hints({{"A", "Change"}, {"B", "Back"}});
}

// ---------- the message box ----------
static void draw_message() {
    if (!g_message_open) return;
    ImGui::OpenPopup("msg");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(160), px(1100));
    ImGui::SetNextWindowSize(ImVec2(w, 0)); ImGui::SetNextWindowPos(ImVec2(ds.x / 2, ds.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("msg", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PushFont(F_DISP, px(36)); ImGui::TextWrapped("%s", g_message_title.c_str()); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushFont(F_REG, px(23)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
        ImGui::BeginChild("msgtext", ImVec2(0, std::min(px(520), text_size(F_REG, 23, g_message.c_str(), w - px(60)).y + px(20))), 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNavFocus);
        ImGui::TextWrapped("%s", g_message.c_str()); ImGui::EndChild();
        ImGui::PopStyleColor(); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(10)));
        if (g_confirm) {
            if (big_button(g_confirm_label.c_str(), px(460), true)) { auto f = g_confirm; g_confirm = nullptr; g_message_open = false; ImGui::CloseCurrentPopup(); f(); }
            ImGui::SameLine();
            if (big_button("Cancel", px(220)) || (!ImGui::IsWindowAppearing() && back_pressed())) { g_confirm = nullptr; g_message_open = false; ImGui::CloseCurrentPopup(); }
        } else if (big_button("OK", px(220), true) || back_pressed()) { g_message_open = false; ImGui::CloseCurrentPopup(); }
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
        ImGui::EndPopup();
    }
}

// ---------- --launch <title id>: straight into a built game, no launcher window (what Steam shortcuts run) ----------
static volatile pid_t g_direct_pid = -1;
static void direct_forward(int sig) { if (g_direct_pid > 0) kill(-g_direct_pid, sig == SIGINT ? SIGTERM : sig); }
static int launch_direct(std::string tid) {
    for (auto &c : tid) c = (char)toupper((unsigned char)c);
    auto box = [](const std::string &title, const std::string &text) { fprintf(stderr, "%s: %s\n", title.c_str(), text.c_str()); SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr); };
    Game g; g.tid = tid; g.cat = CAT.find(tid); g.name = g.cat ? g.cat->name : tid;
    refresh_build(g);
    if (!g.built_version.empty()) g.version = (uint32_t)strtoul(g.built_version.c_str(), nullptr, 10);
    // Playing an installed pack only needs read access to the bundled tools.
    // A Steam shortcut may be the first launch since an update.
    P.engine = P.engine_src;
    if (!is_file(P.engine + "/pnl_tool.py")) { box("Peanuts Native", "Launch helper missing from the AppImage."); return 1; }
    if (g.pack_dir.empty()) { box("Peanuts Native", "Game " + tid + " is not built. Open Peanuts Native and build it first."); return 1; }
    std::string log, err;
    pid_t pid = play_start(g, log, err);
    if (pid < 0) { box("The game could not start", err); return 1; }
    g_direct_pid = pid;
    struct sigaction sa = {}; sa.sa_handler = direct_forward; sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr); sigaction(SIGINT, &sa, nullptr); sigaction(SIGHUP, &sa, nullptr);
    int rc = 0; double t0 = (double)SDL_GetTicks() / 1000;
    while (!play_poll(pid, rc)) usleep(100000);
    if (rc != 0 && rc != 143 && rc != 130 && rc != 128 + SIGTERM) {
        std::string tail = read_file(log, 8 << 20); auto lines = split(tail, '\n'); std::string last;
        for (size_t i = lines.size() > 12 ? lines.size() - 12 : 0; i < lines.size(); i++) last += lines[i] + "\n";
        box((double)SDL_GetTicks() / 1000 - t0 < 15 ? "The game did not start" : "The game stopped", "Exit code " + std::to_string(rc) + ". The end of its log:\n\n" + last + "\nFull log: " + log);
    }
    return rc;
}

// ---------- main ----------
int main(int argc, char **argv) {
    P.init(); C.load(); CAT.load(P.share + "/catalog.tsv");
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--launch")) return launch_direct(argv[i + 1]);
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--check-update")) {   // from a terminal: what the newest release is
        UpdateInfo u; std::string why;
        if (!update_check(u, why)) { printf("could not check: %s\n", why.c_str()); return 1; }
        printf("newest: %s (you have %s)%s\n%s\nsha256: %s\nsize: %llu\n", u.version.c_str(), P.version.c_str(), version_newer(u.version, P.version) ? ": an update" : "", u.url.c_str(), u.sha_url.c_str(), (unsigned long long)u.size);
        return 0;
    }
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--add-to-steam")) {   // from a terminal: peanuts-native --add-to-steam <title id> (Steam closed)
        std::string tid = argv[i + 1]; for (auto &c : tid) c = (char)toupper((unsigned char)c);
        Game g; g.tid = tid; g.cat = CAT.find(tid); g.name = g.cat ? g.cat->name : tid; refresh_build(g);
        if (const char *n = getenv("PNL_STEAM_NAME")) g.name = n;
        std::string msg; bool ok = steam_add(g, msg); printf("%s\n", msg.c_str()); return ok ? 0 : 1;
    }
    bool windowed = C.on("launcher_windowed", false);
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--windowed")) windowed = true; if (!strcmp(argv[i], "--fullscreen")) windowed = false; }
    SDL_SetHint(SDL_HINT_APP_NAME, "Peanuts Native");
    SDL_SetHint(SDL_HINT_APP_ID, "io.github.peanuts_native.linux");
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_SCALE_TO_DISPLAY, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    int nd = 0; SDL_DisplayID *ds = SDL_GetDisplays(&nd); SDL_Rect db = {0, 0, 1920, 1080}; if (ds && nd) SDL_GetDisplayBounds(ds[0], &db); SDL_free(ds);
    W = SDL_CreateWindow("Peanuts Native", windowed ? 1600 : db.w, windowed ? 900 : db.h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (windowed ? 0 : SDL_WINDOW_FULLSCREEN));
    if (!W) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    R = SDL_CreateRenderer(W, nullptr);
    if (!R) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 1; }
    SDL_SetRenderVSync(R, 1);
    if (std::string icon = P.share + "/peanuts-native.png"; is_file(icon)) { int w, h, n; unsigned char *p = stbi_load(icon.c_str(), &w, &h, &n, 4); if (p) { SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, p, w * 4); SDL_SetWindowIcon(W, s); SDL_DestroySurface(s); stbi_image_free(p); } }
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO(); io.IniFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavCursorVisibleAuto = true;
    std::string fd = P.share + "/fonts/";
    F_REG = io.Fonts->AddFontFromFileTTF((fd + "Inter-Regular.ttf").c_str(), 26.f);
    F_SEMI = io.Fonts->AddFontFromFileTTF((fd + "Inter-SemiBold.ttf").c_str(), 26.f);
    F_DISP = io.Fonts->AddFontFromFileTTF((fd + "InterDisplay-Bold.ttf").c_str(), 40.f);
    if (!F_REG) F_REG = io.Fonts->AddFontDefault(); if (!F_SEMI) F_SEMI = F_REG; if (!F_DISP) F_DISP = F_SEMI;
    ImGui_ImplSDL3_InitForSDLRenderer(W, R); ImGui_ImplSDLRenderer3_Init(R);
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_AutoAll, nullptr, 0);
    int last_h = 0;
    if (!engine_ok()) go(Screen::Prepare);
    else if (!keys_ok() || !is_dir(C.get("games_dir"))) go(Screen::Setup);
    else { go(Screen::Library); LIB.rescan(); }
    if (P.version.find("-handheld") == std::string::npos && C.get("update_check", "1") == "1" && !getenv("PNL_DEMO")) update_check_async();
    std::string why; if (!tools_ok(&why) && !getenv("PNL_DEMO")) message("Peanuts Native is incomplete", why + "\n\nDownload the AppImage again.");
    // ---- screenshot hooks for the build machine's checks: PNL_SHOT=<file.bmp> after PNL_SHOT_FRAMES frames; PNL_DEMO=1 fills the library with sample games ----
    const char *shot = getenv("PNL_SHOT"); int shot_frames = getenv("PNL_SHOT_FRAMES") ? atoi(getenv("PNL_SHOT_FRAMES")) : 30, frame = 0;
    if (getenv("PNL_DEMO")) {
        std::lock_guard<std::mutex> l(LIB.mu); LIB.games.clear(); int i = 0;
        for (auto &kv : CAT.by_tid) {
            Game g; g.tid = kv.first; g.name = kv.second.name; g.cat = &kv.second; g.base = "/games/" + g.name + ".nsp";
            g.version = kv.second.builds.empty() ? 0 : kv.second.builds.back().second; g.version_supported = true;
            g.state = i % 5 == 0 ? GameState::Ready : i % 7 == 3 ? GameState::NeedsRebuild : GameState::NeedsBuild;
            if (const char *icons = getenv("PNL_DEMO_ICONS")) {
                g.icon_path = std::string(icons) + "/" + g.tid + ".png";
                if (!is_file(g.icon_path)) g.icon_path = std::string(icons) + "/" + std::to_string(i % 6) + ".png";
            }
            LIB.games.push_back(g); if (++i >= 14) break;
        }
        Game u; u.tid = "0100ABCD12340000"; u.name = "A Game Without a Profile"; u.base = "/games/x.nsp"; LIB.games.push_back(u);
        g_stack.clear(); go(Screen::Library);
        const char *sc = getenv("PNL_DEMO_SCREEN");
        if (sc && !strcmp(sc, "game")) { g_sel_tid = LIB.games[1].tid; go(Screen::Game); }
        if (sc && !strcmp(sc, "ready")) { g_sel_tid = LIB.games[0].tid; go(Screen::Game); }
        if (sc && !strcmp(sc, "settings")) go(Screen::Settings);
        if (sc && !strcmp(sc, "gsettings")) { g_sel_tid = LIB.games[0].tid; go(Screen::GameSettings); }
        if (sc && !strcmp(sc, "setup")) { g_stack.clear(); go(Screen::Setup); }
        if (sc && !strcmp(sc, "miis")) go(Screen::Miis);
        if (sc && !strcmp(sc, "miiedit")) { g_miis = mii_load(); g_miis_loaded = true; if (g_miis.empty()) { g_miis.push_back(mii_default(0, "Christian")); g_miis.push_back(mii_random("Rex")); } g_mii_at = 0;
                                            mii_edit_open(0, g_miis[0]);
                                            if (const char *ts = getenv("PNL_DEMO_SECTION")) for (int i = 0; i < (int)mii_tabs().size(); i++) if (!strcmp(mii_tabs()[i].name, ts)) ed_set_tab(i); }
        if (sc && !strcmp(sc, "amiibo")) { g_amiibo_tid = "01006B601380E000"; for (auto &gg : LIB.games) if (gg.tid == "01006B601380E000") g_amiibo_tid = gg.tid; LIB.games[0].tid = g_amiibo_tid; go(Screen::Amiibo); }
        if (sc && !strcmp(sc, "amiiboadd")) { g_amiibo_tid = LIB.games[0].tid = "01006B601380E000"; go(Screen::AmiiboAdd); }
        if (sc && !strcmp(sc, "browser")) browse("Choose your games folder", "/usr", true, {}, [](const std::string &) {});
        if (sc && !strcmp(sc, "build")) {
            g_job = std::make_shared<Job>(); g_job->title = "Building " + LIB.games[2].name; g_job->running = true; g_job_tid = LIB.games[2].tid;
            g_job->started = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - 754; g_job->set_phase("Translating shaders (the longest step)"); g_job->progress = 0.62f;
            for (auto *l : {"+ nximport_cli --keys prod.keys nup ...", "import: 6.2 GiB in 41.3s", "pack_android.py: rewriting main (12.4 MiB)", "shaders: 41,228 of 66,410 translated", "[RED] example: one shader was skipped"}) g_job->add_line(l);
            go(Screen::Build);
        }
    }
    bool quit = false;
    while (!quit) {
        SDL_Event e;
        bool playing = g_play_pid > 0;
        if (playing) {   // the game has the screen: wait for it quietly
            int rc;
            if (play_poll(g_play_pid, rc)) {
                double secs = ImGui::GetTime() - g_play_start; g_play_pid = -1;
                SDL_ShowWindow(W); SDL_RaiseWindow(W); g_focus_first = true;
                if (cur() == Screen::Benchmark) restore_id = return_to[Screen::Benchmark];
                if (rc != 0 && rc != 143 && !(rc == 130)) {
                    std::string tail = read_file(g_play_log, 8 << 20); auto lines = split(tail, '\n'); std::string last;
                    for (size_t i = lines.size() > 14 ? lines.size() - 14 : 0; i < lines.size(); i++) last += lines[i] + "\n";
                    message(secs < 15 ? "The game did not start" : "The game stopped", "Exit code " + std::to_string(rc) + ". The end of its log:\n\n" + last + "\nFull log: " + g_play_log);
                }
            }
            while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_QUIT) quit = true;
            if (g_play_pid > 0) { SDL_Delay(100); continue; }
        }
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) quit = true;
            if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(W)) quit = true;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_F11) SDL_SetWindowFullscreen(W, !(SDL_GetWindowFlags(W) & SDL_WINDOW_FULLSCREEN));
        }
        if (SDL_GetWindowFlags(W) & SDL_WINDOW_MINIMIZED) { SDL_Delay(50); continue; }
        int ww, wh; SDL_GetRenderOutputSize(R, &ww, &wh);
        if (wh != last_h && wh > 0) {
            last_h = wh; S = std::max(0.6f, wh / 1080.f);
            int lw, lh; SDL_GetWindowSize(W, &lw, &lh); float dens = lh > 0 ? (float)wh / (float)lh : 1.f; (void)dens;
            apply_style();
        }
        ImGui_ImplSDLRenderer3_NewFrame(); ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PushFont(F_REG, px(26));
        static Screen last = Screen::Prepare;
        static size_t depth = 0;
        if (cur() != last) {
            last = cur();
            g_focus_first = true;
            restore_id = g_stack.size() < depth ? return_to[cur()] : 0;
            depth = g_stack.size();
        }
        switch (cur()) {
        case Screen::Prepare: screen_prepare(); break;
        case Screen::Setup: screen_setup(); break;
        case Screen::Library: screen_library(); break;
        case Screen::Game: screen_game(); break;
        case Screen::Benchmark: screen_benchmark(); break;
        case Screen::Build: screen_build(); break;
        case Screen::Settings: screen_settings(); break;
        case Screen::GameSettings: screen_game_settings(); break;
        case Screen::Browser: screen_browser(); break;
        case Screen::Log: screen_log(); break;
        case Screen::Miis: screen_miis(); break;
        case Screen::MiiEdit: screen_mii_edit(); break;
        case Screen::Amiibo: screen_amiibo(); break;
        case Screen::AmiiboAdd: screen_amiibo_add(); break;
        }
        // A removed item falls back to the page default on the next frame.
        restore_id = 0;
        drawing_message = true;
        draw_message();
        drawing_message = false;
        // ImGui also binds Y to activation and X to window switching. Reserve
        // launcher shortcuts for the next frame before ImGui processes them.
        ImGuiID owner = ImGui::GetID("launcher shortcuts");
        if (cur() == Screen::Library || cur() == Screen::Browser || cur() == Screen::MiiEdit)
            ImGui::SetKeyOwner(ImGuiKey_GamepadFaceUp, owner);
        ImGui::SetKeyOwner(ImGuiKey_GamepadFaceLeft, owner);
        if (!io.WantTextInput) ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, owner);
        ImGui::PopFont();
        ImGui::End();
        ImGui::Render();
        SDL_SetRenderScale(R, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColor(R, 12, 18, 30, 255); SDL_RenderClear(R);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), R);
        if (shot && ++frame == shot_frames) {
            SDL_Surface *sf = SDL_RenderReadPixels(R, nullptr);
            if (sf) { SDL_SaveBMP(sf, shot); SDL_DestroySurface(sf); }
            quit = true;
        }
        SDL_RenderPresent(R);
    }
    if (g_job && g_job->running) g_job->cancel();
    ImGui_ImplSDLRenderer3_Shutdown(); ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext();
    SDL_DestroyRenderer(R); SDL_DestroyWindow(W); SDL_Quit();
    return 0;
}
