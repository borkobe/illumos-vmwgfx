#!/usr/bin/bash
set -u
export SYSINC=/usr/include CC=gcc
REPO=/export/src/illumos-drm
HERE="$REPO/usr/src/uts/intel/io/vmwgfx"
LINUX="$REPO/usr/src/contrib/linux"
OUT="$HERE/obj64"
mkdir -p "$OUT/obj"
. "$REPO/usr/src/uts/common/io/linuxkpi/kflags.sh"
CPPFLAGS="$LKPI_CPPFLAGS -DKBUILD_MODNAME=\"vmwgfx\" -nostdinc"
CPPFLAGS="$CPPFLAGS -I$HERE/illumos/include"
CPPFLAGS="$CPPFLAGS -I$REPO/usr/src/uts/common/io/linuxkpi/include"
CPPFLAGS="$CPPFLAGS -I$REPO/usr/src/uts/common"
CPPFLAGS="$CPPFLAGS -I$LINUX/include -I$LINUX/include/uapi"
CPPFLAGS="$CPPFLAGS -I$LINUX/drivers/gpu/drm/vmwgfx"
CPPFLAGS="$CPPFLAGS -I$LINUX/drivers/gpu/drm/vmwgfx/device_include"
CPPFLAGS="$CPPFLAGS -I$LINUX/drivers/gpu/drm"
CPPFLAGS="$CPPFLAGS -I/usr/include"
CPPFLAGS="$CPPFLAGS -include $HERE/config.h"
CPPFLAGS="$CPPFLAGS -include $REPO/usr/src/uts/common/io/linuxkpi/include/linux/kconfig.h"
CPPFLAGS="$CPPFLAGS -include $REPO/usr/src/uts/common/io/linuxkpi/include/lkpi/prologue.h"
CPPFLAGS="$CPPFLAGS -include $REPO/usr/src/uts/common/io/linuxkpi/include/lkpi/byteorder.h"
CFLAGS="$LKPI_CFLAGS -Wno-override-init -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter"

VMW_FILES="
vmwgfx_execbuf.c vmwgfx_gmr.c vmwgfx_kms.c vmwgfx_drv.c
vmwgfx_ioctl.c vmwgfx_resource.c vmwgfx_ttm_buffer.c
vmwgfx_cmd.c vmwgfx_irq.c vmwgfx_ldu.c
vmwgfx_overlay.c vmwgfx_gmrid_manager.c vmwgfx_fence.c
vmwgfx_bo.c vmwgfx_scrn.c vmwgfx_context.c
vmwgfx_surface.c vmwgfx_prime.c vmwgfx_mob.c vmwgfx_shader.c
vmwgfx_cmdbuf_res.c vmwgfx_cmdbuf.c vmwgfx_stdu.c
vmwgfx_cotable.c vmwgfx_so.c vmwgfx_binding.c vmwgfx_msg.c
vmwgfx_simple_resource.c vmwgfx_va.c vmwgfx_blit.c
vmwgfx_validation.c vmwgfx_page_dirty.c vmwgfx_streamoutput.c
vmwgfx_devcaps.c ttm_object.c vmwgfx_system_manager.c
vmwgfx_gem.c vmwgfx_vkms.c vmwgfx_cursor_plane.c
"
TTM_FILES="
ttm_tt.c ttm_bo.c ttm_bo_util.c ttm_module.c
ttm_execbuf_util.c ttm_range_manager.c ttm_resource.c
ttm_pool.c ttm_device.c ttm_sys_manager.c
"
ILL_FILES="
vmwgfx_illumos.c vmwgfx_illumos_mmap.c ttm_backup_illumos.c
"
OK=0; FAIL=0; OBJS=""
rm -f "$OUT/errors.log"
compile_one() {
  local src="$1" name="$2" b="${2%.c}"
  if gcc $CFLAGS $CPPFLAGS -DKBUILD_BASENAME="\"$b\"" -c "$src" -o "$OUT/obj/$b.o" 2>"$OUT/obj/$b.err"; then
    OK=$((OK+1))
    OBJS="$OBJS $OUT/obj/$b.o"
  else
    echo "FAIL $name ($(grep -c 'error:' "$OUT/obj/$b.err" || true) errors)"
    echo "=== $name ===" >> "$OUT/errors.log"
    grep -E 'error:|fatal error:' "$OUT/obj/$b.err" | head -n 15 >> "$OUT/errors.log"
    FAIL=$((FAIL+1))
  fi
}
for f in $VMW_FILES; do compile_one "$LINUX/drivers/gpu/drm/vmwgfx/$f" "$f"; done
for f in $TTM_FILES; do compile_one "$LINUX/drivers/gpu/drm/ttm/$f" "$f"; done
for f in $ILL_FILES; do compile_one "$HERE/illumos/$f" "$f"; done
echo "=== COMPILE SUMMARY: OK=$OK FAIL=$FAIL ==="
if [ "$FAIL" -gt 0 ]; then
  cat "$OUT/errors.log"
  exit 1
fi
echo "=== ALL 52 OBJECTS COMPILED! LINKING vmwgfx KERNEL MODULE ==="
DDI_MAPFILE=/export/src/gate/ddi.mapfile
FACADE_MAPFILE="$REPO/usr/src/uts/common/drm/drm_facade.mapfile"
LKPI_MAPFILE="$REPO/usr/src/uts/intel/linuxkpi/obj64/linuxkpi.mapfile"
HELPERS_MAPFILE="$REPO/usr/src/uts/common/io/drm_helpers/drm_helpers/drm_helpers.mapfile"
KMS_MAPFILE="$REPO/usr/src/uts/intel/drm_kms/obj64/drm_kms.mapfile"
/usr/bin/ld -ztype=kmod -N misc/drm_core -N misc/linuxkpi -N misc/drm_helpers -N misc/drm_kms -N misc/gfx_private \
  -z defs -M "$DDI_MAPFILE" -M "$FACADE_MAPFILE" -M "$LKPI_MAPFILE" -M "$HELPERS_MAPFILE" -M "$KMS_MAPFILE" -M "$HERE/private.mapfile" \
  -o "$OUT/vmwgfx" $OBJS
ls -lh "$OUT/vmwgfx"
