// SSAPORT_DEBUG_MENU=development (or 1), qa or demo starts the game in that
// configuration and lets it load content\debug. Unset, the game runs as
// shipped ("golden").
//
// The two places changed were found by the Cemu graphics pack "Enable Debug
// Menu/Mode" by SuperSamus and Winner Nombre. Each translated function can be
// replaced by one of the same name here, so no translated code is edited:
//
// - tfbGame::configureMemoryFrame calls
//   tfbStreamMemoryConfiguration::getPlatformSetup (0x0210E86C) with mode 2
//   at 0x020053A0. Mode 1 includes the debug folder.
// - tfbApplication::userInstantiate stores game configuration 3 (golden) at
//   +0x50 of the application (r29) at 0x02111CB0, then calls 0x021BFF84.

#include "debug_menu.h"

#include "cafe/ppc_ops.h"
#include "cafe/runtime.h"

#include <cstdlib>
#include <cstring>

PPC_FUNC(sub_0210E86C_orig);
PPC_FUNC(sub_021BFF84_orig);

namespace cafe::debug_menu {
namespace {

constexpr int kOff = -1;

int read_setting() {
    const char* setting = std::getenv("SSAPORT_DEBUG_MENU");
    if (!setting || !*setting || std::strcmp(setting, "0") == 0) return kOff;
    if (std::strcmp(setting, "demo") == 0) return 0;
    if (std::strcmp(setting, "1") == 0 || std::strcmp(setting, "development") == 0) return 1;
    if (std::strcmp(setting, "qa") == 0) return 2;
    log("debug menu: unknown SSAPORT_DEBUG_MENU \"%s\" (use development, qa or demo); it is off",
        setting);
    return kOff;
}

int configuration() {
    static const int value = read_setting();
    return value;
}

} // namespace

bool enabled() { return configuration() != kOff; }

} // namespace cafe::debug_menu

PPC_FUNC(sub_0210E86C) {
    if (cafe::debug_menu::enabled() && ctx.lr == 0x020053A4u) {
        ctx.r[6] = 1;
        cafe::log("debug menu: loading the debug folder");
    }
    sub_0210E86C_orig(ctx, base);
}

PPC_FUNC(sub_021BFF84) {
    if (cafe::debug_menu::enabled() && ctx.lr == 0x02111CB8u) {
        const int value = cafe::debug_menu::configuration();
        PPC_STORE_U32(ctx.r[29] + 80, static_cast<uint32_t>(value));
        cafe::log("debug menu: game configuration %d", value);
    }
    sub_021BFF84_orig(ctx, base);
}
