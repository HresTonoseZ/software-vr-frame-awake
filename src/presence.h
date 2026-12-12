// What SteamVR sees from the presence sensor.
//
// SteamVR's headset driver asks `vrdevice_path prox_sensor` once, when SteamVR
// starts, for the file to read the sensor from, then reads that file all the
// time. FrameAwake puts its own `vrdevice_path` first in SteamVR's PATH (a
// drop-in for steamvr.service), which answers with FrameAwake's link
// ($XDG_RUNTIME_DIR/frameawake-proximity) and passes every other question to
// the system's script.
//
// The link points at the real sensor, so SteamVR behaves exactly as without
// FrameAwake, except while the watcher (`frameawake presence`) replaces it with
// a file that reads "near": then SteamVR, and a PC streaming from the headset,
// see the headset worn. The watcher reads the real sensor itself and lets
// SteamVR see it again once the headset has been off for the chosen time;
// SteamVR then turns the screens off in its own way.
#pragma once

#include <string>

namespace fa {

// Decides what SteamVR should see, from the real sensor readings.
class PresenceTimer {
 public:
  // `far`: readings at or above it mean "near" (the driver's prox_far).
  explicit PresenceTimer(double far) : far_(far) {}
  // One reading every ~0.25 s. Returns true while SteamVR should see the
  // headset worn. timeout_min 0 = always.
  bool update(double raw, double now_s, int timeout_min);
  bool headset_on() const { return on_; }
  double off_for(double now_s) const { return on_ ? 0.0 : now_s - off_since_; }

  static constexpr int kSamples = 2;  // readings in a row before on/off changes

 private:
  double far_;
  bool on_ = true;  // starts as worn: a headset already off gets the full time
  int near_run_ = 0, far_run_ = 0;
  double off_since_ = 0;
};

namespace presence {

constexpr double kDefaultFar = 14.0;     // Steam Frame prox_far, if the EEPROM cannot be read
constexpr const char* kNearValue = "1000.000000000\n";

std::string hook_dir();      // ~/.local/share/frameawake/presence (our vrdevice_path)
std::string dropin_file();   // ~/.config/systemd/user/steamvr.service.d/frameawake-presence.conf
std::string link_path();     // $XDG_RUNTIME_DIR/frameawake-proximity
std::string state_file();    // $XDG_RUNTIME_DIR/frameawake/presence.json (written by the watcher)

// Writes our vrdevice_path and the drop-in (systemd reloads if they changed).
// SteamVR uses them from its next start.
bool install_hook(std::string* err);
// Lets SteamVR see the real sensor and removes the drop-in and our script.
void remove_hook();
bool hook_installed();
// The running SteamVR was started with our vrdevice_path in its PATH.
bool steamvr_uses_hook();

// The real sensor file (/sys/bus/iio/devices/.../in_proximity_raw), "" if none.
std::string real_sensor_path();
// Points the link at the real sensor (false) or at a file that reads "near" (true).
bool show_worn(bool worn);
double read_far();  // prox_far from the EEPROM

// The watcher: runs in its own systemd unit (frameawake-presence.service).
bool watcher_running();
void start_watcher(const std::string& exe);  // no-op if it runs
void stop_watcher();                         // waits; the link is back on the real sensor
int run_watcher();                           // `frameawake presence`

// What the watcher last wrote (all false/0 when it does not run).
struct State {
  bool running = false;
  bool headset_on = false;
  bool worn_for_steamvr = false;
  double off_for_s = 0;
};
State read_state();

}  // namespace presence
}  // namespace fa
