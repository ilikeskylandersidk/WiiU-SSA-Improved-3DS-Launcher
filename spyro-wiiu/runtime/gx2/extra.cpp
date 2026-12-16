// GX2 calls this game makes that the reference project's game did not.

#include "gx2/internal.h"

#include "cafe/export.h"
#include "cafe/runtime.h"

#include <vector>

namespace cafe::gx2 {
namespace {

// Copies a recorded display list's commands into the current command buffer,
// so the game may reuse the list's memory afterwards.
void GX2CopyDisplayList(const be<uint32_t>* list, uint32_t bytes) {
    ApiLock lock;
    const std::vector<uint32_t> words(list, list + bytes / 4);
    write(words);
}

void GX2SetClearDepthStencil(DepthBuffer* buffer, float depth, uint8_t stencil) {
    buffer->depth_clear = depth;
    buffer->stencil_clear = uint32_t{stencil};
}

// Not needed: GX2ExpandAAColorBuffer (our render targets are not compressed).
// Not implemented: the TV's and GamePad's gamma, the event callbacks and
// tessellation (only its settings; no tessellated draw has been seen).
#define GX2_IGNORED(name)                                                      \
    void name() {}                                                             \
    CAFE_EXPORT(gx2, name, name)

GX2_IGNORED(GX2ExpandAAColorBuffer);
GX2_IGNORED(GX2SetTVGamma);
GX2_IGNORED(GX2SetDRCGamma);
GX2_IGNORED(GX2SetEventCallback);
GX2_IGNORED(GX2SetTessellation);
GX2_IGNORED(GX2SetMinTessellationLevel);
GX2_IGNORED(GX2SetMaxTessellationLevel);

} // namespace

CAFE_EXPORT(gx2, GX2CopyDisplayList, GX2CopyDisplayList);
CAFE_EXPORT(gx2, GX2SetClearDepthStencil, GX2SetClearDepthStencil);

} // namespace cafe::gx2
