#ifndef _VMW_DRM_MODULE_H
#define _VMW_DRM_MODULE_H
#include <linux/module.h>
#include <linux/pci.h>
#define drm_module_pci_driver(__pci_drv) \
	static int __init __vmw_pci_init(void) { return pci_register_driver(&(__pci_drv)); } \
	static void __exit __vmw_pci_exit(void) { pci_unregister_driver(&(__pci_drv)); } \
	module_init(__vmw_pci_init); \
	module_exit(__vmw_pci_exit);
#endif
