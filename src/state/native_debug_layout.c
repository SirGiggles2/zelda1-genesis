#include "native_debug_layout.h"
/* ROM descriptor: tools identify the loaded ABI without assuming the checkout
 * or a mutable filename is the ROM running in the emulator. */
__attribute__((used,externally_visible)) const NativeDebugDescriptor g_native_debug_descriptor={
    {'N','D','B','G','0','0','0','1'},1u,GR_DEBUG_SIZE,NDBG_BASE
};
