#include <psp2/types.h>
#define KU_KERNEL_PROT_READ 0x40
#define KU_KERNEL_PROT_WRITE 0x20
#define KU_KERNEL_PROT_EXEC 0x10

int kuKernelMemProtect(void *address, SceSize size, SceUInt32 protection);
