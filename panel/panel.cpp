#include "panel.h"

#include "autostart.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fstream>

#include <unistd.h>

#include "core.h"

namespace {

// Steam Frame palette, the same as FrameFX: near-black surfaces, Steam blue accent.
const ImU32 kBg = IM_COL32(11, 12, 15, 255);
const ImU32 kSide = IM_COL32(5, 6, 8, 255);
const ImU32 kCard = IM_COL32(23, 25, 30, 255);
const ImU32 kCardHover = IM_COL32(33, 36, 43, 255);
const ImU32 kButton = IM_COL32(40, 44, 52, 255);
const ImU32 kButtonHover = IM_COL32(54, 59, 70, 255);
const ImU32 kTrack = IM_COL32(44, 48, 56, 255);
const ImU32 kAccent = IM_COL32(26, 159, 255, 255);
const ImU32 kAccentHover = IM_COL32(64, 176, 255, 255);
const ImU32 kDanger = IM_COL32(200, 60, 55, 255);
const ImU32 kDangerHover = IM_COL32(220, 80, 75, 255);
const ImU32 kText = IM_COL32(222, 224, 226, 255);
const ImU32 kDim = IM_COL32(128, 135, 145, 255);
const ImU32 kLine = IM_COL32(255, 255, 255, 12);
const ImU32 kGreen = IM_COL32(89, 191, 64, 255);
const ImU32 kWarn = IM_COL32(229, 161, 75, 255);

const char* const kPages[] = {"Home", "Developers", "About"};

struct Choice {
  int minutes;  // 0 = never
  const char* title;
  const char* desc;
};
const Choice kChoices[] = {
    {1, "1 min", "A quick pause"},          {5, "5 min", "Short break"},
    {10, "10 min", "Away for a moment"},    {15, "15 min", "Grab a drink"},
    {30, "30 min", "Longer break"},         {60, "1 hour", "Resting, ready to go"},
    {120, "2 hours", "Streams and recording"}, {0, "Never", "Screens always stay on"},
};

ImVec2 text_size(ImFont* f, const char* s, float wrap = 0.0f) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, wrap, s); }

void draw_text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s, float wrap = 0.0f) {
  dl->AddText(f, f->FontSize, p, c, s, nullptr, wrap);
}

void advance_to(float x, float y) {
  ImGui::SetCursorScreenPos(ImVec2(x, y));
  ImGui::Dummy(ImVec2(1.0f, 0.0f));
}

ImU32 fade(ImU32 c, float a) {
  const unsigned alpha = unsigned(float((c >> IM_COL32_A_SHIFT) & 0xFF) * a);
  return (c & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
}

std::string short_sha(const std::string& s) { return s.size() > 7 ? s.substr(0, 7) : s; }

std::string timeout_text(int m) {
  if (m <= 0) return "never";
  char buf[48];
  if (m < 60)
    std::snprintf(buf, sizeof(buf), "%d min", m);
  else if (m % 60 == 0)
    std::snprintf(buf, sizeof(buf), "%d h", m / 60);
  else
    std::snprintf(buf, sizeof(buf), "%d h %d min", m / 60, m % 60);
  return buf;
}

}  // namespace

int Panel::page_count() { return int(sizeof(kPages) / sizeof(kPages[0])); }

Panel::Panel(ApiClient* api, const UiFonts& fonts, std::string exe_dir)
    : api_(api), fonts_(fonts), exe_dir_(std::move(exe_dir)) {
  st_ = api_->status();
  seen_gen_ = api_->generation();
  enabled_ = st_.enabled;
  timeout_min_ = st_.timeout_min;
  autostart_ = st_.autostart;
  // The page that was open last time.
  std::ifstream f(fa::config_dir() + "/ui.json");
  const nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
  if (j.is_object() && j.contains("page") && j["page"].is_number_integer())
    page_ = std::clamp(j["page"].get<int>(), 0, page_count() - 1);
  saved_page_ = page_;
}

void Panel::save_ui() {
  if (page_ == saved_page_) return;
  saved_page_ = page_;
  fa::make_dirs(fa::config_dir());
  std::ofstream(fa::config_dir() + "/ui.json") << nlohmann::json{{"page", page_}}.dump() << std::endl;
}

// ---------------------------------------------------------------- actions --

void Panel::set_enabled(bool on) {
  enabled_ = on;
  local_until_s_ = now_s_ + 6.0;
  api_->run({on ? "enable" : "disable"});
  toast(on ? "On: SteamVR sees the headset worn" : "Off: screens turn off as usual");
}

void Panel::set_timeout(int minutes) {
  if (minutes == timeout_min_ && minutes == st_.timeout_min) return;
  timeout_min_ = minutes;
  local_until_s_ = now_s_ + 6.0;
  api_->run({"set", "timeout", minutes > 0 ? std::to_string(minutes) : "never"});
  toast(minutes > 0 ? "Screens turn off " + timeout_text(minutes) + " after you take it off"
                    : "Screens never turn off");
}

void Panel::set_autostart(bool on) {
  // A second tap right after the first (VR pointer bounce, or tapping again
  // before the switch moved) would undo the change.
  if (now_s_ < autostart_tap_until_s_) return;
  autostart_tap_until_s_ = now_s_ + 1.0;
  autostart_ = on;
  local_until_s_ = now_s_ + 6.0;
  api_->run({"autostart", on ? "on" : "off"});
  toast(on ? "Opens with the headset, with your settings" : "Opens only when you start it");
}

// The updater closes this window, installs and opens it again.
void Panel::start_update() {
  std::remove(update_progress_file().c_str());
  const std::string cmd = "setsid '" + exe_dir_ + "/frameawake' update --install >/dev/null 2>&1 < /dev/null &";
  updating_ = std::system(cmd.c_str()) == 0;
  toast(updating_ ? "Updating... FrameAwake will reopen" : "Could not start the update", 10.0);
}

// The updater's progress (update.sh writes it): "downloading PERCENT", "installing", "done", "failed MESSAGE".
std::string Panel::update_progress_file() const { return autostart::runtime_dir("frameawake") + "/update.progress"; }

void Panel::draw_update_progress() {
  const std::string& p = update_progress_;
  float frac = 0.0f;
  std::string label = "Starting the update...";
  if (p.rfind("downloading ", 0) == 0) {
    const int pc = std::clamp(std::atoi(p.c_str() + 12), 0, 100);
    frac = pc / 100.0f;
    label = "Downloading the update... " + std::to_string(pc) + "%";
  } else if (p == "installing" || p == "done") {
    frac = 1.0f;
    label = "Installing... this window closes and opens again by itself";
  }
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 a = ImGui::GetCursorScreenPos();
  const float w = std::min(ImGui::GetContentRegionAvail().x, 720.0f), bh = 14.0f;
  dl->AddRectFilled(a, ImVec2(a.x + w, a.y + bh), kTrack, bh * 0.5f);
  if (frac > 0.0f) dl->AddRectFilled(a, ImVec2(a.x + std::max(bh, w * frac), a.y + bh), kAccent, bh * 0.5f);
  advance_to(a.x, a.y + bh + 18);
  note(label.c_str(), 0);
}

void Panel::toast(const std::string& text, double seconds) {
  toast_ = text;
  toast_until_s_ = now_s_ + seconds;
}

std::string Panel::status_line(int* level) const {
  if (!st_.valid) {
    *level = 2;
    return st_.error.empty() ? "Connecting..." : st_.error;
  }
  if (!enabled_) {
    *level = 0;
    return "Off";
  }
  if (!preview_ && st_.needs_restart && !api_->busy()) {
    *level = 2;
    return "Restart SteamVR to finish turning on";
  }
  if (!preview_ && !st_.active && !api_->busy()) {  // window closed and no autostart: nothing applied
    *level = 2;
    return "Applying...";
  }
  if ((!st_.in_sync && !preview_) || api_->busy()) {
    *level = 2;
    return "Applying...";
  }
  *level = 1;
  if (timeout_min_ > 0 && !preview_ && st_.active && !st_.headset_on) {
    if (!st_.worn_for_steamvr) return "On · headset off, screens off";
    const int left = std::max(0, timeout_min_ * 60 - int(st_.off_for_s));
    char buf[64];
    std::snprintf(buf, sizeof(buf), "On · headset off, screens off in %d:%02d", left / 60, left % 60);
    return buf;
  }
  return timeout_min_ > 0 ? "On · screens off after " + timeout_text(timeout_min_) : "On · screens stay on";
}

// --------------------------------------------------------------- widgets --

void Panel::toggle_switch(ImVec2 right_centre, bool on) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float w = 76, h = 40;
  const ImVec2 a(right_centre.x - w, right_centre.y - h * 0.5f);
  dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), on ? kAccent : kTrack, h * 0.5f);
  const float kx = on ? a.x + w - h * 0.5f : a.x + h * 0.5f;
  dl->AddCircleFilled(ImVec2(kx, right_centre.y), h * 0.5f - 5, on ? IM_COL32_WHITE : kText, 32);
}

bool Panel::nav_item(const char* label, bool selected, float width) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = 68.0f;
  const bool clicked = interact(ImGui::InvisibleButton("##nav", ImVec2(width, h)));
  if (selected || ImGui::IsItemHovered())
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), selected ? kCard : IM_COL32(255, 255, 255, 6), 6);
  if (selected) dl->AddRectFilled(ImVec2(p.x, p.y + 14), ImVec2(p.x + 5, p.y + h - 14), kAccent, 3);
  ImFont* f = selected ? fonts_.bold : fonts_.regular;
  draw_text(dl, f, ImVec2(p.x + 26, p.y + (h - f->FontSize) * 0.5f), selected ? IM_COL32_WHITE : kText, label);
  advance_to(p.x, p.y + h + 4);
  ImGui::PopID();
  return clicked;
}

bool Panel::button(const char* label, bool primary, float width, bool danger) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const ImVec2 ts = text_size(fonts_.bold, label);
  const float w = width > 0 ? width : ts.x + 64, h = 60.0f;
  const bool clicked = interact(ImGui::InvisibleButton("##btn", ImVec2(w, h)));
  const bool hover = ImGui::IsItemHovered();
  const ImU32 bg = danger ? (hover ? kDangerHover : kDanger)
                   : primary ? (hover ? kAccentHover : kAccent)
                             : (hover ? kButtonHover : kButton);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, 6);
  draw_text(dl, fonts_.bold, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), IM_COL32_WHITE, label);
  ImGui::PopID();
  return clicked;
}

bool Panel::switch_row(const char* label, const char* desc, bool on) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x, h = 104.0f;
  const bool clicked = interact(ImGui::InvisibleButton("##switch", ImVec2(w, h)));
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::IsItemHovered() ? kCardHover : kCard, 8);
  draw_text(dl, fonts_.bold, ImVec2(p.x + 24, p.y + 18), kText, label);
  draw_text(dl, fonts_.small, ImVec2(p.x + 24, p.y + 26 + fonts_.bold->FontSize), kDim, desc, w - 160);
  toggle_switch(ImVec2(p.x + w - 24, p.y + h * 0.5f), on);
  advance_to(p.x, p.y + h + 4);
  ImGui::PopID();
  return clicked;
}

bool Panel::option_card(const char* title, const char* desc, bool selected, bool dim, float width, float height) {
  ImGui::PushID(title);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool clicked = interact(ImGui::InvisibleButton("##card", ImVec2(width, height)));
  const float a = dim ? 0.5f : 1.0f;
  dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::IsItemHovered() ? kCardHover : kCard, 8);
  if (selected) dl->AddRect(p, ImVec2(p.x + width, p.y + height), fade(kAccent, a), 8, 0, 3.0f);
  draw_text(dl, fonts_.bold, ImVec2(p.x + 22, p.y + 18), fade(selected ? IM_COL32_WHITE : kText, a), title);
  draw_text(dl, fonts_.small, ImVec2(p.x + 22, p.y + 26 + fonts_.bold->FontSize), fade(kDim, a), desc, width - 44);
  ImGui::PopID();
  return clicked;
}

void Panel::page_title(const char* title, const char* subtitle) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  draw_text(dl, fonts_.title, p, IM_COL32_WHITE, title);
  float y = p.y + fonts_.title->FontSize + 8;
  if (subtitle) {
    const float wrap = ImGui::GetContentRegionAvail().x;
    draw_text(dl, fonts_.small, ImVec2(p.x, y), kDim, subtitle, wrap);
    y += text_size(fonts_.small, subtitle, wrap).y + 4;
  }
  advance_to(p.x, y + 16);
}

void Panel::section(const char* title) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  draw_text(ImGui::GetWindowDrawList(), fonts_.bold, ImVec2(p.x, p.y + 34), kDim, title);
  advance_to(p.x, p.y + 34 + fonts_.bold->FontSize + 14);
}

void Panel::note(const char* text, ImU32 colour) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float wrap = ImGui::GetContentRegionAvail().x;
  draw_text(ImGui::GetWindowDrawList(), fonts_.small, p, colour ? colour : kDim, text, wrap);
  advance_to(p.x, p.y + text_size(fonts_.small, text, wrap).y + 20);
}

void Panel::command_row(const char* cmd, const char* desc) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float h = 16.0f + fonts_.bold->FontSize + 6.0f + fonts_.small->FontSize + 18.0f;
  draw_text(dl, fonts_.bold, ImVec2(p.x, p.y + 16), kAccent, cmd);
  draw_text(dl, fonts_.small, ImVec2(p.x, p.y + 22 + fonts_.bold->FontSize), kDim, desc, w);
  dl->AddLine(ImVec2(p.x, p.y + h - 0.5f), ImVec2(p.x + w, p.y + h - 0.5f), kLine, 1.0f);
  advance_to(p.x, p.y + h);
}

void Panel::code_block(const std::string& text) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const ImVec2 ts = text_size(fonts_.small, text.c_str(), w - 48);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + ts.y + 44), kCard, 8);
  draw_text(dl, fonts_.small, ImVec2(p.x + 24, p.y + 22), kText, text.c_str(), w - 48);
  advance_to(p.x, p.y + ts.y + 44 + 20);
}

void Panel::about_card(const char* name, const std::string& version_line) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float h = 28 + fonts_.bold->FontSize + 8 + 2 * (fonts_.small->FontSize + 6) + 22;
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), kCard, 8);
  float y = p.y + 28;
  draw_text(dl, fonts_.bold, ImVec2(p.x + 28, y), IM_COL32_WHITE, name);
  y += fonts_.bold->FontSize + 8;
  draw_text(dl, fonts_.small, ImVec2(p.x + 28, y), kDim, version_line.c_str());
  y += fonts_.small->FontSize + 6;
  draw_text(dl, fonts_.small, ImVec2(p.x + 28, y), kDim, "Developer: HresTonoseZ");
  advance_to(p.x, p.y + h + 4);
}

// Steam-style scrolling: press on empty space and drag up or down; a flick
// keeps coasting. Call inside the scrolling child, after its items.
void Panel::drag_scroll() {
  ImGuiIO& io = ImGui::GetIO();
  const float dt = std::max(io.DeltaTime, 1e-3f);
  if (ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered()) {
    dragging_ = true;
    scroll_vel_ = 0;
  }
  if (dragging_) {
    if (ImGui::IsMouseDown(0)) {
      const float dy = io.MouseDelta.y;
      ImGui::SetScrollY(ImGui::GetScrollY() - dy);
      scroll_vel_ = 0.6f * scroll_vel_ + 0.4f * (-dy / dt);
    } else {
      dragging_ = false;
    }
  } else if (std::fabs(scroll_vel_) > 30.0f) {
    const float y = ImGui::GetScrollY() + scroll_vel_ * dt;
    ImGui::SetScrollY(y);
    scroll_vel_ *= std::exp(-dt * 5.0f);
    if (y <= 0.0f || y >= ImGui::GetScrollMaxY()) scroll_vel_ = 0;
  } else {
    scroll_vel_ = 0;
  }
}

// ----------------------------------------------------------------- pages --

void Panel::draw_sidebar(float width, float height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 o = ImGui::GetCursorScreenPos();
  dl->AddRectFilled(o, ImVec2(o.x + width, o.y + height), kSide);

  const float pad = 28.0f, inner = width - 2 * pad;
  draw_text(dl, fonts_.title, ImVec2(o.x + pad, o.y + 36), IM_COL32_WHITE, "FrameAwake");

  int level = 0;
  const std::string status = status_line(&level);
  float y = o.y + 44 + fonts_.title->FontSize;
  const ImU32 dot = level == 1 ? kGreen : level == 2 ? kWarn : kDim;
  dl->AddCircleFilled(ImVec2(o.x + pad + 8, y + fonts_.small->FontSize * 0.5f + 1), 7, dot, 16);
  draw_text(dl, fonts_.small, ImVec2(o.x + pad + 26, y), level == 2 ? kWarn : kText, status.c_str(), inner - 26);
  y += text_size(fonts_.small, status.c_str(), inner - 26).y + 6;
  const char* vr = !st_.valid ? "" : st_.steamvr ? "SteamVR running" : "SteamVR not running";
  draw_text(dl, fonts_.small, ImVec2(o.x + pad, y), kDim, vr, inner);

  advance_to(o.x + pad - 8, y + fonts_.small->FontSize + 30);
  for (int i = 0; i < page_count(); ++i)
    if (nav_item(kPages[i], page_ == i, inner + 16)) page_ = i;

  // Master switch pinned to the bottom of the sidebar.
  const float by = o.y + height - 120;
  dl->AddLine(ImVec2(o.x + pad, by), ImVec2(o.x + width - pad, by), kLine, 1.0f);
  ImGui::SetCursorScreenPos(ImVec2(o.x + pad, by + 12));
  if (interact(ImGui::InvisibleButton("##master", ImVec2(inner, 96)))) set_enabled(!enabled_);
  draw_text(dl, fonts_.bold, ImVec2(o.x + pad, by + 24), kText, "Always worn");
  draw_text(dl, fonts_.small, ImVec2(o.x + pad, by + 30 + fonts_.bold->FontSize), kDim, enabled_ ? "on" : "off");
  toggle_switch(ImVec2(o.x + width - pad, by + 60), enabled_);
  advance_to(o.x, o.y + height);
}

void Panel::page_home() {
  page_title("Home",
             "The headset stays awake when you take it off or when the presence sensor gets it wrong, "
             "also while streaming from a PC.");
  if (enabled_ && st_.needs_restart && !preview_) {
    note("SteamVR has to restart once before FrameAwake can keep the headset awake. The image goes dark for "
         "a few seconds and streaming to a PC reconnects.",
         kWarn);
    if (button("Restart SteamVR", true)) {
      api_->run({"restart-steamvr"});
      toast("Restarting SteamVR...", 6.0);
    }
    ImGui::Dummy(ImVec2(1, 24));
  }
  if (switch_row("Start with the headset",
                 "Opens this window with your settings every time the headset starts. Closing it turns it off.",
                 autostart_))
    set_autostart(!autostart_);

  section("Turn the screens off after");
  const float avail = ImGui::GetContentRegionAvail().x;
  const int cols = 4;
  const float gap = 20.0f, cw = (avail - gap * (cols - 1)) / cols, ch = 128.0f;
  const ImVec2 start = ImGui::GetCursorScreenPos();
  int i = 0, picked = -1;
  for (const Choice& c : kChoices) {
    ImGui::SetCursorScreenPos(ImVec2(start.x + (i % cols) * (cw + gap), start.y + (i / cols) * (ch + gap)));
    if (option_card(c.title, c.desc, timeout_min_ == c.minutes, !enabled_, cw, ch)) picked = c.minutes;
    ++i;
  }
  advance_to(start.x, start.y + ((i + cols - 1) / cols) * (ch + gap));
  if (picked >= 0) set_timeout(picked);

  ImGui::Dummy(ImVec2(1, 20));
  note("SteamVR, and a PC streaming from the headset, see the headset worn until it has been off for the time "
       "you choose; then the screens turn off as usual. FrameAwake works while this window is open; closing it "
       "turns it off. A headset taken off keeps its screens lit: never leave the lenses facing the sun.");
}

void Panel::page_developers() {
  page_title("Developers", "Control FrameAwake from your own apps and scripts. Every command prints one JSON object.");
  section("Commands");
  command_row("frameawake status", "Current state");
  command_row("frameawake enable · disable · toggle", "Turn FrameAwake on or off; nothing is uninstalled");
  command_row("frameawake set timeout 10", "Turn the screens off 10 minutes after taking the headset off (1-1440)");
  command_row("frameawake set timeout never", "Never turn the screens off");
  command_row("frameawake release · apply", "SteamVR sees the real sensor again but the settings stay / apply them");
  command_row("frameawake restart-steamvr", "Restart SteamVR: needed once after FrameAwake is first turned on");
  command_row("frameawake autostart on · off", "Start with the headset: settings stay active while SteamVR runs");
  command_row("frameawake update [--install]", "Check GitHub releases for a newer version, or install it");
  command_row("frameawake rollback", "Go back to the version before the last update");
  ImGui::Dummy(ImVec2(1, 16));
  note("Path: ~/.local/bin/frameawake. Exit code 0 on success, 1 on error (see \"error\"), 2 on bad usage. "
       "Add --pretty for indented JSON. Changes made here show up in the window at once.");
  section("status, right now");
  code_block(st_.json.empty() ? std::string("(no answer yet)") : st_.json);
}

// The version kept in app.previous/ by the installer for a rollback ("" if none).
// The program runs from ~/.local/share/<app>/app, so it is next to exe_dir.
static std::string previous_version(const std::string& exe_dir) {
  std::ifstream f(exe_dir + "/../app.previous/VERSION");
  std::string v;
  std::getline(f, v);
  while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
  return v;
}

void Panel::page_about() {
  page_title("About");
  const std::string commit = short_sha(fa::kCommit);
  about_card("FrameAwake", std::string("Version ") + fa::kVersion + (commit.empty() ? "" : " · build " + commit));

  section("Updates");
  const bool checking = upd_.state == UpdateInfo::State::Checking;
  std::string text = "Get the newest release from GitHub.";
  ImU32 colour = 0;
  if (checking)
    text = "Checking GitHub...";
  else if (upd_.state == UpdateInfo::State::Done && !upd_.ok)
    text = upd_.error, colour = kWarn;
  else if (upd_.state == UpdateInfo::State::Done && upd_.available)
    text = "A new version is available: " + upd_.latest, colour = kGreen;
  else if (upd_.state == UpdateInfo::State::Done)
    text = "You have the newest version.";
  note(text.c_str(), colour);
  if (updating_) {
    draw_update_progress();
  } else if (upd_.state == UpdateInfo::State::Done && upd_.ok && upd_.available) {
    if (button("Update now", true)) start_update();
  } else if (button(checking ? "Checking..." : "Check for updates", false) && !checking) {
    api_->check_update();
    upd_.state = UpdateInfo::State::Checking;
  }
  const std::string previous = previous_version(exe_dir_);
  if (!previous.empty()) {
    section("Rollback");
    note(("Version " + previous + " is kept from before the last update. Going back closes this window and "
          "opens it again.").c_str());
    if (button(("Go back to " + previous).c_str(), false)) {
      const std::string cmd = "setsid '" + exe_dir_ + "/frameawake' rollback >/dev/null 2>&1 < /dev/null &";
      if (std::system(cmd.c_str()) == 0)
        quit_ = true;
      else
        toast("Could not start the rollback");
    }
  }

  section("Uninstall");
  note("Puts SteamVR back as it was and removes FrameAwake from the headset.");
  if (now_s_ < confirm_uninstall_until_s_) {
    if (button("Confirm uninstall", false, 0, true)) {
      const std::string script = exe_dir_ + "/uninstall.sh";
      // In a scope of its own: the uninstaller closes this window, and systemd would stop it with the window.
      const std::string cmd = "{ if command -v systemd-run >/dev/null; then systemd-run --user --scope --collect "
                              "--quiet -- bash '" + script + "'; else setsid bash '" + script +
                              "'; fi; } >/dev/null 2>&1 < /dev/null &";
      if (access(script.c_str(), R_OK) == 0 && std::system(cmd.c_str()) == 0)
        quit_ = true;
      else
        toast("Could not start the uninstaller");
      confirm_uninstall_until_s_ = 0;
    }
    ImGui::SameLine(0, 16);
    if (button("Cancel", false)) confirm_uninstall_until_s_ = 0;
  } else if (button("Uninstall", false)) {
    confirm_uninstall_until_s_ = now_s_ + 5.0;
  }
}

void Panel::draw() {
  ImGuiIO& io = ImGui::GetIO();
  hovered_now_ = 0;
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(16, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kBg));
  ImGui::Begin("FrameAwake", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoScrollWithMouse);

  const float sidebar_w = io.DisplaySize.x < 1100.0f ? 300.0f : 380.0f;
  draw_sidebar(sidebar_w, io.DisplaySize.y);

  ImGui::SetCursorScreenPos(ImVec2(sidebar_w, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(56, 44));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::BeginChild("content", ImVec2(io.DisplaySize.x - sidebar_w, io.DisplaySize.y),
                    ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);
  switch (page_) {
    case 0: page_home(); break;
    case 1: page_developers(); break;
    default: page_about(); break;
  }
  ImGui::Dummy(ImVec2(1, 40));
  drag_scroll();
  ImGui::EndChild();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();

  if (!toast_.empty() && now_s_ < toast_until_s_) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 ts = text_size(fonts_.regular, toast_.c_str());
    const ImVec2 a(io.DisplaySize.x - ts.x - 80, io.DisplaySize.y - ts.y - 70);
    dl->AddRectFilled(a, ImVec2(a.x + ts.x + 48, a.y + ts.y + 32), kCardHover, 8);
    draw_text(dl, fonts_.regular, ImVec2(a.x + 24, a.y + 16), kText, toast_.c_str());
  }

  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);

  if (!preview_) save_ui();
  if (hovered_now_ && hovered_now_ != hovered_last_) feedback(Feedback::Hover);
  hovered_last_ = hovered_now_;
}

bool Panel::interact(bool pressed) {
  if (ImGui::IsItemHovered()) hovered_now_ = ImGui::GetItemID();
  return pressed;
}

// ------------------------------------------------------------------ tick --

bool Panel::tick(double now_s) {
  now_s_ = now_s;
  bool redraw = dragging_ || scroll_vel_ != 0.0f;  // keep coasting
  if (updating_ && now_s >= update_read_s_ + 0.2) {
    update_read_s_ = now_s;
    std::string p;
    {
      std::ifstream f(update_progress_file());
      std::getline(f, p);
    }
    if (p != update_progress_) {
      update_progress_ = p;
      redraw = true;
    }
    if (p.rfind("failed ", 0) == 0) {
      updating_ = false;
      toast("Update failed: " + p.substr(7), 8.0);
    }
  }

  const unsigned g = api_->generation();
  if (g != seen_gen_) {
    seen_gen_ = g;
    st_ = api_->status();
    upd_ = api_->update_info();
    redraw = true;
    if (!st_.error.empty() && st_.error != last_error_) toast("Error: " + st_.error, 5.0);
    last_error_ = st_.error;
    // Follow the real state (also changes made by other programs through the API),
    // unless the user just changed something that is still on its way.
    if (st_.valid && now_s >= local_until_s_ && !api_->busy()) {
      enabled_ = st_.enabled;
      timeout_min_ = st_.timeout_min;
      autostart_ = st_.autostart;
    }
  }
  if (!toast_.empty() && now_s >= toast_until_s_) {
    toast_.clear();
    redraw = true;
  }
  if (confirm_uninstall_until_s_ > 0 && now_s >= confirm_uninstall_until_s_) {
    confirm_uninstall_until_s_ = 0;
    redraw = true;
  }
  return redraw;
}
