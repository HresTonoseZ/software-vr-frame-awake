// FrameAwake core: keeps the Steam Frame from going to standby when it is
// taken off, by changing two SteamVR power settings, and puts them back.
//
//   power.turnOffScreensTimeout     seconds from "headset off" to standby (SteamVR default 5)
//   power.pauseCompositorOnStandby  pause the image in standby (default true)
//
// While SteamVR runs the settings are changed live through IVRSettings (no
// restart); otherwise steamvr.vrsettings is edited and SteamVR reads it on start.
#pragma once

#include <memory>
#include <string>

#include <nlohmann/json.hpp>

namespace fa {

#ifndef FRAMEAWAKE_VERSION
#define FRAMEAWAKE_VERSION "0.0.0"
#endif
#ifndef FRAMEAWAKE_COMMIT
#define FRAMEAWAKE_COMMIT ""
#endif
#ifndef FRAMEAWAKE_REPO
#define FRAMEAWAKE_REPO ""
#endif
constexpr const char* kVersion = FRAMEAWAKE_VERSION;  // project(VERSION) in CMakeLists.txt
constexpr const char* kCommit = FRAMEAWAKE_COMMIT;  // source commit of this build (CI)
constexpr const char* kRepo = FRAMEAWAKE_REPO;      // owner/name on GitHub
constexpr const char* kSection = "power";
constexpr const char* kTimeoutKey = "turnOffScreensTimeout";
constexpr const char* kPauseKey = "pauseCompositorOnStandby";
constexpr double kDefaultTimeout = 5.0;      // SteamVR's own defaults
constexpr bool kDefaultPause = true;
constexpr double kNeverSeconds = 31536000.0;  // "never": one year
constexpr int kMaxMinutes = 24 * 60;

// What the user wants. Stored in ~/.local/share/frameawake/user/config.json.
struct Config {
  bool enabled = false;
  int timeout_min = 0;  // 0 = never turn the screens off
};

// SteamVR's values before FrameAwake changed them, to put back exactly.
struct Original {
  bool file_existed = true;
  bool timeout_present = false;
  double timeout = kDefaultTimeout;
  bool pause_present = false;
  bool pause = kDefaultPause;
};

struct Status {
  Config cfg;
  bool steamvr_running = false;
  bool active = false;                 // FrameAwake's values are in SteamVR now
  double timeout_s = kDefaultTimeout;  // what SteamVR uses now
  bool pause = kDefaultPause;
  bool in_sync = true;                 // SteamVR matches cfg
  std::string settings_file;
};

// Paths.
std::string data_dir();        // ~/.local/share/frameawake
std::string program_dir();     // .../frameawake/app (replaced as a whole on update)
std::string config_dir();      // .../frameawake/user (settings, survive updates)
std::string config_file();     // .../config.json
std::string original_file();   // .../original.json (exists only while FrameAwake holds changes)
std::string vrsettings_path(); // SteamVR's steamvr.vrsettings, found via openvrpaths.vrpath

// Files.
bool read_text_file(const std::string& path, std::string& out);
bool write_text_file_atomic(const std::string& path, const std::string& text);
bool make_dirs(const std::string& path);
bool file_exists(const std::string& path);

Config load_config();
bool save_config(const Config& c);
double target_timeout_s(const Config& c);

// Where SteamVR settings are written: live (SteamVR running) or the file.
class Backend {
 public:
  virtual ~Backend() = default;
  virtual bool live() const = 0;
  virtual bool set_float(const char* key, double v, std::string* err) = 0;
  virtual bool set_bool(const char* key, bool v, std::string* err) = 0;
  virtual bool remove(const char* key, std::string* err) = 0;
  // Effective values (defaults when the key is not set).
  virtual void get(double* timeout_s, bool* pause) = 0;
};

// Live backend when SteamVR is running (never starts it), file backend otherwise.
// `allow_live` false forces the file backend (tests, uninstall with SteamVR stopped).
std::unique_ptr<Backend> open_backend(bool allow_live = true);
std::unique_ptr<Backend> open_file_backend(const std::string& vrsettings);

// Reads what the settings file holds for our two keys (for Original).
Original read_original_from_file(const std::string& vrsettings);

// Makes SteamVR match `c` and saves `c`. On error returns false and leaves the
// saved config as it was.
bool apply(const Config& c, Backend& be, std::string* err);
// Puts SteamVR back as it was but keeps the config (the window does this when
// it closes; `apply` brings the values back).
bool release(Backend& be, std::string* err);
// Puts SteamVR back as it was and forgets FrameAwake's state (config too).
bool restore_all(Backend& be, std::string* err);

Status status(Backend& be);
nlohmann::json status_json(const Status& s);

}  // namespace fa
