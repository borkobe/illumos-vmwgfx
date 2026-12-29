# illumos-vmwgfx (Proof of Concept)

Proof-of-concept port of the Linux `vmwgfx` DRM/KMS/SVGA3D kernel driver to **OpenIndiana / illumos**, built on top of [`illumos-drm`](https://code.aopc.cloud/illumos/illumos-drm) and [`illumos-ddi`](https://code.aopc.cloud/illumos/illumos-ddi).

## What Works

- Attaches to VMware SVGA II / SVGA3D (`pci15ad,405`) via `misc/drm_core`, `misc/linuxkpi`, `misc/drm_helpers`, `misc/drm_kms`, and `misc/gfx_private`.
- Hardware-accelerated **SVGA3D / OpenGL 4.1** verified on OpenIndiana Hipster `2026.10` (`illumos-f0c8390bf3`, x86_64) with `libdrm 2.4.109` and `Mesa 21.3.9`.
- Clean VKMS vblank timing (`guestinfo.vmwgfx.vkms_enable = "TRUE"`) without stalling damage-only updates or `vblank_mode=0` clients.
- Zero `Failed to send message to host.` / `wrong cookie` errors after fixing the VMware hypercall register mapping.

## Verified Benchmarks (`guestinfo.vmwgfx.vkms_enable = "TRUE"`)

| Test | Result |
| --- | --- |
| `drmWaitVBlank` (60 cycles) | `60/60` in `1.000 s` (`59.98 Hz`, min `15.63` / avg `16.67` / max `17.68 ms`) |
| `gbench 300x300` (`vblank_mode=0`) | `1343.11 FPS` (`avg 0.53 ms`) |
| `gbench 1280x720` (`vblank_mode=0`) | `1655.87 FPS` (`avg 0.60 ms`) |
| `gbench 1280x720` (default) | `1422.85 FPS` (`avg 0.58 ms`) |
| `glxgears` (`vblank_mode=0`) | `1243.100 FPS` |
| `x11perf Scroll 500x500` | `24,500/s` (`0.0408 ms`) |
| `x11perf ShmPutImage 500x500` | `17,200/s` (`0.0580 ms`) |

## Key Fixes Included

1. **VMware high-bandwidth backdoor register mapping (`usr/src/uts/intel/io/vmwgfx/illumos/include/asm/vmware.h`):**
   - Fixed swapped `cookie_high` / `cookie_low` registers in `vmware_hypercall_hb_out()` (`RBP = cookie_high`, `RDI = cookie_low`) and `vmware_hypercall_hb_in()` (`RBP = cookie_low`, `RSI = cookie_high`).
   - Eliminated 100+/min host message / wrong-cookie failures. *(Note: the inline asm constraint label names `[clow]`/`[chigh]` still reflect the original order while passing the corrected register values; worth renaming during cleanup.)*
2. **Same-FB damage-only commit handling (`usr/src/contrib/linux/drivers/gpu/drm/vmwgfx/vmwgfx_kms.c`):**
   - In `vmw_atomic_commit_tail()`, commits from `drm_atomic_helper_dirtyfb()` carry only a synthetic internal `flip_done` event (`file_priv == NULL`).
   - They now complete immediately after `commit_planes()` and skip `drm_atomic_helper_wait_for_vblanks()` and unnecessary `flush_work(&du->vkms.crc_generator_work)`, while real modesets, FB swaps, userspace events (`file_priv != NULL`), and active CRC capture continue to sync to VKMS vblank.
3. **VKMS spinlock timeout & async flip (`usr/src/contrib/linux/drivers/gpu/drm/vmwgfx/vmwgfx_vkms.c`):**
   - Replaced the `ndelay(10)` + `total_delay += 10` loop in `vmw_vkms_modeset_lock()` / `_relaxed()` (which ran ~100x too long because `linuxkpi`'s `ndelay(10)` sleeps ~1000 ns) with a real `ktime_get_ns()` deadline + `cpu_relax()`.
   - Honored `crtc->state->async_flip` in `vmw_vkms_crtc_atomic_flush()`.
4. **illumos integration layer (`usr/src/uts/intel/io/vmwgfx/`):**
   - `illumos/vmwgfx_illumos.c`, `illumos/vmwgfx_illumos_mmap.c`, `illumos/ttm_backup_illumos.c`
   - Minimal shim headers under `illumos/include/`
   - `config.h`, `private.mapfile`, and standalone `build-vmwgfx.sh` (compiles 52 objects and links `obj64/vmwgfx`)

## Repository Layout

```text
usr/src/uts/intel/io/vmwgfx/               # illumos glue, shim headers, build script, mapfile
usr/src/contrib/linux/drivers/gpu/drm/vmwgfx/  # Linux vmwgfx sources with __illumos__ and VKMS/KMS fixes
usr/src/contrib/linux/include/uapi/drm/vmwgfx_drm.h
xorg/20-vmwgfx.conf                        # Sample Xorg config for vmware DDX + DRI
```

## Base Revisions

This PoC was built and tested against:

- `https://code.aopc.cloud/illumos/illumos-drm.git` @ `86fdf92` (`ttm: release a ghost reservation when fence reservation fails`)
- `https://code.aopc.cloud/illumos/illumos-ddi.git` @ `e394299`

## Building & Installing (PoC Workflow)

1. Build `illumos-drm` (and `illumos-ddi`) in `/export/src/illumos-drm` (with `ddi.mapfile` at `/export/src/gate/ddi.mapfile`).
2. Overlay the `usr/` directory from this repository into `/export/src/illumos-drm/`.
3. Build the kernel module:
   ```bash
   /export/src/illumos-drm/usr/src/uts/intel/io/vmwgfx/build-vmwgfx.sh
   ```
4. Install into `/kernel/drv/amd64/vmwgfx`, register the PCI alias (`pci15ad,405`), copy `xorg/20-vmwgfx.conf` to `/etc/X11/xorg.conf.d/20-vmwgfx.conf`, and update the boot archive:
   ```bash
   cp /export/src/illumos-drm/usr/src/uts/intel/io/vmwgfx/obj64/vmwgfx /kernel/drv/amd64/vmwgfx
   chmod 755 /kernel/drv/amd64/vmwgfx
   add_drv -i '"pci15ad,405"' vmwgfx   # or update_drv if already registered
   bootadm update-archive
   ```
   Back up existing kernel/X11 files and create a new Boot Environment (`beadm create`) before testing!
5. In the VMware `.vmx` configuration, keep:
   ```text
   guestinfo.vmwgfx.vkms_enable = "TRUE"
   ```

## Known Caveats & Next Steps for Upstreaming

- Built out-of-tree via `build-vmwgfx.sh` against pinned `illumos-drm` / `illumos-ddi` commits rather than integrated into the main `illumos-drm` build system / IPS packaging.
- `asm/vmware.h` inline asm constraint names (`[clow]` / `[chigh]`) should be renamed to match the corrected register assignments for readability.
- Needs broader testing across VMware Workstation/Fusion/ESXi versions, multi-monitor layouts, suspend/resume, memory pressure, and newer Mesa/libdrm builds.
- Userspace Xorg / `libdrm` / `xf86-video-vmware` / `libxatracker` pairing still needs clean packaging in `oi-userland` (currently tested with `libdrm 2.4.109` and `Mesa 21.3.9`).

## Licensing & Credits

- Based on [`illumos-drm`](https://code.aopc.cloud/illumos/illumos-drm) (MPL-2.0) and [`illumos-ddi`](https://code.aopc.cloud/illumos/illumos-ddi).
- Files under `usr/src/contrib/linux/` originate from the Linux `vmwgfx` driver (Broadcom / VMware) and retain their original `GPL-2.0 OR MIT` SPDX licenses and copyright headers.
- `illumos` glue and fixes in this PoC are contributed under `MIT OR MPL-2.0` to ease upstream review and integration.
