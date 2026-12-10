/* Application: PRIMARY slot after the 512-byte signed header. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08020200, LENGTH = 128K - 0x200
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}
INCLUDE sections.ld
