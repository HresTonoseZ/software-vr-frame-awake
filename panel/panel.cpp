#include "panel.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <unistd.h>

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
const ImU32 kAccentSoft = IM_COL32(26, 159, 255, 45);
const ImU32 kDanger = IM_COL32(200, 60, 55, 255);
const ImU32 kDangerHover = IM_COL32(220, 80, 75, 255);
const ImU32 kText = IM_COL32(222, 224, 226, 255);
const ImU32 kDim = IM_COL32(128, 135, 145, 255);
const ImU32 kLine = IM_COL32(255, 255, 255, 12);
const ImU32 kGreen = IM_COL32(89, 191, 64, 255);
const ImU32 kWarn = IM_COL32(229, 161, 75, 255);

const char* const kPages[] = {"Главная", "Для разработчиков", "О программе"};

struct Choice {
  int minutes;  // 0 = never
  const char* title;
  const char* desc;
};
const Choice kChoices[] = {
    {1, "1 мин", "Экраны гаснут через минуту"},     {5, "5 мин", "Короткий перерыв"},
    {10, "10 мин", "Отошли ненадолго"},            {15, "15 мин", "Сменить контроллер, попить"},
    {30, "30 мин", "Перерыв подлиннее"},           {60, "1 час", "Шлем лежит, но готов"},
    {120, "2 часа", "Долгие стримы и запись"},      {0, "Никогда", "Экраны всегда включены"},
};

float control_width(float row_width) { return std::min(600.0f, row_width * 0.55f); }

ImVec2 text_size(ImFont* f, const char* s, float wrap = 0.0f) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, wrap, s); }

void draw_text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s, float wrap = 0.0f) {
  dl->AddText(f, f->FontSize, p, c, s, nullptr, wrap);
}

void advance_to(float x, float y) {
  ImGui::SetCursorScreenPos(ImVec2(x, y));
  ImGui::Dummy(ImVec2(1.0f, 0.0f));
}

float row_height(ImFont* regular, ImFont* small, const char* desc, float wrap) {
  if (!desc || !*desc) return 80.0f;
  const float dh = small->CalcTextSizeA(small->FontSize, FLT_MAX, wrap, desc).y;
  return std::max(100.0f, 16.0f + regular->FontSize + 6.0f + dh + 20.0f);
}

ImU32 fade(ImU32 c, float a) {
  const unsigned alpha = unsigned(float((c >> IM_COL32_A_SHIFT) & 0xFF) * a);
  return (c & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
}

}  // namespace

int Panel::page_count() { return int(sizeof(kPages) / sizeof(kPages[0])); }

Panel::Panel(ApiClient* api, const UiFonts& fonts, std::string uninstall_script)
    : api_(api), fonts_(fonts), uninstall_script_(std::move(uninstall_script)) {
  st_ = api_->status();
  seen_gen_ = api_->generation();
  enabled_ = st_.enabled;
  timeout_min_ = st_.timeout_min;
  if (timeout_min_ > 0) slider_min_ = std::min(timeout_min_, 240);
}

// ---------------------------------------------------------------- actions --

std::string Panel::timeout_text(int m) const {
  if (m <= 0) return "никогда";
  char buf[48];
  if (m < 60)
    std::snprintf(buf, sizeof(buf), "%d мин", m);
  else if (m % 60 == 0)
    std::snprintf(buf, sizeof(buf), "%d ч", m / 60);
  else
    std::snprintf(buf, sizeof(buf), "%d ч %d мин", m / 60, m % 60);
  return buf;
}

void Panel::set_enabled(bool on) {
  enabled_ = on;
  local_until_s_ = now_s_ + 6.0;
  api_->run({on ? "enable" : "disable"});
  toast(on ? "Включено: шлем всегда надет" : "Выключено: обычное поведение");
}

void Panel::set_timeout(int minutes) {
  if (minutes == timeout_min_ && minutes == st_.timeout_min) return;
  timeout_min_ = minutes;
  local_until_s_ = now_s_ + 6.0;
  api_->run({"set", "timeout", minutes > 0 ? std::to_string(minutes) : "never"});
  toast(minutes > 0 ? "Экраны гаснут через " + timeout_text(minutes) + " после снятия" : "Экраны не гаснут никогда");
}

void Panel::toast(const std::string& text, double seconds) {
  toast_ = text;
  toast_until_s_ = now_s_ + seconds;
}

std::string Panel::status_line(int* level) const {
  if (!st_.valid) {
    *level = 2;
    return st_.error.empty() ? "Подключение..." : st_.error;
  }
  if (!enabled_) {
    *level = 0;
    return "Выключено · экраны гаснут через 5 с после снятия";
  }
  if (!st_.in_sync || api_->busy()) {
    *level = 2;
    return "Применяется...";
  }
  *level = 1;
  return timeout_min_ > 0 ? "Работает · экраны гаснут через " + timeout_text(timeout_min_) : "Работает · экраны не гаснут";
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

bool Panel::option_card(const char* title, const char* desc, bool selected, bool dim, float width, float height) {
  ImGui::PushID(title);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool clicked = interact(ImGui::InvisibleButton("##card", ImVec2(width, height)));
  const float a = dim ? 0.55f : 1.0f;
  dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::IsItemHovered() ? kCardHover : kCard, 8);
  if (selected) {
    dl->AddRect(p, ImVec2(p.x + width, p.y + height), fade(kAccent, a), 8, 0, 3.0f);
    dl->AddCircleFilled(ImVec2(p.x + width - 28, p.y + 30), 9, fade(kAccent, a), 20);
  }
  draw_text(dl, fonts_.bold, ImVec2(p.x + 22, p.y + 18), fade(selected ? IM_COL32_WHITE : kText, a), title);
  draw_text(dl, fonts_.small, ImVec2(p.x + 22, p.y + 26 + fonts_.bold->FontSize), fade(kDim, a), desc, width - 44);
  ImGui::PopID();
  return clicked;
}

bool Panel::minutes_slider(const char* label, const char* desc, int* minutes, int lo, int hi, bool dim) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float x1 = p.x + w;
  const float control_w = control_width(w);
  const float label_w = w - control_w - 32;
  const float h = row_height(fonts_.regular, fonts_.small, desc, label_w);
  const float a = dim ? 0.55f : 1.0f;

  const float ly = p.y + (desc ? 16.0f : (h - fonts_.regular->FontSize) * 0.5f);
  draw_text(dl, fonts_.regular, ImVec2(p.x, ly), fade(kText, a), label);
  if (desc) draw_text(dl, fonts_.small, ImVec2(p.x, ly + fonts_.regular->FontSize + 6), kDim, desc, label_w);

  const float val_w = 170.0f;
  const float tx0 = x1 - control_w, tx1 = x1 - val_w - 20, ty = p.y + h * 0.5f, span = tx1 - tx0;
  ImGui::SetCursorScreenPos(ImVec2(tx0 - 20, p.y));
  interact(ImGui::InvisibleButton("##slider", ImVec2(span + 40, h)));
  bool changed = false;
  if (ImGui::IsItemActive()) {
    const float t = std::clamp((ImGui::GetIO().MousePos.x - tx0) / span, 0.0f, 1.0f);
    const int nv = lo + int(t * float(hi - lo) + 0.5f);
    if (nv != *minutes) {
      *minutes = nv;
      changed = true;
    }
    // Like Steam's sliders: a tick per step, a bump at either end.
    if (step_slider_ != ImGui::GetItemID()) {
      step_slider_ = ImGui::GetItemID();
      step_bucket_ = nv;
    } else if (nv != step_bucket_) {
      step_bucket_ = nv;
      feedback(nv == lo || nv == hi ? Feedback::Edge : Feedback::Step);
    }
  }
  const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
  const float t = std::clamp(float(*minutes - lo) / float(hi - lo), 0.0f, 1.0f);
  dl->AddRectFilled(ImVec2(tx0, ty - 4), ImVec2(tx1, ty + 4), kTrack, 4);
  dl->AddRectFilled(ImVec2(tx0, ty - 4), ImVec2(tx0 + span * t, ty + 4), fade(kAccent, a), 4);
  const float kx = tx0 + span * t;
  if (hot) dl->AddCircleFilled(ImVec2(kx, ty), 26, kAccentSoft, 32);
  dl->AddCircleFilled(ImVec2(kx, ty), 15, fade(IM_COL32_WHITE, a), 32);

  const std::string v = timeout_text(*minutes);
  const ImVec2 ts = text_size(fonts_.regular, v.c_str());
  draw_text(dl, fonts_.regular, ImVec2(x1 - ts.x, ty - ts.y * 0.5f), fade(hot ? IM_COL32_WHITE : kText, a), v.c_str());

  dl->AddLine(ImVec2(p.x, p.y + h - 0.5f), ImVec2(x1, p.y + h - 0.5f), kLine, 1.0f);
  advance_to(p.x, p.y + h);
  ImGui::PopID();
  return changed;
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

void Panel::banner(const char* title, const char* text, const char* action, bool* clicked) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float bw = text_size(fonts_.bold, action).x + 64;
  const float tw = w - bw - 80;
  const float th = text_size(fonts_.small, text, tw).y;
  const float h = std::max(110.0f, 24.0f + fonts_.bold->FontSize + 8.0f + th + 24.0f);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), kCard, 8);
  dl->AddRectFilled(ImVec2(p.x, p.y), ImVec2(p.x + 5, p.y + h), kWarn, 3);
  draw_text(dl, fonts_.bold, ImVec2(p.x + 28, p.y + 22), kText, title);
  draw_text(dl, fonts_.small, ImVec2(p.x + 28, p.y + 30 + fonts_.bold->FontSize), kDim, text, tw);
  ImGui::SetCursorScreenPos(ImVec2(p.x + w - bw - 24, p.y + (h - 60) * 0.5f));
  *clicked = button(action, true);
  advance_to(p.x, p.y + h + 8);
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
  const char* vr = !st_.valid ? "" : st_.steamvr ? "SteamVR запущен · меняется сразу" : "SteamVR не запущен · применится при запуске";
  draw_text(dl, fonts_.small, ImVec2(o.x + pad, y), kDim, vr, inner);
  y += text_size(fonts_.small, vr, inner).y;

  advance_to(o.x + pad - 8, y + 30);
  for (int i = 0; i < page_count(); ++i)
    if (nav_item(kPages[i], page_ == i, inner + 16)) page_ = i;

  // Master switch pinned to the bottom of the sidebar.
  const float by = o.y + height - 120;
  dl->AddLine(ImVec2(o.x + pad, by), ImVec2(o.x + width - pad, by), kLine, 1.0f);
  ImGui::SetCursorScreenPos(ImVec2(o.x + pad, by + 12));
  if (interact(ImGui::InvisibleButton("##master", ImVec2(inner, 96)))) set_enabled(!enabled_);
  draw_text(dl, fonts_.bold, ImVec2(o.x + pad, by + 24), kText, "Шлем всегда надет");
  draw_text(dl, fonts_.small, ImVec2(o.x + pad, by + 30 + fonts_.bold->FontSize), kDim, enabled_ ? "вкл" : "выкл");
  toggle_switch(ImVec2(o.x + width - pad, by + 60), enabled_);
  advance_to(o.x, o.y + height);
}

void Panel::page_home() {
  page_title("Главная", "Шлем не засыпает, когда его снимают или когда датчик присутствия ошибается.");

  if (!enabled_) {
    bool on = false;
    banner("FrameAwake выключен", "Сейчас всё как обычно: экраны гаснут через 5 секунд после снятия шлема.",
           "Включить", &on);
    if (on) set_enabled(true);
  }

  section("Гасить экраны после снятия");
  const float avail = ImGui::GetContentRegionAvail().x;
  const int cols = 4;
  const float gap = 20.0f, cw = (avail - gap * (cols - 1)) / cols, ch = 128.0f;
  const ImVec2 start = ImGui::GetCursorScreenPos();
  int i = 0, picked = -1;
  bool preset = false;
  for (const Choice& c : kChoices) {
    ImGui::SetCursorScreenPos(ImVec2(start.x + (i % cols) * (cw + gap), start.y + (i / cols) * (ch + gap)));
    const bool sel = timeout_min_ == c.minutes;
    preset |= sel;
    if (option_card(c.title, c.desc, sel, !enabled_, cw, ch)) picked = c.minutes;
    ++i;
  }
  advance_to(start.x, start.y + ((i + cols - 1) / cols) * (ch + gap));
  if (picked >= 0) {
    if (picked > 0) slider_min_ = std::min(picked, 240);
    set_timeout(picked);
  }

  section("Своё время");
  const std::string desc = preset || timeout_min_ == 0
                               ? std::string("Перетащите, чтобы выбрать от 1 минуты до 4 часов")
                               : "Сейчас: " + timeout_text(timeout_min_);
  if (minutes_slider("Гасить через", desc.c_str(), &slider_min_, 1, 240, !enabled_)) {
    timeout_min_ = slider_min_;
    local_until_s_ = now_s_ + 6.0;
    slider_pending_ = true;
    slider_changed_s_ = now_s_;
  }

  ImGui::Dummy(ImVec2(1, 24));
  note("Снятый шлем светит экранами: не оставляйте его линзами к солнцу, свет через линзы прожигает дисплеи. "
       "Батарея садится быстрее. Через час без ввода Steam всё равно усыпит шлем сам.");
}

void Panel::page_api() {
  page_title("Для разработчиков",
             "Управляйте FrameAwake из своих программ и скриптов. Каждая команда печатает один JSON-объект.");
  section("Команды");
  command_row("frameawake status", "Текущее состояние");
  command_row("frameawake enable · disable · toggle", "Включить, выключить, переключить. Пакет не удаляется");
  command_row("frameawake set timeout 10", "Гасить экраны через 10 минут после снятия (1-1440)");
  command_row("frameawake set timeout never", "Никогда не гасить экраны");
  command_row("frameawake apply", "Применить сохранённые настройки заново");
  command_row("frameawake restore", "Вернуть настройки SteamVR как было");
  note("Путь: ~/.local/bin/frameawake. Код выхода: 0 успех, 1 ошибка (в JSON поле error), 2 неверные аргументы. "
       "Добавьте --pretty для читаемого JSON. Настройки: ~/.config/frameawake/config.json.");
  section("Ответ status сейчас");
  code_block(st_.json.empty() ? std::string("(ещё нет ответа)") : st_.json);
}

void Panel::page_about() {
  page_title("О программе", "FrameAwake 1.0.0 · для Steam Frame");
  section("Что меняется");
  note("Два ключа SteamVR в steamvr.vrsettings, секция power:\n"
       "turnOffScreensTimeout: через сколько секунд после снятия гаснут экраны (обычно 5).\n"
       "pauseCompositorOnStandby: ставить ли картинку на паузу (обычно да).\n\n"
       "Пока SteamVR запущен, они меняются сразу, без перезапуска. При выключении FrameAwake "
       "возвращаются точно такими, какими были до него.");
  if (!st_.settings_file.empty()) note(("Файл: " + st_.settings_file).c_str());

  section("Удаление");
  note("Вернёт настройки SteamVR как было и удалит FrameAwake со шлема: программу, ярлыки и настройки.");
  const bool confirming = now_s_ < confirm_uninstall_until_s_;
  if (confirming) {
    if (button("Точно удалить", false, 0, true)) {
      if (uninstall_script_.empty() || access(uninstall_script_.c_str(), X_OK) != 0) {
        toast("Не найден uninstall.sh");
      } else {
        const std::string cmd = "setsid '" + uninstall_script_ + "' >/dev/null 2>&1 &";
        if (std::system(cmd.c_str()) == 0) quit_ = true;
      }
      confirm_uninstall_until_s_ = 0;
    }
    ImGui::SameLine(0, 16);
    if (button("Отмена", false)) confirm_uninstall_until_s_ = 0;
  } else if (button("Удалить FrameAwake", false)) {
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
    case 1: page_api(); break;
    default: page_about(); break;
  }
  ImGui::Dummy(ImVec2(1, 40));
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

  if (hovered_now_ && hovered_now_ != hovered_last_) feedback(Feedback::Hover);
  hovered_last_ = hovered_now_;
  if (!ImGui::IsAnyItemActive()) step_slider_ = 0;
}

bool Panel::interact(bool pressed) {
  if (ImGui::IsItemHovered()) hovered_now_ = ImGui::GetItemID();
  return pressed;
}

// ------------------------------------------------------------------ tick --

bool Panel::tick(double now_s) {
  now_s_ = now_s;
  bool redraw = false;

  // The slider applies once it is released (and has been still for a moment).
  if (slider_pending_ && !ImGui::IsAnyItemActive() && now_s - slider_changed_s_ > 0.3) {
    slider_pending_ = false;
    set_timeout(slider_min_);
  }

  const unsigned g = api_->generation();
  if (g != seen_gen_) {
    seen_gen_ = g;
    st_ = api_->status();
    redraw = true;
    if (!st_.error.empty() && st_.error != last_error_) toast("Ошибка: " + st_.error, 5.0);
    last_error_ = st_.error;
    // Follow the real state (also changes made by other programs through the API),
    // unless the user just changed something that is still on its way.
    if (st_.valid && now_s >= local_until_s_ && !api_->busy() && !slider_pending_) {
      enabled_ = st_.enabled;
      timeout_min_ = st_.timeout_min;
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
