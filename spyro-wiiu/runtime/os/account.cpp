// The console's user accounts (nn_act), which the game asks about before
// saving: one local user, signed in to no network.

#include "cafe/export.h"

namespace cafe::os {
namespace {

constexpr uint8_t kSlot = 1;
constexpr uint32_t kPersistentId = 0x80000001u;

uint32_t Initialize() { return 0; } // nn::Result: success
void Finalize() {}
uint8_t GetSlotNo() { return kSlot; }
bool IsSlotOccupied(uint8_t slot) { return slot == kSlot; }
uint32_t GetPersistentId() { return kPersistentId; }
uint32_t GetPersistentIdEx(uint8_t slot) { return slot == kSlot || slot == 0xFE ? kPersistentId : 0; }

} // namespace

CAFE_EXPORT(nn_act, Initialize__Q2_2nn3actFv, Initialize);
CAFE_EXPORT(nn_act, Finalize__Q2_2nn3actFv, Finalize);
CAFE_EXPORT(nn_act, GetSlotNo__Q2_2nn3actFv, GetSlotNo);
CAFE_EXPORT(nn_act, IsSlotOccupied__Q2_2nn3actFUc, IsSlotOccupied);
CAFE_EXPORT(nn_act, GetPersistentId__Q2_2nn3actFv, GetPersistentId);
CAFE_EXPORT(nn_act, GetPersistentIdEx__Q2_2nn3actFUc, GetPersistentIdEx);

} // namespace cafe::os
