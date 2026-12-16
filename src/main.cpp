// frameawake: the FrameAwake window and its command-line API.
//
//   frameawake                          open the window
//   frameawake status                   current state (JSON)
//   frameawake enable | disable | toggle
//   frameawake set timeout <minutes|never>
//   frameawake apply                    re-apply the saved config
//   frameawake release                  SteamVR sees the real sensor again, keep the config (window closed)
//   frameawake restore                  the same, remove the hook and forget FrameAwake's state
//   frameawake restart-steamvr          restart SteamVR (it reads the sensor through FrameAwake after it)
//   frameawake presence                 the watcher (runs in frameawake-presence.service)
//   frameawake update [--install]       check GitHub for a newer build / install it
//   frameawake rollback                 go back to the version before the last update
//   frameawake autostart on|off         start with the headset (keeps the settings while SteamVR runs)
//   frameawake service                  what autostart runs (until SteamVR stops)
//   frameawake --snapshot out.png [page]
//
// Every API command prints one JSON object on stdout (see status_json) and
// exits 0, or prints {"ok":false,"error":...} and exits 1 (2: bad usage).

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <limits.h>
#include <unistd.h>

#include "autostart.h"
#include "core.h"
#include "presence.h"

int run_panel();                                    // panel/main_panel.cpp
int run_snapshot(const std::string& out, int page);  // panel/main_panel.cpp

namespace {

void print_json(const nlohmann::json& j, bool pretty) {
  const std::string s = pretty ? j.dump(2) : j.dump();
  std::fwrite(s.data(), 1, s.size(), stdout);
  std::fputc('\n', stdout);
  std::fflush(stdout);
}

int fail(const std::string& msg, bool pretty, int code = 1) {
  print_json({{"ok", false}, {"error", msg}}, pretty);
  return code;
}

int usage() {
  std::fputs(
      "FrameAwake: the Steam Frame stays on when you take it off, also while streaming from a PC.\n"
      "\n"
      "  frameawake                           open the window\n"
      "  frameawake status                    current state as JSON\n"
      "  frameawake enable | disable | toggle\n"
      "  frameawake set timeout <minutes|never>\n"
      "                                       SteamVR sees the headset worn this long after it\n"
      "                                       is taken off (1-1440 minutes, or never)\n"
      "  frameawake apply                     re-apply the saved settings\n"
      "  frameawake release                   SteamVR sees the real sensor again, keep the settings\n"
      "  frameawake restore                   the same, and forget FrameAwake's state\n"
      "  frameawake restart-steamvr           restart SteamVR (needed once after the first enable)\n"
      "  frameawake update [--install]        check GitHub for a newer build, or install it\n"
      "  frameawake rollback                  go back to the version before the last update\n"
      "  frameawake autostart on|off          start with the headset: the settings stay active\n"
      "                                       while SteamVR runs, also with the window closed\n"
      "  frameawake version\n"
      "\n"
      "Add --pretty for indented JSON. Exit code 0 on success, 1 on error, 2 on bad usage.\n",
      stderr);
  return 2;
}

std::string self_dir();

// On: our vrdevice_path for SteamVR and the watcher. Off: SteamVR sees the
// real sensor (the hook stays: switching on again needs no SteamVR restart).
bool sync_presence(const fa::Config& c, std::string* err) {
  if (!c.enabled) {
    fa::presence::stop_watcher();
    return true;
  }
  if (!fa::presence::install_hook(err)) return false;
  fa::presence::start_watcher(self_dir() + "/frameawake");
  return true;
}

int change(const fa::Config& c, bool pretty) {
  auto be = fa::open_backend();
  std::string err;
  if (!fa::apply(c, *be, &err) || !sync_presence(fa::load_config(), &err)) return fail(err, pretty);
  print_json(fa::status_json(fa::status(*be)), pretty);
  return 0;
}

bool parse_timeout(const std::string& s, int* minutes) {
  if (s == "never" || s == "0") {
    *minutes = 0;
    return true;
  }
  char* end = nullptr;
  const long v = std::strtol(s.c_str(), &end, 10);
  if (!end || *end || v < 1 || v > fa::kMaxMinutes) return false;
  *minutes = int(v);
  return true;
}

std::string self_dir() {
  char buf[PATH_MAX];
  const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n <= 0) return ".";
  buf[n] = 0;
  std::string p(buf);
  return p.substr(0, p.rfind('/'));
}

// Runs ARGS in a scope of its own (systemd-run --scope), out of the window's: the window runs as a transient
// service, and when the installer closes it, systemd stops everything left in that service, the updater and
// installer too (they died before installing, and the window stayed closed). Plain exec without systemd-run.
// (The same as in FrameHands.)
[[noreturn]] void exec_detached(std::vector<std::string> a) {
  std::vector<std::string> sd = {"systemd-run", "--user", "--scope", "--collect", "--quiet", "--"};
  sd.insert(sd.end(), a.begin(), a.end());
  for (auto* list : {&sd, &a}) {
    std::vector<char*> argv;
    for (std::string& s : *list) argv.push_back(s.data());
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
  }
  std::fprintf(stderr, "cannot run %s\n", a[0].c_str());
  std::_Exit(127);
}

// Hands over to update.sh (exec, so that the installer's "stop the window"
// does not stop this process too).
int update(bool install, bool pretty) {
  const std::string dir = self_dir();
  const std::string script = dir + "/update.sh";
  if (access(script.c_str(), R_OK) != 0) return fail("update.sh not found next to frameawake", pretty);
  std::vector<std::string> a = {"bash",       script,           "--repo",   fa::kRepo,
                                "--current",  fa::kVersion,     "--asset",  "frameawake-aarch64.tar.gz",
                                "--dir",      "frameawake",     "--mode",   install ? "install" : "check"};
  if (install) {
    a.insert(a.end(), {"--stop", "frameawake", "--restart", dir + "/frameawake"});
  }
  if (install) exec_detached(a);
  std::vector<char*> argv;
  for (std::string& s : a) argv.push_back(s.data());
  argv.push_back(nullptr);
  execvp("bash", argv.data());
  return fail("cannot run bash", pretty);
}

// Goes back to the version kept in app.previous/ (install.sh --rollback, exec
// for the same reason as update) and opens the window again.
int rollback(bool pretty) {
  const std::string script = self_dir() + "/install.sh";
  if (access(script.c_str(), R_OK) != 0) return fail("install.sh not found next to frameawake", pretty);
  (void)pretty;
  exec_detached({"bash", script, "--rollback", "--restart"});
}

// Runs while SteamVR runs (started by the autostart unit): applies the saved
// settings, opens the window on the headset, and puts SteamVR back when it
// stops, unless the window is still open.
int service() {
  if (!autostart::take_lock("frameawake", "service.lock")) return 0;
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGTERM);
  sigaddset(&set, SIGINT);
  sigaddset(&set, SIGHUP);
  sigprocmask(SIG_BLOCK, &set, nullptr);
  {
    auto be = fa::open_backend();
    std::string err;
    if (!fa::apply(fa::load_config(), *be, &err) || !sync_presence(fa::load_config(), &err))
      std::fprintf(stderr, "[frameawake] %s\n", err.c_str());
  }
  autostart::open_window("frameawake", self_dir() + "/frameawake");
  int sig = 0;
  sigwait(&set, &sig);
  if (!autostart::lock_held("frameawake", "panel.lock")) {
    fa::presence::stop_watcher();
    auto be = fa::open_backend();
    std::string err;
    if (!fa::release(*be, &err)) std::fprintf(stderr, "[frameawake] %s\n", err.c_str());
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  autostart::use_main_session();
  bool pretty = false, install = false;
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--pretty") == 0)
      pretty = true;
    else if (std::strcmp(argv[i], "--install") == 0)
      install = true;
    else
      args.emplace_back(argv[i]);
  }

  if (args.empty() || args[0] == "panel") return run_panel();
  const std::string& cmd = args[0];

  if (cmd == "--snapshot" && args.size() >= 2) return run_snapshot(args[1], args.size() >= 3 ? std::atoi(args[2].c_str()) : 0);
  if (cmd == "help" || cmd == "--help" || cmd == "-h") return usage();
  if (cmd == "version" || cmd == "--version") {
    print_json({{"ok", true}, {"name", "FrameAwake"}, {"version", fa::kVersion}, {"commit", fa::kCommit},
                {"repository", fa::kRepo}},
               pretty);
    return 0;
  }
  if (cmd == "update") return update(install, pretty);
  if (cmd == "rollback") return rollback(pretty);
  if (cmd == "service") return service();
  if (cmd == "presence") return fa::presence::run_watcher();
  if (cmd == "restart-steamvr") {
    if (std::system("systemctl --user restart --no-block steamvr.service >/dev/null 2>&1") != 0)
      return fail("could not restart SteamVR", pretty);
    print_json({{"ok", true}, {"restarting", true}}, pretty);
    return 0;
  }
  if (cmd == "autostart") {
    if (args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
      std::string err;
      if (!autostart::set("frameawake", "FrameAwake: keep the headset awake while SteamVR runs",
                          self_dir() + "/frameawake service", args[1] == "on", &err))
        return fail(err, pretty);
    } else if (args.size() != 1) {
      return fail("usage: frameawake autostart [on|off]", pretty, 2);
    }
    auto be = fa::open_backend();
    print_json(fa::status_json(fa::status(*be)), pretty);
    return 0;
  }
  if (cmd == "status") {
    auto be = fa::open_backend();
    print_json(fa::status_json(fa::status(*be)), pretty);
    return 0;
  }

  fa::Config c = fa::load_config();
  if (cmd == "enable") {
    c.enabled = true;
    return change(c, pretty);
  }
  if (cmd == "disable") {
    c.enabled = false;
    return change(c, pretty);
  }
  if (cmd == "toggle") {
    c.enabled = !c.enabled;
    return change(c, pretty);
  }
  if (cmd == "apply") return change(c, pretty);
  if (cmd == "set") {
    if (args.size() == 3 && args[1] == "timeout") {
      if (!parse_timeout(args[2], &c.timeout_min))
        return fail("timeout must be 1-" + std::to_string(fa::kMaxMinutes) + " minutes or never", pretty, 2);
      return change(c, pretty);
    }
    return fail("usage: frameawake set timeout <minutes|never>", pretty, 2);
  }
  if (cmd == "release" || cmd == "restore") {
    fa::presence::stop_watcher();
    if (cmd == "restore") fa::presence::remove_hook();
    auto be = fa::open_backend();
    std::string err;
    if (!(cmd == "release" ? fa::release(*be, &err) : fa::restore_all(*be, &err))) return fail(err, pretty);
    print_json(fa::status_json(fa::status(*be)), pretty);
    return 0;
  }
  return fail("unknown command: " + cmd + " (see frameawake help)", pretty, 2);
}
