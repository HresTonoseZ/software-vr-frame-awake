// Live backend: changes SteamVR settings through IVRSettings while SteamVR runs.
// SteamVR applies them at once and saves them to steamvr.vrsettings itself.
// VRApplication_Background never starts SteamVR: if it is not running, the
// file backend is used instead.

#include <openvr.h>

#include "core.h"

namespace fa {

namespace {

std::string settings_error(vr::EVRSettingsError e) {
  const char* n = vr::VRSettings() ? vr::VRSettings()->GetSettingsErrorNameFromEnum(e) : nullptr;
  return std::string("SteamVR settings error: ") + (n ? n : std::to_string(int(e)).c_str());
}

class LiveBackend final : public Backend {
 public:
  ~LiveBackend() override { vr::VR_Shutdown(); }
  bool live() const override { return true; }

  bool set_float(const char* key, double v, std::string* err) override {
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    vr::VRSettings()->SetFloat(kSection, key, float(v), &e);
    return check(e, err);
  }
  bool set_bool(const char* key, bool v, std::string* err) override {
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    vr::VRSettings()->SetBool(kSection, key, v, &e);
    return check(e, err);
  }
  bool remove(const char* key, std::string* err) override {
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    vr::VRSettings()->RemoveKeyInSection(kSection, key, &e);
    return check(e, err);
  }
  void get(double* timeout_s, bool* pause) override {
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    const float t = vr::VRSettings()->GetFloat(kSection, kTimeoutKey, &e);
    *timeout_s = e == vr::VRSettingsError_None ? double(t) : kDefaultTimeout;
    e = vr::VRSettingsError_None;
    const bool p = vr::VRSettings()->GetBool(kSection, kPauseKey, &e);
    *pause = e == vr::VRSettingsError_None ? p : kDefaultPause;
  }

 private:
  static bool check(vr::EVRSettingsError e, std::string* err) {
    if (e == vr::VRSettingsError_None) return true;
    if (err) *err = settings_error(e);
    return false;
  }
};

}  // namespace

std::unique_ptr<Backend> open_backend(bool allow_live) {
  if (allow_live) {
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Background);
    if (err == vr::VRInitError_None && vr::VRSettings()) return std::make_unique<LiveBackend>();
    if (err == vr::VRInitError_None) vr::VR_Shutdown();
  }
  return open_file_backend(vrsettings_path());
}

}  // namespace fa
