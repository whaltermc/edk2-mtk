#!/usr/bin/env python3
"""
Build an agate (Xiaomi 11T 5G, MT6893) boot.img with an Android header v2
that boots the edk2-mtk UEFI payload instead of the Android kernel.

  make_agate_boot_img.py <stock-boot.img> <payload.gz> <out.img> [--strip-ramdisk]

How agate's LK behaves (verified against hakios-amber's chainboot.py, which
boots custom kernels on this exact device, and against the stock boot.img
header parsed below):

  - The boot image uses the Android header v2 layout, page size 2048.
  - LK gunzips the "kernel" component to 0x40080000 (kernel_addr) and
    enters it there. The payload must therefore carry a valid ARM64 image
    header with the "ARM\x64" magic at offset 0x38 (BootShim.S does).
  - The ramdisk (0x51100000), second stage, recovery-DTBO (RDO) and the
    DTBO table in the "dtb" slot (magic 0xd7b7ab1e) are loaded as usual.

This script keeps every stock component except the kernel and substitutes
gzip(BootShim.bin + AGATE_UEFI.fd):

  - BootShim.bin presents a fake ARM64 kernel header, copies the FD to
    0x50000000 (UEFI_BASE) and jumps to it.
  - kernel_size (header offset 0x08) and the component SHA1 block at
    offset 0x240 are recomputed Android-bootimg-v2 style: SHA1 over each
    part followed by its 32-bit little-endian length, in the order
    kernel, ramdisk, second, rdo, dtb.

--strip-ramdisk is EXPERIMENTAL: it drops the ramdisk/second/RDO (keeping
the DTBO) to shrink the image. LK tolerating a zero ramdisk_size on this
device is [UNVERIFIED]; test on a spare device first.

Stock header fields used (little-endian u32 unless noted):
  0x00 magic "ANDROID!"
  0x08 kernel_size      0x0C kernel_addr   (0x40080000)
  0x10 ramdisk_size     0x14 ramdisk_addr  (0x51100000)
  0x18 second_size      0x1C second_addr
  0x20 tags_addr        (0x47c80000, DTBO table)
  0x24 page_size        (2048)
  0x28 header_version   (2)
  0x240 component SHA1 (20 bytes, zero padded to 0x260)
  0x660 rdo_size        0x670 dtb_size
"""
import gzip
import hashlib
import struct
import sys

BOOT_PARTITION = 128 << 20  # 128 MiB boot partition on Xiaomi agate


def pad(b, n):
    return b + b'\0' * (-len(b) % n)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    flags = {a for a in sys.argv[1:] if a.startswith('--')}
    if len(args) != 3:
        print(f'Usage: {sys.argv[0]} <stock-boot.img> <payload.gz> <out.img> [--strip-ramdisk]')
        sys.exit(1)
    strip_ramdisk = '--strip-ramdisk' in flags

    src, payload_path, out = args
    d = open(src, 'rb').read()
    assert d[:8] == b'ANDROID!', 'not an Android boot image'

    ksize, _, rsize, _, ssize, _, _, page, hver = struct.unpack_from('<9I', d, 8)
    assert hver == 2, f'header v{hver}, expected 2'
    assert page == 2048, f'page size {page}, expected 2048'

    kaddr, raddr = struct.unpack_from('<2I', d, 0x0C)
    taddr = struct.unpack_from('<I', d, 0x20)[0]
    print(f'stock: kernel={ksize:#x}@{kaddr:#x} ramdisk={rsize:#x}@{raddr:#x} '
          f'tags/dtb={taddr:#x} page={page} hver={hver}')

    rdo_size = struct.unpack_from('<I', d, 1632)[0]   # 0x660
    dtb_size = struct.unpack_from('<I', d, 1648)[0]   # 0x670

    def pages(n):
        return (n + page - 1) // page * page

    off = page
    kernel = d[off:off + ksize]; off += pages(ksize)
    ramdisk = d[off:off + rsize]; off += pages(rsize)
    second = d[off:off + ssize]; off += pages(ssize)
    rdo = d[off:off + rdo_size]; off += pages(rdo_size)
    dtb = d[off:off + dtb_size]
    assert len(dtb) == dtb_size, 'truncated boot image'

    # The payload is the gzip-compressed BootShim+FD produced by
    # PlatformBuild.py (PlatformCompressFd step).
    new_kernel = open(payload_path, 'rb').read()
    assert new_kernel[:2] == b'\x1f\x8b', 'payload is not gzip compressed'

    # Sanity check: the decompressed payload must start with the BootShim
    # and carry a valid ARM64 header magic at 0x38, exactly like the stock
    # kernel does (chainboot.py asserts the same for chained programs).
    image = gzip.decompress(new_kernel)
    assert image[0x38:0x3c] == b'ARM\x64', 'payload has no ARM64 header magic at 0x38'
    # BootShim.S stamps "EDK2-MTK" at offset 0x40; catches a wrong payload.
    assert image[0x40:0x48] == b'EDK2-MTK', 'payload is not a BootShim image (no EDK2-MTK signature at 0x40)'
    print(f'payload: {len(new_kernel)} bytes gz, {len(image)} bytes raw')

    if strip_ramdisk:
        print('warning: --strip-ramdisk is experimental on this device [UNVERIFIED]')
        rsize, ssize, rdo_size = 0, 0, 0
        ramdisk = second = rdo = b''

    # Rebuild header from the stock one; only kernel_size and the SHA1
    # block change. cmdline, load addresses, os_version and the DTBO are
    # preserved byte-for-byte.
    hdr = bytearray(d[:page])
    struct.pack_into('<I', hdr, 8, len(new_kernel))
    if strip_ramdisk:
        struct.pack_into('<I', hdr, 16, 0)   # ramdisk_size
        struct.pack_into('<I', hdr, 24, 0)   # second_size

    sha = hashlib.sha1()
    for part in (new_kernel, ramdisk, second, rdo, dtb):
        sha.update(part)
        sha.update(struct.pack('<I', len(part)))
    hdr[576:608] = pad(sha.digest(), 32)

    img = (bytes(hdr) +
           pad(new_kernel, page) +
           pad(ramdisk, page) +
           pad(second, page) +
           pad(rdo, page) +
           pad(dtb, page))

    if len(img) > BOOT_PARTITION:
        raise SystemExit(f'{out}: {len(img)} bytes > {BOOT_PARTITION} (boot partition)')

    open(out, 'wb').write(img)
    print(f'{out}: {len(img)} bytes')
    print(f'  kernel.gz   {len(new_kernel)} bytes')
    print(f'  ramdisk     {len(ramdisk)} bytes')
    print(f'  dtb (DTBO)  {len(dtb)} bytes')


if __name__ == '__main__':
    main()