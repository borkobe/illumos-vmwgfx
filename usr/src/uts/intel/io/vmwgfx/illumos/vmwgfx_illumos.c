/*
 * SPDX-License-Identifier: MIT
 * illumos kernel module glue for VMware SVGA (vmwgfx) on illumos-drm.
 */
#include <sys/stat.h>
#include <sys/ddi.h>
#include <sys/sunddi.h>
#include <sys/errno.h>
#include <linux/pci.h>
#include <linux/module.h>
#include <lkpi/version.h>
#include <drm/drm_facade.h>

extern int lkpi_module_init(void);
extern void lkpi_module_exit(void);

#define VMW_CON_MINOR_BASE 256
#define VMW_CON_MINOR_MAX  64

static struct pci_driver *vmwgfx_pci_driver;
static dev_info_t *vmwgfx_con_dip;

static boolean_t
vmw_con_minor(dev_t dev)
{
	minor_t m = getminor(dev);
	return (m >= VMW_CON_MINOR_BASE &&
	    m < VMW_CON_MINOR_BASE + VMW_CON_MINOR_MAX);
}

static int
vmw_con_open(dev_t *devp, int flag, int otyp, cred_t *credp)
{
	if (vmw_con_minor(*devp))
		return (otyp == OTYP_CHR ? 0 : EINVAL);
	return (drm_open(devp, flag, otyp, credp));
}

static int
vmw_con_close(dev_t dev, int flag, int otyp, cred_t *credp)
{
	if (vmw_con_minor(dev))
		return (0);
	return (drm_close(dev, flag, otyp, credp));
}

static int
vmw_con_read(dev_t dev, struct uio *uiop, cred_t *credp)
{
	if (vmw_con_minor(dev))
		return (0);
	return (drm_read(dev, uiop, credp));
}

static int
vmw_con_ioctl(dev_t dev, int cmd, intptr_t arg, int mode, cred_t *credp,
    int *rvalp)
{
	if (vmw_con_minor(dev))
		return (ENOTTY);
	return (drm_ioctl(dev, cmd, arg, mode, credp, rvalp));
}

static int
vmw_con_chpoll(dev_t dev, short events, int anyyet, short *reventsp,
    struct pollhead **phpp)
{
	if (vmw_con_minor(dev))
		return (ENXIO);
	return (drm_chpoll(dev, events, anyyet, reventsp, phpp));
}

static int
vmw_con_devmap(dev_t dev, devmap_cookie_t dhp, offset_t off, size_t len,
    size_t *maplen, uint_t model)
{
	if (vmw_con_minor(dev))
		return (ENODEV);
	return (drm_devmap(dev, dhp, off, len, maplen, model));
}

static int
vmw_con_segmap(dev_t dev, off_t off, struct as *asp, caddr_t *addrp,
    off_t len, uint_t prot, uint_t maxprot, uint_t flags, cred_t *credp)
{
	if (vmw_con_minor(dev))
		return (ENODEV);
	return (drm_segmap(dev, off, asp, addrp, len, prot, maxprot, flags,
	    credp));
}

static int
vmw_con_getinfo(dev_info_t *dip, ddi_info_cmd_t cmd, void *arg,
    void **resultp)
{
	dev_t dev = (dev_t)(uintptr_t)arg;

	if (!vmw_con_minor(dev))
		return (drm_getinfo(dip, cmd, arg, resultp));
	switch (cmd) {
	case DDI_INFO_DEVT2DEVINFO:
		*resultp = vmwgfx_con_dip;
		return (vmwgfx_con_dip != NULL ? DDI_SUCCESS : DDI_FAILURE);
	case DDI_INFO_DEVT2INSTANCE:
		*resultp = (void *)(uintptr_t)(getminor(dev) -
		    VMW_CON_MINOR_BASE);
		return (DDI_SUCCESS);
	default:
		return (DDI_FAILURE);
	}
}

static int
vmwgfx_illumos_attach(dev_info_t *dip, ddi_attach_cmd_t cmd)
{
	int inst = ddi_get_instance(dip);
	char name[16];
	boolean_t created_con = B_FALSE;
	int ret;

	if (vmwgfx_pci_driver == NULL)
		return (DDI_FAILURE);
	if (cmd == DDI_ATTACH && inst >= 0 && inst < VMW_CON_MINOR_MAX) {
		(void) snprintf(name, sizeof (name), "gfx%d", inst);
		if (ddi_create_minor_node(dip, name, S_IFCHR,
		    VMW_CON_MINOR_BASE + inst, DDI_NT_DISPLAY, 0) ==
		    DDI_SUCCESS) {
			vmwgfx_con_dip = dip;
			created_con = B_TRUE;
		}
	}
	ret = lkpi_pci_attach(dip, cmd, vmwgfx_pci_driver);
	if (ret != DDI_SUCCESS && created_con) {
		(void) snprintf(name, sizeof (name), "gfx%d", inst);
		ddi_remove_minor_node(dip, name);
		if (vmwgfx_con_dip == dip)
			vmwgfx_con_dip = NULL;
	}
	return (ret);
}

static int
vmwgfx_illumos_detach(dev_info_t *dip, ddi_detach_cmd_t cmd)
{
	int ret;

	if (vmwgfx_pci_driver == NULL)
		return (DDI_FAILURE);
	ret = lkpi_pci_detach(dip, cmd, vmwgfx_pci_driver);
	if (cmd == DDI_DETACH && ret == DDI_SUCCESS && vmwgfx_con_dip == dip) {
		char name[16];
		(void) snprintf(name, sizeof (name), "gfx%d",
		    ddi_get_instance(dip));
		ddi_remove_minor_node(dip, name);
		vmwgfx_con_dip = NULL;
	}
	return (ret);
}

static struct cb_ops vmwgfx_cb_ops = {
	.cb_open = vmw_con_open,
	.cb_close = vmw_con_close,
	.cb_strategy = nodev,
	.cb_print = nodev,
	.cb_dump = nodev,
	.cb_read = vmw_con_read,
	.cb_write = nodev,
	.cb_ioctl = vmw_con_ioctl,
	.cb_devmap = vmw_con_devmap,
	.cb_mmap = nodev,
	.cb_segmap = vmw_con_segmap,
	.cb_chpoll = vmw_con_chpoll,
	.cb_prop_op = ddi_prop_op,
	.cb_str = NULL,
	.cb_flag = D_NEW | D_MP | D_64BIT | D_DEVMAP,
	.cb_rev = CB_REV,
	.cb_aread = nodev,
	.cb_awrite = nodev
};

static struct dev_ops vmwgfx_dev_ops = {
	.devo_rev = DEVO_REV,
	.devo_refcnt = 0,
	.devo_getinfo = vmw_con_getinfo,
	.devo_identify = nulldev,
	.devo_probe = nulldev,
	.devo_attach = vmwgfx_illumos_attach,
	.devo_detach = vmwgfx_illumos_detach,
	.devo_reset = nodev,
	.devo_cb_ops = &vmwgfx_cb_ops,
	.devo_bus_ops = NULL,
	.devo_power = NULL,
	.devo_quiesce = ddi_quiesce_not_supported,
};

static struct modldrv vmwgfx_modldrv = {
	.drv_modops = &mod_driverops,
	.drv_linkinfo = "VMware SVGA3D DRM/KMS (vmwgfx)",
	.drv_dev_ops = &vmwgfx_dev_ops,
};

static struct modlinkage vmwgfx_modlinkage = {
	.ml_rev = MODREV_1,
	.ml_linkage = { &vmwgfx_modldrv, NULL },
};

int
_init(void)
{
	int ret;

	if ((ret = drm_facade_check("vmwgfx")) != 0)
		return (ret);
	if ((ret = linuxkpi_check("vmwgfx", LINUXKPI_ABI)) != 0)
		return (ret);
	if ((ret = lkpi_module_init()) != 0) {
		cmn_err(CE_WARN, "vmwgfx: module init failed (%d)", ret);
		goto fail;
	}
	vmwgfx_pci_driver = lkpi_pci_driver_lookup("vmwgfx");
	if (vmwgfx_pci_driver == NULL) {
		cmn_err(CE_WARN, "vmwgfx: registered no PCI driver");
		lkpi_module_exit();
		goto fail;
	}
	if ((ret = mod_install(&vmwgfx_modlinkage)) != 0) {
		vmwgfx_pci_driver = NULL;
		lkpi_module_exit();
		lkpi_module_quiesce(&vmwgfx_modlinkage);
		return (ret);
	}
	return (0);
fail:
	lkpi_module_quiesce(&vmwgfx_modlinkage);
	return (EINVAL);
}

int
_fini(void)
{
	int ret;

	if ((ret = mod_remove(&vmwgfx_modlinkage)) != 0)
		return (ret);
	vmwgfx_pci_driver = NULL;
	lkpi_module_exit();
	lkpi_module_quiesce(&vmwgfx_modlinkage);
	return (0);
}

int
_info(struct modinfo *mi)
{
	return (mod_info(&vmwgfx_modlinkage, mi));
}
