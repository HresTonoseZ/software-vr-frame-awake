// frameawake: the FrameAwake window and its command-line API.
//
//   frameawake                          open the window
//   frameawake status                   current state (JSON)
//   frameawake enable | disable | toggle
//   frameawake set timeout <minutes|never>
//   frameawake apply                    re-apply the saved config
//   frameawake restore                  put SteamVR back and forget FrameAwake's state
//   frameawake --snapshot out.png [page]
//
// Every API command prints one JSON object on stdout (see status_json) and
// exits 0, or prints {"ok":false,"error":...} and exits 1 (2: bad usage).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core.h"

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
      "FrameAwake: the Steam Frame stays on when you take it off.\n"
      "\n"
      "  frameawake                           open the window\n"
      "  frameawake status                    current state as JSON\n"
      "  frameawake enable | disable | toggle\n"
      "  frameawake set timeout <minutes|never>\n"
      "                                       screens turn off this long after the headset\n"
      "                                       is taken off (1-1440 minutes, or never)\n"
      "  frameawake apply                     re-apply the saved settings\n"
      "  frameawake restore                   put SteamVR back and forget FrameAwake's state\n"
      "  frameawake version\n"
      "\n"
      "Add --pretty for indented JSON. Exit code 0 on success, 1 on error, 2 on bad usage.\n",
      stderr);
  return 2;
}

// Runs a config change and prints the resulting status.
int change(const fa::Config& c, bool pretty) {
  auto be = fa::open_backend();
  std::string err;
  if (!fa::apply(c, *be, &err)) return fail(err, pretty);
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

}  // namespace

int main(int argc, char** argv) {
  bool pretty = false;
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--pretty") == 0)
      pretty = true;
    else
      args.emplace_back(argv[i]);
  }

  if (args.empty() || args[0] == "panel") return run_panel();
  const std::string& cmd = args[0];

  if (cmd == "--snapshot" && args.size() >= 2) return run_snapshot(args[1], args.size() >= 3 ? std::atoi(args[2].c_str()) : 0);
  if (cmd == "help" || cmd == "--help" || cmd == "-h") return usage();
  if (cmd == "version" || cmd == "--version") {
    print_json({{"ok", true}, {"name", "FrameAwake"}, {"version", fa::kVersion}}, pretty);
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
  if (cmd == "restore") {
    auto be = fa::open_backend();
    std::string err;
    if (!fa::restore_all(*be, &err)) return fail(err, pretty);
    print_json(fa::status_json(fa::status(*be)), pretty);
    return 0;
  }
  return fail("unknown command: " + cmd + " (see frameawake help)", pretty, 2);
}
