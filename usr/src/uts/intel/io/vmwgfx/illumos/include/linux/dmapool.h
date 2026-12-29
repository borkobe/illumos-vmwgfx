#ifndef _VMW_DMAPOOL_H
#define _VMW_DMAPOOL_H
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>

struct dma_pool {
	struct device *dev;
	size_t size;
	size_t align;
	char name[32];
};

static inline struct dma_pool *
dma_pool_create(const char *name, struct device *dev, size_t size,
    size_t align, size_t allocation)
{
	struct dma_pool *pool = kzalloc(sizeof(*pool), GFP_KERNEL);
	(void)allocation;
	if (!pool)
		return NULL;
	pool->dev = dev;
	pool->size = size ? size : 1;
	pool->align = align;
	if (name)
		strncpy(pool->name, name, sizeof(pool->name) - 1);
	return pool;
}

static inline void
dma_pool_destroy(struct dma_pool *pool)
{
	kfree(pool);
}

static inline void *
dma_pool_alloc(struct dma_pool *pool, gfp_t mem_flags, dma_addr_t *handle)
{
	return dma_alloc_coherent(pool->dev, pool->size, handle, mem_flags);
}

static inline void *
dma_pool_zalloc(struct dma_pool *pool, gfp_t mem_flags, dma_addr_t *handle)
{
	void *p = dma_alloc_coherent(pool->dev, pool->size, handle, mem_flags);
	if (p)
		memset(p, 0, pool->size);
	return p;
}

static inline void
dma_pool_free(struct dma_pool *pool, void *vaddr, dma_addr_t addr)
{
	dma_free_coherent(pool->dev, pool->size, vaddr, addr);
}
#endif
