// always_worn: SteamVR driver for Steam Frame.
//
// SteamVR's standby follows one input component of the headset: /proximity,
// which the headset's own driver writes from its presence sensor. This driver
// adds no devices; it periodically writes /proximity = true on the HMD so
// SteamVR always sees the headset as worn.
//
// Behaviour this relies on is undocumented. It was described by the Frametop
// project (MIT, github.com/Frametop/frametop, pointer/driver/worn.h):
//  - IVRDriverInput::CreateBooleanComponent on the HMD container with
//    "/proximity" returns the native driver's existing handle;
//  - the native driver rewrites the value after a wake, so the value has to be
//    re-asserted; every write wakes vrserver for ~6 s, so not every frame.
//
// Settings (steamvr.vrsettings, section "driver_always_worn"):
//   intervalSeconds  float, >= 1, default 3 (must stay below the 5 s standby delay)
//   debug            bool, log every write

#include <openvr_driver.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>

using namespace vr;

namespace {

constexpr const char *kSection = "driver_always_worn";
constexpr float kDefaultIntervalSec = 3.f;

void Log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char *fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (VRDriverLog()) VRDriverLog()->Log(buf);
}

class Provider final : public IServerTrackedDeviceProvider {
 public:
  EVRInitError Init(IVRDriverContext *ctx) override {
    VR_INIT_SERVER_DRIVER_CONTEXT(ctx);
    EVRSettingsError err = VRSettingsError_None;
    float v = VRSettings()->GetFloat(kSection, "intervalSeconds", &err);
    interval_ = (err == VRSettingsError_None && v >= 1.f) ? v : kDefaultIntervalSec;
    err = VRSettingsError_None;
    bool dbg = VRSettings()->GetBool(kSection, "debug", &err);
    debug_ = (err == VRSettingsError_None) && dbg;
    Log("always_worn: loaded, re-asserting /proximity=true every %.1f s%s\n", interval_,
        debug_ ? " (debug)" : "");
    return VRInitError_None;
  }

  void Cleanup() override {
    Log("always_worn: unloaded\n");
    VR_CLEANUP_SERVER_DRIVER_CONTEXT();
  }

  const char *const *GetInterfaceVersions() override { return k_InterfaceVersions; }

  void RunFrame() override {
    const auto now = std::chrono::steady_clock::now();
    if (started_ && now - last_ < std::chrono::duration<float>(interval_)) return;
    started_ = true;
    last_ = now;
    Open();
    Write("tick");
  }

  bool ShouldBlockStandbyMode() override { return true; }
  void EnterStandby() override {
    Log("always_worn: EnterStandby called, re-asserting\n");
    Write("standby");
  }
  void LeaveStandby() override { Log("always_worn: LeaveStandby called\n"); }

 private:
  void Open() {
    if (handle_ != k_ulInvalidInputComponentHandle) return;
    PropertyContainerHandle_t hmd =
        VRProperties()->TrackedDeviceToPropertyContainer(k_unTrackedDeviceIndex_Hmd);
    if (hmd == k_ulInvalidPropertyContainer) return;  // headset not up yet
    EVRInputError e = VRDriverInput()->CreateBooleanComponent(hmd, "/proximity", &handle_);
    if (e != VRInputError_None) {
      if (!reportedError_) Log("always_worn: can't open HMD /proximity (input error %d)\n", e);
      reportedError_ = true;
      handle_ = k_ulInvalidInputComponentHandle;
      return;
    }
    Log("always_worn: got HMD /proximity (container %llu, handle %llu)\n",
        (unsigned long long)hmd, (unsigned long long)handle_);
  }

  void Write(const char *why) {
    if (handle_ == k_ulInvalidInputComponentHandle) return;
    EVRInputError e = VRDriverInput()->UpdateBooleanComponent(handle_, true, 0);
    ++writes_;
    if (debug_) Log("always_worn: write #%u (%s) -> %d\n", writes_, why, e);
    if (e != VRInputError_None) {
      Log("always_worn: write failed (input error %d), will reopen\n", e);
      handle_ = k_ulInvalidInputComponentHandle;
    }
  }

  float interval_ = kDefaultIntervalSec;
  bool debug_ = false;
  bool started_ = false;
  bool reportedError_ = false;
  unsigned writes_ = 0;
  std::chrono::steady_clock::time_point last_{};
  VRInputComponentHandle_t handle_ = k_ulInvalidInputComponentHandle;
};

Provider g_provider;

}  // namespace

extern "C" __attribute__((visibility("default"))) void *HmdDriverFactory(const char *name,
                                                                          int *ret) {
  if (std::strcmp(name, IServerTrackedDeviceProvider_Version) == 0) return &g_provider;
  if (ret) *ret = VRInitError_Init_InterfaceNotFound;
  return nullptr;
}
