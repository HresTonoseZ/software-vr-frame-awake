#include "presence.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <nlohmann/json.hpp>

#include "autostart.h"
#include "core.h"

namespace fa {

// ------------------------------------------------------------------ timer --

bool PresenceTimer::update(double raw, double now_s, int timeout_min) {
  // A few readings in a row before the state changes: worn readings dip to 0
  // now and then, and a hand near the sensor spikes it.
  if (raw >= far_) {
    near_run_ = near_run_ < kSamples ? near_run_ + 1 : kSamples;
    far_run_ = 0;
  } else {
    far_run_ = far_run_ < kSamples ? far_run_ + 1 : kSamples;
    near_run_ = 0;
  }
  if (!on_ && near_run_ >= kSamples) on_ = true;
  if (on_ && far_run_ >= kSamples) {
    on_ = false;
    off_since_ = now_s;
  }
  if (on_ || timeout_min <= 0) return true;
  return now_s - off_since_ < timeout_min * 60.0;
}

namespace presence {
namespace {

constexpr const char* kSystemScript = "/usr/local/bin/vrdevice_path";
constexpr const char* kEeprom = "/usr/lib/deckard-eeprom/eeprom_console";
constexpr const char* kUnit = "frameawake-presence.service";

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

std::string runtime_base() {
  const std::string rt = env("XDG_RUNTIME_DIR");
  return rt.empty() ? "/run/user/" + std::to_string(getuid()) : rt;
}

std::string config_home() {
  const std::string x = env("XDG_CONFIG_HOME");
  return x.empty() ? env("HOME") + "/.config" : x;
}

int sh(const std::string& cmd) { return std::system((cmd + " >/dev/null 2>&1").c_str()); }

// Writes `text` unless the file already holds exactly that. True if it changed.
bool write_if_changed(const std::string& path, const std::string& text, mode_t mode, bool* ok) {
  std::string cur;
  if (read_text_file(path, cur) && cur == text) {
    chmod(path.c_str(), mode);
    return false;
  }
  *ok = write_text_file_atomic(path, text) && chmod(path.c_str(), mode) == 0;
  return true;
}

std::string hook_script() {
  // The driver runs `vrdevice_path prox_sensor` when SteamVR starts. The link is
  // made here if FrameAwake has not made it yet, pointing at the real sensor, so
  // SteamVR always reads the sensor through it.
  return std::string(
             "#!/bin/bash\n"
             "# FrameAwake: SteamVR's headset driver asks this script where the presence sensor is.\n"
             "# It gets FrameAwake's link, which points at the real sensor unless FrameAwake keeps\n"
             "# the headset worn. Every other question goes to the system's script.\n"
             "REAL=") +
         kSystemScript +
         "\n"
         "if [ \"${1:-}\" = prox_sensor ]; then\n"
         "  LINK=\"${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/frameawake-proximity\"\n"
         "  if [ ! -e \"$LINK\" ] && [ ! -L \"$LINK\" ]; then\n"
         "    sensor=\"$(\"$REAL\" prox_sensor 2>/dev/null)\" || sensor=\"\"\n"
         "    [ -n \"$sensor\" ] || exec \"$REAL\" \"$@\"\n"
         "    ln -sfn \"$sensor\" \"$LINK\" || exec \"$REAL\" \"$@\"\n"
         "  fi\n"
         "  echo \"$LINK\"\n"
         "  exit 0\n"
         "fi\n"
         "exec \"$REAL\" \"$@\"\n";
}

// Splits a systemd Environment= value into its assignments ("A=b" "C=d e" ...).
std::vector<std::string> env_assignments(const std::string& v) {
  std::vector<std::string> out;
  std::string cur;
  bool quoted = false, any = false;
  for (char ch : v) {
    if (ch == '"') {
      quoted = !quoted;
      any = true;
    } else if (!quoted && (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')) {
      if (any) out.push_back(cur);
      cur.clear();
      any = false;
    } else {
      cur += ch;
      any = true;
    }
  }
  if (any) out.push_back(cur);
  return out;
}

std::string command_output(const std::string& cmd) {
  std::string out;
  if (FILE* p = popen((cmd + " 2>/dev/null").c_str(), "r")) {
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) out.append(buf, n);
    pclose(p);
  }
  return out;
}

// The PATH steamvr.service has without FrameAwake: its own Environment= lines (every
// unit file and drop-in but ours), else the user manager's PATH. Keeping it means
// FrameAwake only puts its folder in front, and a PATH Valve sets is not lost.
std::string service_path_without_us() {
  std::string path;
  bool ours = false;
  std::istringstream unit(command_output("systemctl --user cat steamvr.service"));
  for (std::string line; std::getline(unit, line);) {
    if (line.rfind("# /", 0) == 0) {  // "# /path/of/the/next/file"
      ours = line.substr(2) == dropin_file();
      continue;
    }
    if (ours || line.rfind("Environment=", 0) != 0) continue;
    for (const std::string& a : env_assignments(line.substr(12)))
      if (a.rfind("PATH=", 0) == 0) path = a.substr(5);  // the last one wins, as in systemd
  }
  if (path.empty()) {
    std::istringstream env(command_output("systemctl --user show-environment"));
    for (std::string line; std::getline(env, line);)
      if (line.rfind("PATH=", 0) == 0) path = line.substr(5);
  }
  // Never our own folder twice, and never an empty PATH.
  std::string kept;
  std::istringstream parts(path);
  for (std::string dir; std::getline(parts, dir, ':');)
    if (!dir.empty() && dir != hook_dir()) kept += (kept.empty() ? "" : ":") + dir;
  return kept.empty() ? "/usr/local/bin:/usr/bin" : kept;
}

std::string dropin_text() {
  return "# FrameAwake: SteamVR reads the presence sensor through FrameAwake (removed on uninstall)\n"
         "[Service]\n"
         "Environment=\"PATH=" +
         hook_dir() + ":" + service_path_without_us() + "\"\n";
}

double now_s() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

bool read_number(const std::string& path, double* v) {
  std::string t;
  if (!read_text_file(path, t)) return false;
  char* end = nullptr;
  const double d = std::strtod(t.c_str(), &end);
  if (end == t.c_str()) return false;
  *v = d;
  return true;
}

}  // namespace

std::string hook_dir() { return data_dir() + "/presence"; }
std::string dropin_file() { return config_home() + "/systemd/user/steamvr.service.d/frameawake-presence.conf"; }
std::string link_path() { return runtime_base() + "/frameawake-proximity"; }
std::string state_file() { return autostart::runtime_dir("frameawake") + "/presence.json"; }

bool install_hook(std::string* err) {
  if (access(kSystemScript, X_OK) != 0) {
    if (err) *err = std::string("this headset has no ") + kSystemScript;
    return false;
  }
  bool ok = true;
  write_if_changed(hook_dir() + "/vrdevice_path", hook_script(), 0755, &ok);
  const bool unit_changed = write_if_changed(dropin_file(), dropin_text(), 0644, &ok);
  if (!ok) {
    if (err) *err = "cannot write " + dropin_file();
    return false;
  }
  if (unit_changed) sh("systemctl --user daemon-reload");
  return true;
}

void remove_hook() {
  show_worn(false);
  const bool had = file_exists(dropin_file());
  std::remove(dropin_file().c_str());
  const std::string d = dropin_file().substr(0, dropin_file().rfind('/'));
  rmdir(d.c_str());  // only if empty (FrameHands keeps its own drop-in there)
  std::remove((hook_dir() + "/vrdevice_path").c_str());
  rmdir(hook_dir().c_str());
  if (had) sh("systemctl --user daemon-reload");
  // The link stays, pointing at the real sensor: a running SteamVR reads it
  // until it stops. It is in RAM and gone after a reboot.
}

bool hook_installed() { return file_exists(dropin_file()) && access((hook_dir() + "/vrdevice_path").c_str(), X_OK) == 0; }

bool steamvr_uses_hook() {
  DIR* d = opendir("/proc");
  if (!d) return false;
  const std::string want = "PATH=" + hook_dir() + ":";
  bool found = false;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    const std::string p = std::string("/proc/") + e->d_name;
    std::string comm;
    if (!read_text_file(p + "/comm", comm) || comm != "vrserver\n") continue;
    std::ifstream f(p + "/environ", std::ios::binary);
    std::string var;
    while (std::getline(f, var, '\0'))
      if (var.rfind(want, 0) == 0) found = true;
    if (found) break;
  }
  closedir(d);
  return found;
}

std::string real_sensor_path() {
  char buf[4096];
  const ssize_t n = readlink(link_path().c_str(), buf, sizeof(buf) - 1);
  if (n > 0) {
    buf[n] = 0;
    if (file_exists(buf)) return buf;
  }
  // As the system's vrdevice_path finds it: the first IIO device with a proximity channel.
  const std::string base = "/sys/bus/iio/devices";
  DIR* d = opendir(base.c_str());
  if (!d) return "";
  std::string found;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    const std::string p = base + "/" + e->d_name + "/in_proximity_raw";
    if (access(p.c_str(), R_OK) == 0 && (found.empty() || p < found)) found = p;
  }
  closedir(d);
  return found;
}

bool show_worn(bool worn) {
  const std::string link = link_path();
  const std::string tmp = link + ".tmp-frameawake";
  std::remove(tmp.c_str());
  if (worn) {
    if (!write_text_file_atomic(tmp, kNearValue)) return false;
  } else {
    const std::string real = real_sensor_path();
    if (real.empty()) return false;
    if (symlink(real.c_str(), tmp.c_str()) != 0) return false;
  }
  // One rename: the driver reads either the old or the new one, never nothing.
  if (std::rename(tmp.c_str(), link.c_str()) != 0) {
    std::remove(tmp.c_str());
    return false;
  }
  return true;
}

double read_far() {
  double far = kDefaultFar;
  FILE* p = popen((std::string(kEeprom) + " get prox_far 2>/dev/null").c_str(), "r");
  if (!p) return far;
  char line[256];
  while (std::fgets(line, sizeof(line), p)) {
    const char* at = std::strstr(line, "prox_far:");
    if (!at) continue;
    const double v = std::strtod(at + 9, nullptr);
    if (v > 0 && v < 10000) far = v;
  }
  pclose(p);
  return far;
}

bool watcher_running() { return autostart::lock_held("frameawake", "presence.lock"); }

void start_watcher(const std::string& exe) {
  if (watcher_running()) return;
  sh("systemctl --user reset-failed " + std::string(kUnit));
  sh("systemd-run --user --collect --quiet --unit=" + std::string(kUnit) +
     " '--description=FrameAwake: what SteamVR sees from the presence sensor' '" + exe + "' presence");
  for (int i = 0; i < 20 && !watcher_running(); ++i) usleep(100 * 1000);
}

void stop_watcher() {
  if (watcher_running()) sh("systemctl --user stop " + std::string(kUnit));
  for (int i = 0; i < 30 && watcher_running(); ++i) usleep(100 * 1000);
  // Also when the watcher was killed: SteamVR must see the real sensor again.
  show_worn(false);
  std::remove(state_file().c_str());
}

State read_state() {
  State s;
  s.running = watcher_running();
  if (!s.running) return s;
  std::string t;
  if (!read_text_file(state_file(), t)) return s;
  const nlohmann::json j = nlohmann::json::parse(t, nullptr, false);
  if (!j.is_object()) return s;
  s.headset_on = j.value("headset_on", false);
  s.worn_for_steamvr = j.value("worn_for_steamvr", false);
  s.off_for_s = j.value("off_for_seconds", 0.0);
  return s;
}

int run_watcher() {
  if (!autostart::take_lock("frameawake", "presence.lock")) return 0;
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGTERM);
  sigaddset(&set, SIGINT);
  sigaddset(&set, SIGHUP);
  sigprocmask(SIG_BLOCK, &set, nullptr);

  const std::string sensor = real_sensor_path();
  if (sensor.empty()) {
    std::fprintf(stderr, "[frameawake] no presence sensor found\n");
    return 1;
  }
  const double far = read_far();
  std::fprintf(stderr, "[frameawake] presence sensor %s, near at %.0f\n", sensor.c_str(), far);

  PresenceTimer timer(far);
  Config cfg = load_config();
  double next_config = 0, next_state = 0;
  int shown = -1;  // what the link shows now: -1 unknown, 0 real, 1 worn
  bool last_on = true;
  const timespec tick{0, 250 * 1000 * 1000};
  for (;;) {
    const double t = now_s();
    if (t >= next_config) {  // the window and the API change config.json
      cfg = load_config();
      next_config = t + 1.0;
      if (!cfg.enabled) break;
    }
    double raw = 0;
    const bool got = read_number(sensor, &raw);
    // Cannot read the sensor: let SteamVR see whatever it reads itself.
    const bool worn = got && timer.update(raw, t, cfg.timeout_min);
    if (int(worn) != shown && show_worn(worn)) shown = int(worn);
    if (t >= next_state || timer.headset_on() != last_on) {
      last_on = timer.headset_on();
      nlohmann::json j;
      j["headset_on"] = timer.headset_on();
      j["worn_for_steamvr"] = worn;
      j["off_for_seconds"] = std::floor(timer.off_for(t));
      j["sensor"] = got ? raw : -1.0;
      write_text_file_atomic(state_file(), j.dump() + "\n");
      next_state = t + 1.0;
    }
    if (sigtimedwait(&set, nullptr, &tick) > 0) break;
  }
  show_worn(false);
  std::remove(state_file().c_str());
  return 0;
}

}  // namespace presence
}  // namespace fa
