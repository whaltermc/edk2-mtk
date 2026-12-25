# agate stock firmware blobs

Place stock agate firmware images here for the build/packaging flow.
These are **not** tracked in git (vendor binary blobs).

## Required for boot.img generation

- `agate-boot-stock.img` — the stock `boot` partition image (Android
  header v2) from the device's firmware OTA or a fastboot dump.

`PlatformBuild.py` looks for it here by default, or honors the
`AGATE_STOCK_BOOT_IMG` environment variable. See
`../agate-port-guide.md` for extraction commands.

## Optional (future work)

- Stock `dtbo.img`, `vbmeta.img`, `lk.img`, `preloader_raw.img` for
  reference/dumping analysis. Never flash these unless intentionally
  reworking the bootloader chain.