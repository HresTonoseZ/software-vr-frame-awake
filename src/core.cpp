#include "core.h"

#include "autostart.h"
#include "presence.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <type_traits>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

namespace fa {

using ojson = nlohmann::ordered_json;

namespace {

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

std::string home() { return env("HOME"); }

std::string xdg_config_home() {
  const std::string x = env("XDG_CONFIG_HOME");
  return x.empty() ? home() + "/.config" : x;
}

std::string xdg_data_home() {
  const std::string x = env("XDG_DATA_HOME");
  return x.empty() || x[0] != '/' ? home() + "/.local/share" : x;
}

bool parse_file(const std::string& path, ojson& out) {
  std::string text;
  if (!read_text_file(path, text)) return false;
  out = ojson::parse(text, nullptr, false);
  if (out.is_discarded()) return false;
  return true;
}

}  // namespace

// ------------------------------------------------------------------ paths --

// Everything FrameAwake owns lives under one folder (data_dir), the same
// layout as FrameFX: app/ (program), app.previous/ (rollback), user/ (settings).
std::string data_dir() { return xdg_data_home() + "/frameawake"; }
std::string program_dir() { return data_dir() + "/app"; }
std::string config_dir() { return data_dir() + "/user"; }
std::string config_file() { return config_dir() + "/config.json"; }
std::string original_file() { return config_dir() + "/original.json"; }

std::string vrsettings_path() {
  // SteamVR's own list of config folders comes first (on the Steam Frame:
  // ~/.config/openvr/config), then the usual Steam folders.
  std::vector<std::string> dirs;
  ojson paths;
  if (parse_file(xdg_config_home() + "/openvr/openvrpaths.vrpath", paths) && paths.contains("config") &&
      paths["config"].is_array())
    for (const auto& d : paths["config"])
      if (d.is_string()) dirs.push_back(d.get<std::string>());
  for (const char* d : {"/.steam/steam/config", "/.local/share/Steam/config", "/.steam/root/config"})
    dirs.push_back(home() + d);
  for (const std::string& d : dirs)
    if (file_exists(d + "/steamvr.vrsettings")) return d + "/steamvr.vrsettings";
  for (const std::string& d : dirs) {
    struct stat st;
    if (stat(d.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return d + "/steamvr.vrsettings";
  }
  return dirs.empty() ? "" : dirs.front() + "/steamvr.vrsettings";
}

// ------------------------------------------------------------------ files --

bool read_text_file(const std::string& path, std::string& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

bool make_dirs(const std::string& path) {
  if (path.empty()) return false;
  std::string cur;
  std::stringstream ss(path);
  std::string part;
  if (path[0] == '/') cur = "";
  while (std::getline(ss, part, '/')) {
    if (part.empty()) continue;
    cur += "/" + part;
    if (mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) return false;
  }
  return true;
}

bool write_text_file_atomic(const std::string& path, const std::string& text) {
  const size_t slash = path.rfind('/');
  if (slash != std::string::npos && !make_dirs(path.substr(0, slash))) return false;
  const std::string tmp = path + ".tmp-frameawake";
  struct stat st;
  const bool existed = stat(path.c_str(), &st) == 0;
  const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  if (existed) fchmod(fd, st.st_mode & 0777);  // keep the file's permissions
  bool ok = true;
  for (size_t done = 0; ok && done < text.size();) {
    const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) ok = false;
    else done += size_t(n);
  }
  // On the disk before the rename: if the battery dies right then, the old file or the
  // new one is there afterwards, never an empty one.
  ok = ok && ::fsync(fd) == 0;
  ok = ::close(fd) == 0 && ok;
  if (ok && std::rename(tmp.c_str(), path.c_str()) == 0) return true;
  std::remove(tmp.c_str());
  return false;
}

bool file_exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

// ----------------------------------------------------------------- config --

Config load_config() {
  Config c;
  ojson j;
  if (!parse_file(config_file(), j) || !j.is_object()) return c;
  if (j.contains("enabled") && j["enabled"].is_boolean()) c.enabled = j["enabled"].get<bool>();
  if (j.contains("timeout_minutes") && j["timeout_minutes"].is_number())
    c.timeout_min = int(std::clamp(j["timeout_minutes"].get<double>(), 0.0, double(kMaxMinutes)));
  return c;
}

bool save_config(const Config& c) {
  ojson j;
  j["enabled"] = c.enabled;
  j["timeout_minutes"] = c.timeout_min;
  return write_text_file_atomic(config_file(), j.dump(2) + "\n");
}


// ----------------------------------------------------------- file backend --

namespace {

class FileBackend final : public Backend {
 public:
  explicit FileBackend(std::string path) : path_(std::move(path)) {}
  bool live() const override { return false; }

  bool set_float(const char* key, double v, std::string* err) override {
    return edit(err, [&](ojson& j) { j[kSection][key] = v; });
  }
  bool set_bool(const char* key, bool v, std::string* err) override {
    return edit(err, [&](ojson& j) { j[kSection][key] = v; });
  }
  bool remove(const char* key, std::string* err) override {
    return edit(err, [&](ojson& j) {
      if (j.contains(kSection) && j[kSection].is_object()) {
        j[kSection].erase(key);
        if (j[kSection].empty()) j.erase(kSection);
      }
    });
  }
  void get(double* timeout_s, bool* pause) override {
    *timeout_s = kDefaultTimeout;
    *pause = kDefaultPause;
    ojson j;
    if (!parse_file(path_, j) || !j.contains(kSection) || !j[kSection].is_object()) return;
    const ojson& s = j[kSection];
    if (s.contains(kTimeoutKey) && s[kTimeoutKey].is_number()) *timeout_s = s[kTimeoutKey].get<double>();
    if (s.contains(kPauseKey) && s[kPauseKey].is_boolean()) *pause = s[kPauseKey].get<bool>();
  }

 private:
  template <typename F>
  bool edit(std::string* err, F f) {
    ojson j = ojson::object();
    if (file_exists(path_) && !parse_file(path_, j)) {
      if (err) *err = "cannot parse " + path_;
      return false;
    }
    if (!j.is_object()) j = ojson::object();
    f(j);
    if (!write_text_file_atomic(path_, j.dump(3) + "\n")) {
      if (err) *err = "cannot write " + path_;
      return false;
    }
    return true;
  }
  std::string path_;
};

}  // namespace

std::unique_ptr<Backend> open_file_backend(const std::string& vrsettings) {
  return std::make_unique<FileBackend>(vrsettings);
}

// open_backend() lives in live_backend.cpp (needs OpenVR).

// --------------------------------------------------------------- original --

Original read_original_from_file(const std::string& vrsettings) {
  Original o;
  o.file_existed = file_exists(vrsettings);
  ojson j;
  if (!parse_file(vrsettings, j) || !j.contains(kSection) || !j[kSection].is_object()) return o;
  const ojson& s = j[kSection];
  if (s.contains(kTimeoutKey) && s[kTimeoutKey].is_number()) {
    o.timeout_present = true;
    o.timeout = s[kTimeoutKey].get<double>();
  }
  if (s.contains(kPauseKey) && s[kPauseKey].is_boolean()) {
    o.pause_present = true;
    o.pause = s[kPauseKey].get<bool>();
  }
  return o;
}

namespace {

bool load_original(Original& o) {
  ojson j;
  if (!parse_file(original_file(), j) || !j.is_object()) return false;
  // A value of the wrong type (a hand-edited or damaged file) counts as no file, not a crash.
  try {
    Original r;
    r.file_existed = j.value("file_existed", true);
    auto take = [&](const char* k, bool& present, auto& value) {
      if (j.contains(k) && j[k].is_object() && j[k].value("present", false) && j[k].contains("value")) {
        present = true;
        value = j[k]["value"].get<std::decay_t<decltype(value)>>();
      }
    };
    take(kTimeoutKey, r.timeout_present, r.timeout);
    take(kPauseKey, r.pause_present, r.pause);
    o = r;
    return true;
  } catch (const nlohmann::json::exception&) {
    return false;
  }
}

bool put_back(Backend& be, const Original& o, std::string* err) {
  const bool a = o.timeout_present ? be.set_float(kTimeoutKey, o.timeout, err) : be.remove(kTimeoutKey, err);
  const bool b = o.pause_present ? be.set_bool(kPauseKey, o.pause, err) : be.remove(kPauseKey, err);
  // FrameAwake created the file and it is empty again: remove it. (While
  // SteamVR runs the file is SteamVR's, so it stays.)
  if (a && b && !o.file_existed && !be.live()) {
    const std::string path = vrsettings_path();
    ojson j;
    if (parse_file(path, j) && j.is_object() && j.empty()) std::remove(path.c_str());
  }
  return a && b;
}

}  // namespace

// ------------------------------------------------------------------ apply --

bool apply(const Config& c, Backend& be, std::string* err) {
  Config cfg = c;
  cfg.timeout_min = std::clamp(cfg.timeout_min, 0, kMaxMinutes);
  // SteamVR keeps its own power settings now: put back what FrameAwake 1.0 changed.
  if (!release(be, err)) return false;
  if (!save_config(cfg)) {
    if (err) *err = "cannot write " + config_file();
    return false;
  }
  return true;
}

namespace {

// FrameAwake 1.0's "never" (one year, no pause) without original.json: left by
// a version that lost track of SteamVR's own values. SteamVR never sets it, so
// it is FrameAwake's: SteamVR's defaults come back.
constexpr double kLegacyNeverSeconds = 31536000.0;

bool legacy_never_left(Backend& be) {
  if (file_exists(original_file())) return false;
  double timeout = kDefaultTimeout;
  bool pause = kDefaultPause;
  be.get(&timeout, &pause);
  return std::fabs(timeout - kLegacyNeverSeconds) < 0.5 && !pause;
}

}  // namespace

bool release(Backend& be, std::string* err) {
  if (legacy_never_left(be)) return be.remove(kTimeoutKey, err) && be.remove(kPauseKey, err);
  if (!file_exists(original_file())) return true;
  Original o;
  if (!load_original(o)) {
    if (err) *err = "cannot read " + original_file();
    return false;
  }
  if (!put_back(be, o, err)) return false;
  std::remove(original_file().c_str());
  return true;
}

bool restore_all(Backend& be, std::string* err) {
  if (legacy_never_left(be) && !(be.remove(kTimeoutKey, err) && be.remove(kPauseKey, err))) return false;
  if (file_exists(original_file())) {
    Original o;
    if (!load_original(o)) {
      if (err) *err = "cannot read " + original_file();
      return false;
    }
    if (!put_back(be, o, err)) return false;
    std::remove(original_file().c_str());
  }
  std::remove(config_file().c_str());
  rmdir(config_dir().c_str());  // only if empty
  return true;
}

// ----------------------------------------------------------------- status --

Status status(Backend& be) {
  Status s;
  s.cfg = load_config();
  s.steamvr_running = be.live();
  s.settings_file = vrsettings_path();
  be.get(&s.timeout_s, &s.pause);
  s.legacy_settings = file_exists(original_file()) || legacy_never_left(be);
  s.hook_installed = presence::hook_installed();
  s.steamvr_uses_hook = s.steamvr_running && presence::steamvr_uses_hook();
  const presence::State ps = presence::read_state();
  s.active = ps.running;
  s.headset_on = ps.headset_on;
  s.worn_for_steamvr = ps.worn_for_steamvr;
  s.off_for_s = ps.off_for_s;
  s.needs_steamvr_restart = s.cfg.enabled && s.steamvr_running && !s.steamvr_uses_hook;
  if (s.cfg.enabled)
    s.in_sync = s.active && s.hook_installed && !s.needs_steamvr_restart && !s.legacy_settings;
  else
    s.in_sync = !s.active && !s.legacy_settings;
  return s;
}

nlohmann::json status_json(const Status& s) {
  nlohmann::json j;
  j["ok"] = true;
  j["name"] = "FrameAwake";
  j["version"] = kVersion;
  j["commit"] = kCommit;
  j["enabled"] = s.cfg.enabled;
  j["timeout_minutes"] = s.cfg.timeout_min;  // 0 = never
  j["never"] = s.cfg.timeout_min == 0;
  j["active"] = s.active;
  j["headset_on"] = s.headset_on;
  j["worn_for_steamvr"] = s.worn_for_steamvr;
  j["off_for_seconds"] = s.off_for_s;
  j["needs_steamvr_restart"] = s.needs_steamvr_restart;
  j["autostart"] = autostart::enabled("frameawake");
  j["window_open"] = autostart::lock_held("frameawake", "panel.lock");
  j["service_running"] = autostart::lock_held("frameawake", "service.lock");
  j["steamvr_running"] = s.steamvr_running;
  j["steamvr_uses_frameawake"] = s.steamvr_uses_hook;
  j["hook_installed"] = s.hook_installed;
  j["in_sync"] = s.in_sync;
  j["steamvr_screens_off_after_seconds"] = s.timeout_s;  // SteamVR's own setting
  j["steamvr_pause_on_standby"] = s.pause;
  j["settings_file"] = s.settings_file;
  return j;
}

}  // namespace fa
