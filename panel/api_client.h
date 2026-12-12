// The window talks to FrameAwake only through its own command-line API
// (frameawake status / enable / set timeout ...), on a worker thread so the UI
// never waits on SteamVR. Other programs use exactly the same commands.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct UiStatus {
  bool valid = false;  // got an answer from the API at least once
  bool enabled = false;
  int timeout_min = 0;  // 0 = never
  bool steamvr = false;
  bool in_sync = true;
  bool needs_restart = false;     // on, but SteamVR must restart once to read the sensor through FrameAwake
  bool headset_on = false;        // the real sensor (while active)
  bool worn_for_steamvr = false;  // what SteamVR sees (while active)
  double off_for_s = 0;           // how long the headset has been off (while active)
  std::string settings_file;
  bool active = false;
  bool autostart = false;
  std::string json;   // last answer, pretty-printed
  std::string error;  // last command's error, empty if it worked
};

// Answer of `frameawake update` (check for a newer build on GitHub).
struct UpdateInfo {
  enum class State { Idle, Checking, Done } state = State::Idle;
  bool ok = false;
  bool available = false;
  std::string current, latest, error;
};

class ApiClient {
 public:
  explicit ApiClient(std::string exe);
  ~ApiClient();

  void stop();                                  // finishes the running command, stops the worker
  void start();                                 // starts the worker (polls status every few seconds)
  void run(const std::vector<std::string>& args);  // queue a command
  void refresh_now();                           // blocking status (snapshots)
  void run_now(const std::vector<std::string>& args);  // blocking command (on exit)
  void check_update();                          // queue `update` (check only)
  UiStatus status();
  UpdateInfo update_info();
  unsigned generation() const { return gen_.load(); }  // bumps on every new answer
  bool busy();

 private:
  void loop();
  void exec(const std::vector<std::string>& args);

  std::string exe_;
  std::thread thread_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::vector<std::string>> queue_;
  bool stop_ = false;
  bool running_cmd_ = false;
  UiStatus status_;
  UpdateInfo update_;
  std::atomic<unsigned> gen_{0};
};
