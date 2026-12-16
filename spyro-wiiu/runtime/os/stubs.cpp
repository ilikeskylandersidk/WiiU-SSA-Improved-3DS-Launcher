// Stand-ins for libraries the game starts up but that are not written yet:
// networking (nn_ac, nsysnet) and a few system
// switches. Each reports "nothing there": no network.

#include "cafe/export.h"
#include "cafe/runtime.h"

namespace cafe::os {
namespace {

// ------------------------------------------------------------------- network
int32_t ACInitialize() { return 0; }
void ACFinalize() {}
int32_t ACConnect() { return 0; }
bool ACIsFailure(uint32_t) { return false; }
int32_t ACGetStatus(be<uint32_t>* status) {
    if (status) *status = 0u;
    return 0;
}
int32_t ACGetAssignedAddress(be<uint32_t>* address) {
    if (address) *address = 0u;
    return 0;
}
int32_t socket_lib_init() { return 0; }
int32_t socket_lib_finish() { return 0; }

// ------------------------------------------------------------ system options
void OSEnableHomeButtonMenu(bool) {}
void OSEnableForegroundExit() {}
int32_t IMIsDimEnabled(be<uint32_t>* enabled) {
    if (enabled) *enabled = 0u;
    return 0;
}

int32_t IMEnableDim() { return 0; }
int32_t IMDisableDim() { return 0; }
int32_t socketclose(int32_t) { return 0; }

// ------------------------------------------------ rarely reached system calls
// There is no console menu to switch to.
void OSSendAppSwitchRequest() {}
void SYSLaunchSettings() { log("note: the game asked for the system settings; there are none"); }
// Only used to describe a USB error, which the virtual Portal does not produce.
void HIDDecodeError() {}
// The Wii Remotes it tunes are not connected.
void KPADSetAccParam() {}
// Effects are not run (os/ax.cpp), so there is nothing to shut down.
int32_t AXFXMultiChReverbShutdown() { return 1; }
// The game reports that it cannot go on. The message is a printf format; its
// values are not filled in.
void OSPanic(uint32_t file, uint32_t line, uint32_t message) {
    fatal("the game stopped itself at %s:%u: %s", file ? guest<char>(file) : "?", line,
          message ? guest<char>(message) : "?");
}

} // namespace

CAFE_EXPORT(coreinit, IMEnableDim, IMEnableDim);
CAFE_EXPORT(coreinit, IMDisableDim, IMDisableDim);
CAFE_EXPORT(coreinit, OSSendAppSwitchRequest, OSSendAppSwitchRequest);
CAFE_EXPORT(coreinit, OSPanic, OSPanic);
CAFE_EXPORT(nsysnet, socketclose, socketclose);
CAFE_EXPORT(sysapp, SYSLaunchSettings, SYSLaunchSettings);
CAFE_EXPORT(nsyshid, HIDDecodeError, HIDDecodeError);
CAFE_EXPORT(padscore, KPADSetAccParam, KPADSetAccParam);
CAFE_EXPORT(snd_user, AXFXMultiChReverbShutdown, AXFXMultiChReverbShutdown);
CAFE_EXPORT(nn_ac, ACInitialize, ACInitialize);
CAFE_EXPORT(nn_ac, ACFinalize, ACFinalize);
CAFE_EXPORT(nn_ac, ACConnect, ACConnect);
CAFE_EXPORT(nn_ac, ACIsFailure, ACIsFailure);
CAFE_EXPORT(nn_ac, ACGetStatus, ACGetStatus);
CAFE_EXPORT(nn_ac, ACGetAssignedAddress, ACGetAssignedAddress);
CAFE_EXPORT(nsysnet, socket_lib_init, socket_lib_init);
CAFE_EXPORT(nsysnet, socket_lib_finish, socket_lib_finish);
CAFE_EXPORT(coreinit, OSEnableHomeButtonMenu, OSEnableHomeButtonMenu);
CAFE_EXPORT(coreinit, OSEnableForegroundExit, OSEnableForegroundExit);
CAFE_EXPORT(coreinit, IMIsDimEnabled, IMIsDimEnabled);

} // namespace cafe::os
