# Install, Flash & Rollback · v5.1

[简体中文](INSTALL.zh.md) · [Home](../README_en.md) · [Release Notes](../RELEASE_NOTES_en.md)

**For HP 39gII only.** Back up your user disk before flashing, and always pair `OSLoader.sb` and `ExistOS.sys` from the same toolchain folder (verified `gcc14/` recommended) or the same Release.

## 1. Verify the Firmware Pair

Only `OSLoader.sb` and `ExistOS.sys` are flashed to the device. Compare their SHA-256 digests against the [Release Notes](../RELEASE_NOTES_en.md) or [V5.1-BUILDS.sha256](V5.1-BUILDS.sha256):

```sh
sha256sum OSLoader.sb ExistOS.sys
```

## 2. Back Up Your User Disk

1. Save your work and power off with `SHIFT + ON`.
2. **Hold `F2` while powering on** until **USB MSC Mode** appears, then plug in USB.
   ![USB MSC Mode](../Image/38.png)
3. Copy the entire user drive (including hidden files, `.bak` archives, `.dnb.md` sheets, and `.py` scripts) to your PC.
4. Safely eject the drive on your PC, then press `VIEWS` on the calculator to exit.

![MSC Drive](../Image/39.png) ![MSC Size](../Image/40.png)

> USB charging is disabled by default (`EXISTOS_ENABLE_USB_CHARGING=OFF`). Cancel any OS prompt asking to format the disk.

## 3. Host Tools

Release assets already include Linux `sbloader` and `edb` binaries. To build them from source (requires `libusb-1.0` and `Crypto++` dev packages):

```sh
make -C tools/sbtools sbloader
cmake -S tools/edb-unix -B build/edb
cmake --build build/edb --target edb
```

See `99-hp39gii.rules` at the repo root for non-root USB access on Linux.

## 4. Enter Maintenance Mode & Flash

- **Existing ExistOS Loader**: Power off, then **hold `F3` while powering on**. Release `ON` and keep holding `F3` until **USB EDB Maintenance** appears.
- **Stock firmware or broken Loader**: Unplug USB, remove batteries, hold `ON/C` while plugging in USB, then release. Confirm `lsusb -d 066f:3770`. Hold `F3` and load `OSLoader.sb` into RAM:

  ![HID Recovery Mode](../Image/0.png)

  ```sh
  ./sbloader -u 066f:3770 OSLoader.sb
  ```

  Release `F3` once **USB EDB Maintenance** appears.

Check that the 128 KiB maintenance volume reports `RO=0` via `lsblk -dn -o NAME,VENDOR,MODEL,SIZE,RO,TRAN`, then write both files:

1. **Flash Loader** (keep holding `F3` until it reboots back into EDB with `RO=0`):

   ```sh
   ./edb -r -s -f OSLoader.sb 1408 b
   ```

2. **Flash System** (stop immediately on any error; do not unplug or format):

   ```sh
   ./edb -r -s -f ExistOS.sys 1984
   ```

3. Reboot and press `F6 Info` on the desktop to verify the build stamp (`Datum Sheet v8 +A3` / `Base: v5.0 RC4/P2` for verified `delivery/gcc14`, or `ExistOS v5.1 +A3` for CI builds), and check that existing files open cleanly.

## 5. Rollback

Flash your previous `OSLoader.sb` and `ExistOS.sys` pair using the same EDB workflow above. If you ever see **No System Installed**, hold `F3` to re-enter EDB; if the Loader fails to boot, recover via the HID path in Section 4.
