# illumos-vmwgfx (Proof of Concept)

Proof-of-concept port of the Linux `vmwgfx` DRM/KMS/SVGA3D kernel driver to **OpenIndiana / illumos**, built on top of [`illumos-drm`](https://code.aopc.cloud/illumos/illumos-drm) and [`illumos-ddi`](https://code.aopc.cloud/illumos/illumos-ddi).

## What Works

- Attaches to VMware SVGA II / SVGA3D (`pci15ad,405`) via `misc/drm_core`, `misc/linuxkpi`, `misc/drm_helpers`, `misc/drm_kms`, and `misc/gfx_private`.
- Hardware-accelerated **SVGA3D / OpenGL 4.1** verified on OpenIndiana Hipster `2026.10` (`illumos-f0c8390bf3`, x86_64) with `libdrm` and `Mesa 21.3.9`.
- **DRI3 3D** working end-to-end (kernel PRIME DMA-BUF export/import via `drm_core` + `vmwgfx_surface.c`, Xorg `vmware` DDX, and Mesa clients).
- Working **synced/ungrabbed VMware hardware cursor** (`SVGA_CMD_DEFINE_ALPHA_CURSOR`) shape updates across `left_ptr`, `xterm`, `hand2`, `watch`, resize arrows, etc.
- `O(log n)` augmented RB-tree free-slot allocation in `linuxkpi`'s XArray/IDR (`lkpi_xarray.c`), eliminating `512–1024 us` linear-scan stalls per `vmw_execbuf_ioctl`.
- Clean VKMS vblank timing (`guestinfo.vmwgfx.vkms_enable = "TRUE"`) without stalling damage-only updates or `vblank_mode=0` clients.
- Zero `Failed to send message to host.` / `wrong cookie` errors after fixing the VMware hypercall register mapping.

## Disclaimer: What Is Required for DRI3 to Work

> **Important:** Loading `vmwgfx` alone is **not** enough for end-to-end DRI3. Both kernel-side ABI alignment and userspace Xorg/Mesa pieces are required:
>
> 1. **Rebuild and install all 5 kernel modules together** (`drm_core`, `linuxkpi`, `drm_helpers`, `drm_kms`, and `vmwgfx`). Because `struct drm_driver` grows from `168` to `176` bytes to add `illumos_prime_lookup`, mixing old and new modules will break the ABI and fail to boot. Always create a backup Boot Environment (`beadm create`) and run `bootadm update-archive` before rebooting.
> 2. **Enable VKMS vblank in the VM's `.vmx` file:**
>    ```text
>    guestinfo.vmwgfx.vkms_enable = "TRUE"
>    ```
> 3. **Configure Xorg (`xorg/20-vmwgfx.conf` → `/etc/X11/xorg.conf.d/20-vmwgfx.conf`)** with `Driver "vmware"` and `Option "DRI" "true"`. Keep `DirectPresents` disabled (default), because enabling it causes `Present readback error Invalid argument.` on STDU.
> 4. **Install compatible userspace components:** `libdrm` (built with `vmwgfx`/PRIME support), `xf86-video-vmware` (`vmware_drv.so`), `libxatracker` (`Gallium3D XA 2.5.0`), and `Mesa` (`vmwgfx_dri.so`). Without a working `libxatracker` / `vmware_drv.so` pair, Xorg reports `Failed to verify XA surface sharing for DRI3`.
> 5. **Client-side Mesa `21.3.9` workaround (`imageFromFds image extension not found`):** Even when Xorg logs `Direct rendering (DRI3 3D) is enabled.`, Mesa `21.3.9`'s `svga_get_param(PIPE_CAP_DMABUF)` returns `0`, causing `dri2_init_screen_extensions+0x1d7` in `vmwgfx_dri.so` to skip `drmGetCap(DRM_CAP_PRIME)`. Either update Mesa to a newer build that exposes it, or on the exact `Mesa 21.3.9` binary used here, break any hardlink to `swrast_dri.so` / `kms_swrast_dri.so` and change the `jne` at file offset `0x3a2976` (`0x75`) to `jmp` (`0xeb`) in each installed copy of `vmwgfx_dri.so` (e.g. `/usr/lib/xorg/modules/dri/amd64/vmwgfx_dri.so` and `/opt/mesa-svga/lib/dri/vmwgfx_dri.so`). Back up the original `.so` first; this offset is specific to the tested build and will differ on other builds.
> 6. **Verify in `/var/log/Xorg.0.log`:**
>    ```text
>    (II) vmware(0): Gallium3D XA version: 2.5.0.
>    (--) vmware(0): Render acceleration is enabled.
>    (**) vmware(0): Direct rendering (DRI2 3D) is enabled.
>    (**) vmware(0): Direct rendering (DRI3 3D) is enabled.
>    (==) vmware(0): Direct presents are disabled.
>    ```

## Verified Benchmarks

| Test | Result |
| --- | --- |
| `drmWaitVBlank` (60 cycles) | `60/60` in `1.000 s` (`59.98 Hz`, min `15.63` / avg `16.67` / max `17.68 ms`) |
| `glxgears` (`vblank_mode=3`, DRI3) | `303 frames / 5.0 s = 60.487 FPS` |
| `glxgears` (`vblank_mode=0`, DRI3) | `1353.381 FPS` (up from `1067.270 FPS` before `lkpi_xarray.c` fix) |
| `lkpi_xa_find_free` (live) | `2–4 us` (down from `512–1024 us`) |
| `vmw_execbuf_ioctl` (live) | `64–128 us` (down from `512–1024 us`) |
| `xa_surface_handle` → `unref` → `GB_SURFACE_REF` | `100/100` pass, clean `dmesg` |
| Hardware cursor test (5 shapes + 20 moves) | `16` `SVGA_CMD_DEFINE_ALPHA_CURSOR` command-buffer commits across distinct shapes/hotspots |
| `gbench 300x300` (`vblank_mode=0`) | `1343.11 FPS` (`avg 0.53 ms`) |
| `gbench 1280x720` (`vblank_mode=0`) | `1655.87 FPS` (`avg 0.60 ms`) |
| `gbench 1280x720` (default) | `1422.85 FPS` (`avg 0.58 ms`) |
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
4. **DRI3 / PRIME DMA-BUF surface sharing (`usr/src/uts/common/drm/drm_drv.h`, `drm-core/`, `drm-facade*/`, `vmwgfx_drv.{c,h}`, `vmwgfx_surface.c`):**
   - Added `illumos_prime_lookup` to `struct drm_driver` (`168 → 176` bytes) so `PRIME_HANDLE_TO_FD` can fall back from `gem.lookup()` to driver-managed objects (TTM user surfaces).
   - Wrapped exported `ttm_base_object` surfaces in a cycle-free proxy GEM object (`vmw_illumos_prime_srf` with `.free` and `.illumos_umem`), keeping `user_srf->prime.base` alive after `xa_surface_unref()` until the DMA-BUF fd closes; `vmw_buffer_prime_to_surface_base()` imports the proxy directly.
   - **Important:** Because `struct drm_driver` grows from `168` to `176` bytes, `linuxkpi` (`struct lkpi_drm_driver` embeds `struct drm_driver` before `link`), `drm_helpers`, `drm_core`, `drm_kms`, and `vmwgfx` must all be rebuilt together.
5. **`O(log n)` XArray/IDR free-slot allocation (`usr/src/uts/common/io/linuxkpi/src/lkpi_xarray.c`):**
   - Added an internal subtree node count (`xn_size`) maintained via `rb_insert_augmented` / `rb_erase_augmented` (zero `struct xarray` / `struct idr` ABI change; `linuxkpi.mapfile` is byte-identical).
   - Replaced the linear `rb_next()` scan in `lkpi_xa_find_free()` with an overflow-free `O(log n)` search. Passed all `44/44` host tests (`1,521` checks) plus a 50,000-op randomized check and 20,000-entry benchmark (`184 ns` avg, `509 ns` with holes).
6. **Synced/ungrabbed hardware cursor updates (`usr/src/contrib/linux/drivers/gpu/drm/vmwgfx/vmwgfx_cursor_plane.c`):**
   - On illumos, `clean_record_shared_mapping_range()` in `vmwgfx_page_dirty.c` is stubbed to return `0`, so `vmw_bo_dirty_scan()` / `vmw_cursor_buffer_changed()` always returned `false` after the initial cursor upload, freezing VMware's hardware cursor shape.
   - Added a spinlock-protected `#ifdef __illumos__` cache comparing the mapped cursor image (`bo`, dimensions, hotspot, and pixels up to `128×128×4` bytes) so shape changes re-upload while unchanged moves skip redundant uploads.
   - Forced `VMW_CURSOR_UPDATE_GB_ONLY` under `#ifdef __illumos__` to send `SVGA_CMD_DEFINE_ALPHA_CURSOR` over the command stream instead of reusing `SVGA_REG_CURSOR_MOBID` with a single MOB, and added `bo->map.virtual` guard plus `vps->cursor.legacy.hotspot_{x,y}` handling in that branch.
7. **illumos integration layer (`usr/src/uts/intel/io/vmwgfx/`):**
   - `illumos/vmwgfx_illumos.c`, `illumos/vmwgfx_illumos_mmap.c`, `illumos/ttm_backup_illumos.c`
   - Minimal shim headers under `illumos/include/`
   - `config.h`, `private.mapfile`, and standalone `build-vmwgfx.sh` (compiles 52 objects and links `obj64/vmwgfx`)

## Repository Layout

```text
usr/src/uts/common/drm/drm_drv.h               # illumos_prime_lookup hook (struct drm_driver = 176 B)
usr/src/uts/common/io/drm/                     # Rust drm_core / drm-core / drm-facade PRIME fallback
usr/src/uts/common/io/linuxkpi/src/lkpi_xarray.c  # O(log n) augmented RB-tree find_free
usr/src/uts/intel/io/vmwgfx/                   # illumos glue, shim headers, build script, mapfile
usr/src/contrib/linux/drivers/gpu/drm/vmwgfx/  # Linux vmwgfx sources with __illumos__, DRI3, cursor, VKMS/KMS fixes
usr/src/contrib/linux/include/uapi/drm/vmwgfx_drm.h
xorg/20-vmwgfx.conf                            # Sample Xorg config for vmware DDX + DRI
```

## Base Revisions

This PoC was built and tested against:

- `https://code.aopc.cloud/illumos/illumos-drm.git` @ `86fdf92` (`ttm: release a ghost reservation when fence reservation fails`)
- `https://code.aopc.cloud/illumos/illumos-ddi.git` @ `e394299`

## Building & Installing (PoC Workflow)

1. Build `illumos-drm` (and `illumos-ddi`) in `/export/src/illumos-drm` (with `ddi.mapfile` at `/export/src/gate/ddi.mapfile`).
2. Overlay the `usr/` directory from this repository into `/export/src/illumos-drm/`.
3. Rebuild `drm_core`, `linuxkpi`, `drm_helpers`, and `drm_kms` (required because `struct drm_driver` grew from `168` to `176` bytes), then build the `vmwgfx` kernel module:
   ```bash
   /export/src/illumos-drm/usr/src/uts/intel/io/vmwgfx/build-vmwgfx.sh
   ```
4. Install the updated kernel modules (`drm_core`, `linuxkpi`, `drm_helpers`, `drm_kms`, and `/kernel/drv/amd64/vmwgfx`), register the PCI alias (`pci15ad,405`), copy `xorg/20-vmwgfx.conf` to `/etc/X11/xorg.conf.d/20-vmwgfx.conf`, and update the boot archive:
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
- Client-side Mesa `21.3.9` requires either a newer Mesa or the `vmwgfx_dri.so` workaround described in [Disclaimer: What Is Required for DRI3 to Work](#disclaimer-what-is-required-for-dri3-to-work).
- Keep `DirectPresents` disabled (default in `xorg/20-vmwgfx.conf`), as enabling it causes `Present readback error Invalid argument.` on STDU.
- `asm/vmware.h` inline asm constraint names (`[clow]` / `[chigh]`) should be renamed to match the corrected register assignments for readability.
- `vmwgfx_cursor_plane.c` caches up to `128×128×4` bytes as a workaround for stubbed PTE dirty-page tracking (`clean_record_shared_mapping_range()` in `vmwgfx_page_dirty.c`); proper dirty tracking would remove the need for the pixel cache.
- Needs broader testing across VMware Workstation/Fusion/ESXi versions, multi-monitor layouts, suspend/resume, memory pressure, and newer Mesa/libdrm builds.
- Userspace Xorg / `libdrm` / `xf86-video-vmware` / `libxatracker` pairing still needs clean packaging in `oi-userland` (currently tested with `libdrm 2.4.134` and `Mesa 21.3.9`; `glxinfo` still reports hardcoded `Video memory: 1MB` in Mesa `21.3.9`).

## Licensing & Credits

- Based on [`illumos-drm`](https://code.aopc.cloud/illumos/illumos-drm) (MPL-2.0) and [`illumos-ddi`](https://code.aopc.cloud/illumos/illumos-ddi).
- Files under `usr/src/contrib/linux/` originate from the Linux `vmwgfx` driver (Broadcom / VMware) and retain their original `GPL-2.0 OR MIT` SPDX licenses and copyright headers.
- `illumos` glue and fixes in this PoC are contributed under `MIT OR MPL-2.0` to ease upstream review and integration.
