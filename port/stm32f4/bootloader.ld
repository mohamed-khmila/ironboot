/* ironboot bootloader: sectors 0-2 (48 KB). */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 48K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}
INCLUDE sections.ld
