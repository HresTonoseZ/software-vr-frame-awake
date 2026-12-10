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
  double off_after_s = 5.0;
  bool in_sync = true;
  std::string settings_file;
  std::string json;   // last answer, pretty-printed
  std::string error;  // last command's error, empty if it worked
};

class ApiClient {
 public:
  explicit ApiClient(std::string exe);
  ~ApiClient();

  void start();                                 // starts the worker (polls status every few seconds)
  void run(const std::vector<std::string>& args);  // queue a command
  void refresh_now();                           // blocking status (snapshots)
  UiStatus status();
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
  std::atomic<unsigned> gen_{0};
};
