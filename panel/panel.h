// The FrameAwake window (Dear ImGui, styled after the Steam Frame UI and FrameFX).
#pragma once

#include <functional>
#include <string>

#include "api_client.h"
#include "imgui.h"

struct UiFonts {
  ImFont* regular = nullptr;
  ImFont* bold = nullptr;
  ImFont* title = nullptr;
  ImFont* small = nullptr;
};

class Panel {
 public:
  enum class Feedback { Hover, Step, Edge };

  Panel(ApiClient* api, const UiFonts& fonts, std::string uninstall_script);

  void set_feedback(std::function<void(Feedback)> f) { feedback_ = std::move(f); }
  void draw();
  // Picks up API answers. Returns true if the window should be redrawn.
  bool tick(double now_s);
  bool wants_quit() const { return quit_; }

  void set_page(int page) { page_ = page; }
  static int page_count();

 private:
  void draw_sidebar(float width, float height);
  void page_home();
  void page_api();
  void page_about();

  // Widgets (as in FrameFX). Each returns true when clicked / changed.
  bool nav_item(const char* label, bool selected, float width);
  bool button(const char* label, bool primary, float width = 0, bool danger = false);
  bool option_card(const char* title, const char* desc, bool selected, bool dim, float width, float height);
  bool minutes_slider(const char* label, const char* desc, int* minutes, int lo, int hi, bool dim);
  void page_title(const char* title, const char* subtitle = nullptr);
  void section(const char* title);
  void note(const char* text, ImU32 colour = 0);
  void command_row(const char* cmd, const char* desc);
  void code_block(const std::string& text);
  void banner(const char* title, const char* text, const char* action, bool* clicked);
  void toggle_switch(ImVec2 right_centre, bool on);
  bool interact(bool pressed);
  void feedback(Feedback f) {
    if (feedback_) feedback_(f);
  }

  // Actions (through the API).
  void set_enabled(bool on);
  void set_timeout(int minutes);
  void toast(const std::string& text, double seconds = 3.0);
  std::string status_line(int* level) const;  // level: 0 off, 1 ok, 2 warning
  std::string timeout_text(int minutes) const;

  ApiClient* api_;
  UiFonts fonts_;
  std::string uninstall_script_;
  UiStatus st_;
  unsigned seen_gen_ = 0;
  int page_ = 0;
  bool quit_ = false;

  // The user's choice, shown at once; replaced by the API's answer once it arrives.
  bool enabled_ = false;
  int timeout_min_ = 0;
  double local_until_s_ = 0;  // keep the local choice on screen until then
  int slider_min_ = 30;       // custom minutes on the slider
  bool slider_pending_ = false;
  double slider_changed_s_ = 0;

  std::function<void(Feedback)> feedback_;
  unsigned hovered_now_ = 0, hovered_last_ = 0;
  unsigned step_slider_ = 0;
  int step_bucket_ = -1;

  double confirm_uninstall_until_s_ = 0;
  std::string last_error_;
  std::string toast_;
  double toast_until_s_ = 0;
  double now_s_ = 0;
};
