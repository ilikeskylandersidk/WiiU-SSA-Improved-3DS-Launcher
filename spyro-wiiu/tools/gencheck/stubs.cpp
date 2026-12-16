// Placeholders for the runtime hooks the generated code calls. Each one reports
// and stops; main() only reads the tables, it never enters game code.
#include "cafe/generated.h"
#include "cafe/ppc_ops.h"

#include <cstdio>
#include <cstdlib>

namespace {
[[noreturn]] void stop(const char* what, uint32_t address) {
    std::fprintf(stderr, "%s at 0x%08X\n", what, address);
    std::exit(1);
}
} // namespace

extern "C" {
cafe::PPCFunc* cafe_ppc_lookup(uint32_t address) { stop("indirect call", address); }
void cafe_ppc_trap(cafe::PPCContext&, uint32_t address) { stop("trap", address); }
void cafe_ppc_illegal(cafe::PPCContext&, uint32_t address, uint32_t, const char* reason) {
    stop(reason, address);
}
void cafe_ppc_null_call(cafe::PPCContext&, uint32_t address) { stop("null call", address); }
void cafe_ppc_bad_return(cafe::PPCContext&, uint32_t expected) { stop("bad return", expected); }
uint64_t cafe_ppc_timebase(void) { return 0; }
void cafe_unimplemented_import(cafe::PPCContext&, const char* module, const char* name) {
    std::fprintf(stderr, "unimplemented import %s.%s\n", module, name);
    std::exit(1);
}
}

int main() {
    std::printf("linked: %zu functions, %zu imports, entry 0x%08X\n", cafe_guest_function_count,
                cafe_guest_import_count, cafe_program_info.entry_point);
}
