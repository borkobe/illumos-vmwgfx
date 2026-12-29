#include <linux/pci.h>
/*
 * SPDX-License-Identifier: MIT
 * User mappings of vmwgfx TTM buffer objects through misc/drm_core.
 */
#include <sys/mman.h>
#include <sys/sunddi.h>
#include <drm/drm_gem.h>
#include <drm/drm_facade.h>
#include <drm/ttm/ttm_bo.h>
#include <drm/ttm/ttm_tt.h>
#include <lkpi/umem_window.h>
#include "vmwgfx_drv.h"
#include "vmwgfx_bo.h"

struct vmw_illumos_view {
	struct vmw_bo *vbo;
	bool vram;
	u64 bar_off;
	int err;
};

static int
vmw_illumos_fault_errno(int r)
{
	if (r == 0)
		return (0);
	if (r == -ERESTARTSYS || r == -EINTR)
		return (EINTR);
	if (r == -ENOMEM)
		return (EAGAIN);
	return (EFAULT);
}

void *
vmw_illumos_gem_umem(struct drm_gem_object *gobj)
{
	struct vmw_bo *vbo = to_vmw_bo(gobj);
	struct lkpi_umem_window *w = READ_ONCE(vbo->illumos_window);

	if (w == NULL) {
		w = lkpi_umem_window_create(vbo->tbo.base.size);
		if (w == NULL)
			return (NULL);
		WRITE_ONCE(vbo->illumos_window, w);
	}
	return (lkpi_umem_window_cookie(w));
}

int
vmw_illumos_gem_mapped(struct drm_gem_object *gobj,
    struct drm_illumos_mapping *map)
{
	struct vmw_bo *vbo = to_vmw_bo(gobj);
	(void) map;

	if (vbo->illumos_view_vram)
		WRITE_ONCE(vbo->illumos_remap_pending, true);
	return (0);
}

static void
vmw_illumos_point_piece(struct drm_illumos_mapping *map, void *arg)
{
	struct vmw_illumos_view *v = arg;
	struct vmw_bo *vbo = v->vbo;
	struct vmw_private *dev_priv = vmw_priv(vbo->tbo.base.dev);
	struct pci_dev *pdev = to_pci_dev(dev_priv->drm.dev);
	devmap_cookie_t dhp = drm_illumos_mapping_cookie(map);
	offset_t ooff = (offset_t)drm_illumos_mapping_object_offset(map);
	size_t len = drm_illumos_mapping_len(map);
	ddi_device_acc_attr_t acc = {
		.devacc_attr_version = DDI_DEVICE_ATTR_V0,
		.devacc_attr_endian_flags = DDI_NEVERSWAP_ACC,
		.devacc_attr_dataorder = DDI_STRICTORDER_ACC,
	};
	int bar = (dev_priv->pci_id == VMWGFX_PCI_ID_SVGA3) ? 2 : 1;
	int r;

	vbo->illumos_view_vram = v->vram;
	vbo->illumos_bar_off = v->bar_off;
	vbo->illumos_remap_pending = false;

	if (v->vram) {
		acc.devacc_attr_dataorder = DDI_MERGING_OK_ACC;
		r = devmap_devmem_remap(dhp, pdev->dev.lkpi_dip,
		    (uint_t)pdev->lkpi_regnum[bar],
		    (offset_t)v->bar_off + ooff, len, PROT_ALL, 0, &acc);
	} else {
		r = devmap_umem_remap(dhp, pdev->dev.lkpi_dip,
		    lkpi_umem_window_cookie(vbo->illumos_window), ooff, len,
		    PROT_ALL, 0, &acc);
	}
	if (r != DDI_SUCCESS && v->err == 0) {
		v->err = EFAULT;
		vbo->illumos_remap_pending = true;
	}
}

int
vmw_illumos_gem_access(struct drm_gem_object *gobj,
    struct drm_illumos_mapping *map, struct drm_illumos_fault *fault)
{
	struct vmw_bo *vbo = to_vmw_bo(gobj);
	struct ttm_buffer_object *bo = &vbo->tbo;
	struct ttm_operation_ctx ctx = { .interruptible = true };
	struct lkpi_umem_window *w = READ_ONCE(vbo->illumos_window);
	struct vmw_illumos_view v = { .vbo = vbo };
	long lret;
	int r;

	(void) map;
	if (w == NULL || bo->type == ttm_bo_type_sg)
		return (EFAULT);
	r = dma_resv_lock_interruptible(bo->base.resv, NULL);
	if (r != 0)
		return (vmw_illumos_fault_errno(r));

	lret = dma_resv_wait_timeout(bo->base.resv, DMA_RESV_USAGE_KERNEL,
	    true, MAX_SCHEDULE_TIMEOUT);
	if (lret < 0) {
		r = (int)lret;
		goto out;
	}

	if (bo->resource != NULL && bo->resource->mem_type == TTM_PL_VRAM) {
		v.vram = true;
		v.bar_off = (u64)bo->resource->start << PAGE_SHIFT;
	} else {
		if (bo->ttm == NULL || bo->ttm->pages == NULL) {
			r = -EFAULT;
			goto out;
		}
		r = ttm_bo_populate(bo, &ctx);
		if (r != 0)
			goto out;
		if (!lkpi_umem_window_loaded(w)) {
			r = lkpi_umem_window_load(w, bo->ttm->pages,
			    bo->ttm->num_pages);
			if (r != 0)
				goto out;
		}
	}

	if (v.vram != vbo->illumos_view_vram ||
	    (v.vram && v.bar_off != vbo->illumos_bar_off) ||
	    READ_ONCE(vbo->illumos_remap_pending)) {
		drm_illumos_gem_foreach_mapping(gobj,
		    vmw_illumos_point_piece, &v);
		if (v.err != 0) {
			dma_resv_unlock(bo->base.resv);
			return (v.err);
		}
	}

	r = drm_illumos_fault_load(fault);
	dma_resv_unlock(bo->base.resv);
	return (r);
out:
	dma_resv_unlock(bo->base.resv);
	return (vmw_illumos_fault_errno(r));
}

static void
vmw_illumos_unload_piece(struct drm_illumos_mapping *map, void *arg)
{
	(void) arg;
	(void) drm_illumos_mapping_unload(map);
}

void
ttm_bo_illumos_unmap_virtual(struct ttm_buffer_object *bo)
{
	struct vmw_bo *vbo = to_vmw_bo(&bo->base);
	struct lkpi_umem_window *w = READ_ONCE(vbo->illumos_window);

	if (w == NULL)
		return;
	drm_illumos_gem_foreach_mapping(&bo->base,
	    vmw_illumos_unload_piece, NULL);
	lkpi_umem_window_unload(w);
}

void
vmw_illumos_bo_fini(struct vmw_bo *vbo)
{
	lkpi_umem_window_destroy(vbo->illumos_window);
	vbo->illumos_window = NULL;
}

int
drm_prime_sg_to_page_array(struct sg_table *sgt, struct page **pages,
    int max_entries)
{
	struct scatterlist *sg;
	unsigned int i, j;
	int n = 0;

	for_each_sgtable_sg(sgt, sg, i) {
		unsigned int npages = PAGE_ALIGN(sg->offset + sg->length) >> PAGE_SHIFT;
		struct page *p = sg_page(sg);
		for (j = 0; j < npages && n < max_entries; j++)
			pages[n++] = p + j;
	}
	return (n == max_entries ? 0 : -EINVAL);
}
