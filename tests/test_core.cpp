// Core tests: config and the put-back of FrameAwake 1.0's power settings
// against the file backend in a throwaway HOME, and the presence timer.

#include <cstdio>
#include <cstdlib>
#include <string>

#include <unistd.h>

#include "core.h"
#include "presence.h"

namespace {

int g_failed = 0;

#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failed;                                                      \
    }                                                                  \
  } while (0)

using ojson = nlohmann::ordered_json;

ojson read_json(const std::string& p) {
  std::string t;
  if (!fa::read_text_file(p, t)) return ojson();
  return ojson::parse(t, nullptr, false);
}

std::string make_home() {
  char tmpl[] = "/tmp/frameawake-test-XXXXXX";
  const char* d = mkdtemp(tmpl);
  std::string home = d ? d : "/tmp/frameawake-test";
  setenv("HOME", home.c_str(), 1);
  setenv("XDG_CONFIG_HOME", (home + "/.config").c_str(), 1);
  setenv("XDG_RUNTIME_DIR", (home + "/run").c_str(), 1);
  unsetenv("XDG_DATA_HOME");  // settings go to $HOME/.local/share/frameawake/user
  // Steam Frame layout: SteamVR's config folder listed in openvrpaths.vrpath.
  fa::write_text_file_atomic(home + "/.config/openvr/openvrpaths.vrpath",
                             "{\"config\":[\"" + home + "/.config/openvr/config\"],\"version\":1}\n");
  fa::make_dirs(home + "/.config/openvr/config");
  fa::make_dirs(home + "/run");
  return home;
}

// What FrameAwake 1.0 left behind while it was on: its values in SteamVR and
// SteamVR's own ones in original.json.
void write_legacy_state(const std::string& vrs, const std::string& initial) {
  const fa::Original o = fa::read_original_from_file(vrs);
  ojson orig;
  orig["settings_file"] = vrs;
  orig["file_existed"] = !initial.empty();
  orig["turnOffScreensTimeout"] =
      o.timeout_present ? ojson{{"present", true}, {"value", o.timeout}} : ojson{{"present", false}};
  orig["pauseCompositorOnStandby"] =
      o.pause_present ? ojson{{"present", true}, {"value", o.pause}} : ojson{{"present", false}};
  fa::write_text_file_atomic(fa::original_file(), orig.dump(2) + "\n");
  ojson j = initial.empty() ? ojson::object() : ojson::parse(initial);
  j["power"]["turnOffScreensTimeout"] = 31536000.0;
  j["power"]["pauseCompositorOnStandby"] = false;
  fa::write_text_file_atomic(vrs, j.dump(3) + "\n");
}

void test_settings(const std::string& initial) {
  const std::string home = make_home();
  const std::string vrs = home + "/.config/openvr/config/steamvr.vrsettings";
  if (!initial.empty()) fa::write_text_file_atomic(vrs, initial);
  CHECK(fa::vrsettings_path() == vrs);
  const ojson before = initial.empty() ? ojson() : ojson::parse(initial);
  auto be = fa::open_file_backend(vrs);
  std::string err;
  auto unchanged = [&] {
    if (initial.empty()) return !fa::file_exists(vrs);
    return read_json(vrs) == before;
  };

  // Enabling no longer touches SteamVR's settings; only config.json changes.
  fa::Config c;
  c.enabled = true;
  c.timeout_min = 10;
  CHECK(fa::apply(c, *be, &err));
  CHECK(unchanged());
  CHECK(!fa::file_exists(fa::original_file()));
  CHECK(fa::load_config().enabled && fa::load_config().timeout_min == 10);
  c.timeout_min = 99999;  // clamped
  CHECK(fa::apply(c, *be, &err));
  CHECK(fa::load_config().timeout_min == fa::kMaxMinutes);

  // An update from 1.0 while it was on: apply puts SteamVR back exactly.
  write_legacy_state(vrs, initial);
  CHECK(fa::status(*be).legacy_settings);
  CHECK(!fa::status(*be).in_sync);
  CHECK(fa::apply(fa::load_config(), *be, &err));
  CHECK(unchanged());
  CHECK(!fa::file_exists(fa::original_file()));
  CHECK(fa::load_config().enabled);

  // release does the same and keeps the config.
  write_legacy_state(vrs, initial);
  CHECK(fa::release(*be, &err));
  CHECK(unchanged());
  CHECK(fa::load_config().enabled);

  // 1.0's "never" left without original.json: SteamVR's defaults come back.
  {
    ojson j = initial.empty() ? ojson::object() : ojson::parse(initial);
    j["power"]["turnOffScreensTimeout"] = 31536000.0;
    j["power"]["pauseCompositorOnStandby"] = false;
    fa::write_text_file_atomic(vrs, j.dump(3) + "\n");
    CHECK(fa::status(*be).legacy_settings);
    CHECK(fa::apply(fa::load_config(), *be, &err));
    ojson after = read_json(vrs);
    CHECK(!after.contains("power") || (!after["power"].contains("turnOffScreensTimeout") &&
                                       !after["power"].contains("pauseCompositorOnStandby")));
    CHECK(!fa::status(*be).legacy_settings);
    if (!initial.empty()) fa::write_text_file_atomic(vrs, initial);
    else std::remove(vrs.c_str());
  }
  // A timeout the user chose in SteamVR is left alone.
  {
    ojson j = initial.empty() ? ojson::object() : ojson::parse(initial);
    j["power"]["turnOffScreensTimeout"] = 600.0;
    j["power"]["pauseCompositorOnStandby"] = false;
    fa::write_text_file_atomic(vrs, j.dump(3) + "\n");
    const ojson mine = read_json(vrs);
    CHECK(fa::apply(fa::load_config(), *be, &err));
    CHECK(read_json(vrs) == mine);
    if (!initial.empty()) fa::write_text_file_atomic(vrs, initial);
    else std::remove(vrs.c_str());
  }

  // Off, no watcher, nothing left of 1.0: in sync.
  c.enabled = false;
  CHECK(fa::apply(c, *be, &err));
  CHECK(fa::status(*be).in_sync);
  CHECK(!fa::status(*be).active);
  CHECK(!fa::status(*be).needs_steamvr_restart);  // SteamVR not running (file backend)

  // restore_all puts back and forgets everything.
  write_legacy_state(vrs, initial);
  CHECK(fa::restore_all(*be, &err));
  CHECK(unchanged());
  CHECK(!fa::file_exists(fa::config_file()));
  CHECK(!fa::file_exists(fa::original_file()));

  std::string cmd = "rm -rf '" + home + "'";
  CHECK(std::system(cmd.c_str()) == 0);
}

// Feeds `n` readings of `raw`, 0.25 s apart, from *t on; returns the last answer.
bool feed(fa::PresenceTimer& p, double raw, int n, double* t, int timeout_min) {
  bool worn = false;
  for (int i = 0; i < n; ++i) {
    worn = p.update(raw, *t, timeout_min);
    *t += 0.25;
  }
  return worn;
}

void test_timer() {
  double t = 1000;
  {
    fa::PresenceTimer p(14);
    CHECK(feed(p, 30, 8, &t, 1));  // worn
    CHECK(p.headset_on());
    // One low reading (the sensor dips while worn) changes nothing.
    CHECK(feed(p, 0, 1, &t, 1));
    CHECK(p.headset_on());
    CHECK(feed(p, 30, 1, &t, 1));
    // Taken off: still worn for SteamVR until a minute has passed.
    CHECK(feed(p, 5, 2, &t, 1));
    CHECK(!p.headset_on());
    CHECK(feed(p, 5, 4 * 58, &t, 1));
    CHECK(!feed(p, 5, 4 * 3, &t, 1));  // > 60 s: SteamVR sees it off
    CHECK(p.off_for(t) >= 60.0);
    // One spike (a hand near the sensor) does not count as put on.
    CHECK(!feed(p, 40, 1, &t, 1));
    CHECK(!p.headset_on());
    // Put on again: worn at once, and the timer starts over next time.
    CHECK(feed(p, 25, 2, &t, 1));
    CHECK(p.headset_on());
    CHECK(feed(p, 5, 4 * 30, &t, 1));
  }
  {
    fa::PresenceTimer p(14);
    // Started with the headset already off: it gets the full time.
    CHECK(feed(p, 5, 4 * 50, &t, 1));
    CHECK(!feed(p, 5, 4 * 15, &t, 1));
  }
  {
    fa::PresenceTimer p(14);
    // "Never": always worn for SteamVR.
    CHECK(feed(p, 2, 4 * 60 * 30, &t, 0));
    CHECK(!p.headset_on());
  }
  {
    fa::PresenceTimer p(14);
    // At the threshold counts as near, as in the driver.
    CHECK(feed(p, 14, 4, &t, 1));
    CHECK(p.headset_on());
  }
}

void test_hook_files() {
  const std::string home = make_home();
  // Not a Steam Frame (no system vrdevice_path): refused, nothing written.
  std::string err;
  if (access("/usr/local/bin/vrdevice_path", X_OK) != 0) {
    CHECK(!fa::presence::install_hook(&err));
    CHECK(!err.empty());
    CHECK(!fa::file_exists(fa::presence::dropin_file()));
  }
  CHECK(fa::presence::link_path() == home + "/run/frameawake-proximity");
  CHECK(fa::presence::dropin_file() == home + "/.config/systemd/user/steamvr.service.d/frameawake-presence.conf");
  CHECK(!fa::presence::watcher_running());
  std::string cmd = "rm -rf '" + home + "'";
  CHECK(std::system(cmd.c_str()) == 0);
}

}  // namespace

int main() {
  test_settings("{\"steamvr\":{\"x\":1}}\n");                                         // keys absent
  test_settings("{\"power\":{\"turnOffScreensTimeout\":30,\"other\":true},\"a\":2}\n");  // timeout present
  test_settings("{\"power\":{\"pauseCompositorOnStandby\":true}}\n");                  // pause present
  test_settings("");                                                                     // no file
  test_timer();
  test_hook_files();
  if (g_failed) {
    std::fprintf(stderr, "%d check(s) failed\n", g_failed);
    return 1;
  }
  std::printf("all core tests passed\n");
  return 0;
}
