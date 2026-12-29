#ifndef _VMW_ASM_VMWARE_H
#define _VMW_ASM_VMWARE_H

#include <linux/types.h>
#include <linux/bits.h>

#define VMWARE_HYPERVISOR_HB		BIT(0)
#define VMWARE_HYPERVISOR_OUT		BIT(1)
#define VMWARE_HYPERVISOR_PORT		0x5658U
#define VMWARE_HYPERVISOR_PORT_HB	(VMWARE_HYPERVISOR_PORT | VMWARE_HYPERVISOR_HB)
#define VMWARE_HYPERVISOR_MAGIC		0x564d5868U
#define VMWARE_CMD_GETVERSION		10
#define VMWARE_CMD_GETHZ		45
#define VMWARE_CMD_GETVCPU_INFO		68
#define VMWARE_PORT_CMD_MSG		30
#define VMWARE_PORT_CMD_HB_MSG		0
#define MESSAGE_STATUS_SUCCESS		0x0001
#define MESSAGE_STATUS_DORECV		0x0002
#define MESSAGE_STATUS_CPT		0x0010
#define MESSAGE_STATUS_HB		0x0080

static inline unsigned long
vmware_hypercall1(unsigned long cmd, unsigned long in1)
{
	unsigned long out0;
	__asm__ __volatile__("movw %[port], %%dx\n\t"
			     "inl (%%dx), %%eax"
	    : "=a"(out0)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(in1), "c"(cmd), "d"(0)
	    : "cc", "memory");
	return out0;
}

static inline unsigned long
vmware_hypercall3(unsigned long cmd, unsigned long in1, u32 *out1, u32 *out2)
{
	unsigned long out0;
	__asm__ __volatile__("movw %[port], %%dx\n\t"
			     "inl (%%dx), %%eax"
	    : "=a"(out0), "=b"(*out1), "=c"(*out2)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(in1), "c"(cmd), "d"(0)
	    : "cc", "memory");
	return out0;
}

static inline unsigned long
vmware_hypercall5(unsigned long cmd, unsigned long in1,
    unsigned long in3, unsigned long in4, unsigned long in5,
    u32 *out2)
{
	unsigned long out0;
	__asm__ __volatile__("movw %[port], %%dx\n\t"
			     "inl (%%dx), %%eax"
	    : "=a"(out0), "=c"(*out2)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(in1), "c"(cmd), "d"(in3),
	      "S"(in4), "D"(in5)
	    : "cc", "memory");
	return out0;
}

static inline unsigned long
vmware_hypercall6(unsigned long cmd, unsigned long in1,
    unsigned long in3, u32 *out2, u32 *out3, u32 *out4, u32 *out5)
{
	unsigned long out0;
	__asm__ __volatile__("movw %[port], %%dx\n\t"
			     "inl (%%dx), %%eax"
	    : "=a"(out0), "=c"(*out2), "=d"(*out3), "=S"(*out4), "=D"(*out5)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(in1), "c"(cmd), "d"(in3)
	    : "cc", "memory");
	return out0;
}

static inline unsigned long
vmware_hypercall7(unsigned long cmd, unsigned long in1,
    unsigned long in3, unsigned long in4, unsigned long in5,
    u32 *out1, u32 *out2, u32 *out3)
{
	unsigned long out0;
	__asm__ __volatile__("movw %[port], %%dx\n\t"
			     "inl (%%dx), %%eax"
	    : "=a"(out0), "=b"(*out1), "=c"(*out2), "=d"(*out3)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(in1), "c"(cmd), "d"(in3),
	      "S"(in4), "D"(in5)
	    : "cc", "memory");
	return out0;
}

static inline unsigned long
vmware_hypercall_hb_out(unsigned long cmd, unsigned long len,
    unsigned long channel, unsigned long bp,
    unsigned long cookie_low, unsigned long cookie_high,
    u32 *out_ebx)
{
	unsigned long out0;
	__asm__ __volatile__("pushq %%rbp\n\t"
			     "movq %[clow], %%rbp\n\t"
			     "movw %[port], %%dx\n\t"
			     "cld; rep; outsb\n\t"
			     "popq %%rbp"
	    : "=a"(out0), "=b"(*out_ebx)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT_HB),
	      [clow]"r"(cookie_high),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(cmd), "c"(len), "d"(channel),
	      "S"(bp), "D"(cookie_low)
	    : "cc", "memory");
	return out0;
}

static inline unsigned long
vmware_hypercall_hb_in(unsigned long cmd, unsigned long len,
    unsigned long channel, unsigned long cookie_high,
    unsigned long bp, unsigned long cookie_low,
    u32 *out_ebx)
{
	unsigned long out0;
	__asm__ __volatile__("pushq %%rbp\n\t"
			     "movq %[chigh], %%rbp\n\t"
			     "movw %[port], %%dx\n\t"
			     "cld; rep; insb\n\t"
			     "popq %%rbp"
	    : "=a"(out0), "=b"(*out_ebx)
	    : [port]"i"(VMWARE_HYPERVISOR_PORT_HB),
	      [chigh]"r"(cookie_low),
	      "a"(VMWARE_HYPERVISOR_MAGIC),
	      "b"(cmd), "c"(len), "d"(channel),
	      "S"(cookie_high), "D"(bp)
	    : "cc", "memory");
	return out0;
}
#endif
