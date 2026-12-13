/* Leave the next 64 KiB boundary for vita-elf-create's module information.
   The VitaSDK linker starts writable data on a 64 KiB boundary. */
SECTIONS
{
    .vita_module_space (READONLY) :
    {
        . = ALIGN(0x10000);
        BYTE(0);
    }
}
INSERT AFTER .eh_frame;
