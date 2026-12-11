// Core tests against the file backend, in a throwaway HOME.

#include <cstdio>
#include <cstdlib>
#include <string>

#include <unistd.h>

#include "core.h"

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
  unsetenv("XDG_DATA_HOME");  // settings go to $HOME/.local/share/frameawake/user
  // Steam Frame layout: SteamVR's config folder listed in openvrpaths.vrpath.
  fa::write_text_file_atomic(home + "/.config/openvr/openvrpaths.vrpath",
                             "{\"config\":[\"" + home + "/.config/openvr/config\"],\"version\":1}\n");
  fa::make_dirs(home + "/.config/openvr/config");
  return home;
}

void test_roundtrip(const std::string& initial) {
  const std::string home = make_home();
  const std::string vrs = home + "/.config/openvr/config/steamvr.vrsettings";
  if (!initial.empty()) fa::write_text_file_atomic(vrs, initial);
  CHECK(fa::vrsettings_path() == vrs);
  const ojson before = initial.empty() ? ojson() : ojson::parse(initial);

  auto be = fa::open_file_backend(vrs);
  std::string err;

  // Enable with "never".
  fa::Config c;
  c.enabled = true;
  CHECK(fa::apply(c, *be, &err));
  ojson j = read_json(vrs);
  CHECK(j["power"]["turnOffScreensTimeout"].get<double>() == fa::kNeverSeconds);
  CHECK(j["power"]["pauseCompositorOnStandby"].get<bool>() == false);
  CHECK(fa::file_exists(fa::original_file()));
  CHECK(fa::status(*be).in_sync);

  // Release (window closed): SteamVR back as before, the switch stays on; apply brings it back.
  CHECK(fa::release(*be, &err));
  if (initial.empty())
    CHECK(!fa::file_exists(vrs));
  else
    CHECK(read_json(vrs) == before);
  CHECK(fa::load_config().enabled);
  CHECK(!fa::status(*be).active);
  CHECK(!fa::status(*be).in_sync);
  CHECK(fa::apply(fa::load_config(), *be, &err));
  CHECK(fa::status(*be).active && fa::status(*be).in_sync);

  // Change the timeout while enabled; the original stays the first one.
  c.timeout_min = 10;
  CHECK(fa::apply(c, *be, &err));
  j = read_json(vrs);
  CHECK(j["power"]["turnOffScreensTimeout"].get<double>() == 600.0);
  CHECK(fa::load_config().timeout_min == 10);
  CHECK(fa::load_config().enabled);

  // Disable: back exactly as before, timeout choice kept for next time.
  c.enabled = false;
  CHECK(fa::apply(c, *be, &err));
  if (initial.empty())
    CHECK(!fa::file_exists(vrs));
  else
    CHECK(read_json(vrs) == before);
  CHECK(!fa::file_exists(fa::original_file()));
  CHECK(fa::load_config().timeout_min == 10);
  CHECK(fa::status(*be).in_sync);

  // Enable again, then restore_all forgets everything.
  c.enabled = true;
  CHECK(fa::apply(c, *be, &err));
  CHECK(fa::restore_all(*be, &err));
  if (!initial.empty())
    CHECK(read_json(vrs) == before);
  else
    CHECK(!fa::file_exists(vrs));
  CHECK(!fa::file_exists(fa::config_file()));
  CHECK(!fa::file_exists(fa::original_file()));

  std::string cmd = "rm -rf '" + home + "'";
  CHECK(std::system(cmd.c_str()) == 0);
}

}  // namespace

int main() {
  test_roundtrip("{\"steamvr\":{\"x\":1}}\n");                                         // keys absent
  test_roundtrip("{\"power\":{\"turnOffScreensTimeout\":30,\"other\":true},\"a\":2}\n");  // timeout present
  test_roundtrip("{\"power\":{\"pauseCompositorOnStandby\":true}}\n");                  // pause present
  test_roundtrip("");                                                                     // no file
  if (g_failed) {
    std::fprintf(stderr, "%d check(s) failed\n", g_failed);
    return 1;
  }
  std::printf("all core tests passed\n");
  return 0;
}
