// FrameAwake core: the saved choice, and SteamVR's power settings.
//
// FrameAwake keeps the headset awake by what SteamVR sees from the presence
// sensor (presence.h), so SteamVR, and a PC streaming from the headset, keep
// their own power settings. FrameAwake 1.0 and older changed two of them
// instead; they are put back exactly as they were (original.json):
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
constexpr int kMaxMinutes = 24 * 60;

// What the user wants. Stored in ~/.local/share/frameawake/user/config.json.
struct Config {
  bool enabled = false;
  int timeout_min = 0;  // minutes the headset stays on after it is taken off; 0 = always
};

// SteamVR's values before FrameAwake 1.0 or older changed them, to put back exactly.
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
  bool hook_installed = false;         // SteamVR reads the sensor through FrameAwake from its next start
  bool steamvr_uses_hook = false;      // ... and the running SteamVR does
  bool needs_steamvr_restart = false;  // on, but the running SteamVR started before the hook
  bool active = false;                 // the watcher runs: FrameAwake decides what SteamVR sees
  bool headset_on = false;             // the real sensor (while active)
  bool worn_for_steamvr = false;       // what SteamVR sees now (while active)
  double off_for_s = 0;                // how long the headset has been off (while active)
  bool legacy_settings = false;        // power settings of FrameAwake 1.0 still in SteamVR
  double timeout_s = kDefaultTimeout;  // SteamVR's own power settings, now
  bool pause = kDefaultPause;
  bool in_sync = true;                 // everything matches cfg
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

// Reads what the settings file holds for our two keys (tests write original.json from it).
Original read_original_from_file(const std::string& vrsettings);

// Saves `c`, and puts back SteamVR power settings an older FrameAwake changed.
// On error returns false and leaves the saved config as it was. The watcher
// (presence.h) is started and stopped by the caller.
bool apply(const Config& c, Backend& be, std::string* err);
// Puts back SteamVR power settings an older FrameAwake changed; keeps the config.
bool release(Backend& be, std::string* err);
// The same, and forgets FrameAwake's state (config too).
bool restore_all(Backend& be, std::string* err);

Status status(Backend& be);
nlohmann::json status_json(const Status& s);

}  // namespace fa
