#include <Library/BaseLib.h>
#include <Library/PlatformMemoryMapLib.h>

/*
 * Agate (Xiaomi 11T 5G, MT6893) memory map.
 *
 * Verified sources:
 *  - /proc/iomem on rooted device (2026-12-26): full physical memory map.
 *  - Stock kernel DTB (base.dts decompiled from the OTA boot image):
 *    memory node 0x40000000 + 0x3e605000; all reserved-memory entries
 *    are dynamic (alloc-ranges, no fixed addresses).
 *  - Stock boot header v2: kernel 0x40080000, ramdisk 0x51100000,
 *    tags/DTB 0x47c80000, page size 2048.
 *  - Stock DTBO: framebuffer vramSize 0x1be0000 at 0x7e020000.
 *
 * /proc/iomem key findings (verified on-device):
 *  - Full DRAM: 0x40000000 .. 0x23FFFEFFF (8 GiB confirmed)
 *  - DTB at 0x47c80000: only 0x49000 (292 KB) actually used
 *  - TEE/GenieZone: 0x20F000000 .. 0x23EFFFFFF (~500 MB, must exclude)
 *  - Upper DRAM 0xC0000000..0xDFFFFFFF: 512 MB contiguous System RAM
 *  - Region 0x7B020000..0x7D7FFFFF: fully reserved by kernel (CMA?)
 *  - Region 0xFEC00000..0xFFBFFFFF: reserved
 *  - Kernel code: 0x40080000..0x419AFFFF
 *  - Kernel data: 0x41AF0000..0x4273CFFF
 *  - persistent_ram: 0x48090000..0x4816FFFF
 */
static ARM_MEMORY_REGION_DESCRIPTOR_EX gDeviceMemoryDescriptorEx[] = {
/*                                                    EFI_RESOURCE_ EFI_RESOURCE_ATTRIBUTE_ EFI_MEMORY_TYPE ARM_REGION_ATTRIBUTE_
     MemLabel(32 Char.),  MemBase,    MemSize, BuildHob, ResourceType, ResourceAttribute, MemoryType, CacheAttributes
--------------------- Register ---------------------*/
    /* MT6893 peripherals end at 0x1f02dfff (stock DTB); nothing is
       mapped between 0x20000000 and DRAM at 0x40000000. */
    {"Periphs",           0x00000000, 0x20000000,  AddMem, MEM_RES, UNCACHEABLE,  RtCode,   NS_DEVICE},

    //--------------------- DDR Lower (0x40000000 - 0xC0000000) --------------------- */
    {"DDR Memory 1",      0x040000000, 0x000C00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // 12MB
    {"UEFI Stack",        0x040C00000, 0x000040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},    // 256KB, PcdPrePiStackBase
    {"CPU Vectors",       0x040C40000, 0x000010000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},    // 64KB, PcdCpuVectorBaseAddress
    {"DXE Heap",          0x040C50000, 0x07030000,  AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},    // ~112MB, PcdUefiMemPool; stops at stock DTB
    // LK loads the (merged) DTB at tags_addr 0x47c80000 before jumping
    // to us. /proc/iomem confirms: 0x47c80000-0x47cc8fff (292 KB).
    // 2 MB reservation has 7x headroom.
    {"Stock DTB",         0x047C80000, 0x00200000,  AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},    // 2MB (verified: 292KB used)
    {"DDR Memory 2",      0x047E80000, 0x08180000,  AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},    // ~129MB
    // BootShim copies the FD here (UEFI_BASE); FD_SIZE is 7MB, 10MB mapped.
    {"UEFI FD",           0x050000000, 0x000A00000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},    // 10MB
    {"DDR Memory 3",      0x050A00000, 0x0F55F000,  AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},    // ~245MB
    // PlatformPeiLib publishes an InfoBlk HOB pointing at 0x5FFFF000
    // (MTK convention). Keep the page so DXE never allocates over it.
    {"InfoBlk",           0x05FFFF000, 0x00001000,  AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},    // 4KB
    {"DDR Memory 4",      0x060000000, 0x1E020000,  AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},    // ~480MB
    // Stock framebuffer: 0x7e020000 + vramSize 0x1be0000 (2 layers of
    // 1080x2400x4 = 0x13c6800 fit; 3 do not). PcdMipiFrameBufferLayers=2.
    {"Framebuffer",       0x07E020000, 0x01BE0000,  AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN},
    {"DDR Memory 5",      0x07FC00000, 0x40400000,  AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},    // ~1028MB, ends 0xC0000000

    //--------------------- DDR Upper (0xC0000000 - 0x240000000) --------------------- */
    // /proc/iomem shows 0xC0000000-0xDFFFFFFF as contiguous System RAM (512 MB).
    // Safe to claim for UEFI use.
    {"DDR Memory 6",      0x0C0000000, 0x20000000,  AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},    // 512MB, verified System RAM

    // 0xE0000000..0x20EFFFFFFF: fragmented System RAM with gaps and small
    // reserved regions. Not claimed for now — the 512MB block above plus
    // the lower 2GiB is sufficient for UEFI + future OS boot.
    // Can be extended after more analysis if needed.

    // TEE/GenieZone secure region: 0x20F000000..0x23EFFFFFF (~500 MB).
    // MUST NOT be touched by normal-world software.
    {"TEE Reserved",      0x20F000000, 0x031000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},    // ~784MB

 //------------------- Terminator for MMU ---------------------
{"Terminator", 0, 0, 0, 0, 0, 0, 0}};

ARM_MEMORY_REGION_DESCRIPTOR_EX *GetPlatformMemoryMap()
{
  return gDeviceMemoryDescriptorEx;
}