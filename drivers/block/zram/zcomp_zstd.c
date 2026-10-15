/*
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version
 * 2 of the License, or (at your option) any later version.
 */

#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/percpu.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/zstd.h>

#include "zcomp_zstd.h"

#define ZCOMP_ZSTD_LEVEL 3

struct zcomp_zstd_cctx {
	ZSTD_CCtx *cctx;
	ZSTD_parameters params;
	void *wksp;
};

struct zcomp_zstd_dctx {
	ZSTD_DCtx *dctx;
	void *wksp;
};

static DEFINE_MUTEX(zcomp_zstd_lock);
static struct zcomp_zstd_dctx __percpu *zcomp_zstd_dctxs;

static void zcomp_zstd_free_dctxs(struct zcomp_zstd_dctx __percpu *dctxs)
{
	int cpu;

	for_each_possible_cpu(cpu)
		vfree(per_cpu_ptr(dctxs, cpu)->wksp);
	free_percpu(dctxs);
}

static int zcomp_zstd_init_dctxs(void)
{
	struct zcomp_zstd_dctx __percpu *dctxs;
	size_t size = ZSTD_DCtxWorkspaceBound();
	int cpu;

	if (zcomp_zstd_dctxs)
		return 0;

	dctxs = alloc_percpu(struct zcomp_zstd_dctx);
	if (!dctxs)
		return -ENOMEM;

	for_each_possible_cpu(cpu) {
		struct zcomp_zstd_dctx *dctx = per_cpu_ptr(dctxs, cpu);

		dctx->wksp = vzalloc(size);
		if (!dctx->wksp)
			goto err;

		dctx->dctx = ZSTD_initDCtx(dctx->wksp, size);
		if (!dctx->dctx)
			goto err;
	}

	zcomp_zstd_dctxs = dctxs;
	return 0;

err:
	zcomp_zstd_free_dctxs(dctxs);
	return -ENOMEM;
}

static void *zcomp_zstd_create(void)
{
	struct zcomp_zstd_cctx *cctx;
	size_t size;
	int ret;

	mutex_lock(&zcomp_zstd_lock);
	ret = zcomp_zstd_init_dctxs();
	mutex_unlock(&zcomp_zstd_lock);
	if (ret)
		return NULL;

	cctx = kzalloc(sizeof(*cctx), GFP_NOIO | __GFP_NORETRY | __GFP_NOWARN);
	if (!cctx)
		return NULL;

	cctx->params = ZSTD_getParams(ZCOMP_ZSTD_LEVEL, PAGE_SIZE, 0);
	size = ZSTD_CCtxWorkspaceBound(cctx->params.cParams);

	cctx->wksp = __vmalloc(size, GFP_NOIO | __GFP_NORETRY | __GFP_NOWARN |
			       __GFP_ZERO | __GFP_HIGHMEM, PAGE_KERNEL);
	if (!cctx->wksp)
		goto err;

	cctx->cctx = ZSTD_initCCtx(cctx->wksp, size);
	if (!cctx->cctx)
		goto err;

	return cctx;

err:
	vfree(cctx->wksp);
	kfree(cctx);
	return NULL;
}

static void zcomp_zstd_destroy(void *private)
{
	struct zcomp_zstd_cctx *cctx = private;

	vfree(cctx->wksp);
	kfree(cctx);
}

static int zcomp_zstd_compress(const unsigned char *src, unsigned char *dst,
		size_t *dst_len, void *private)
{
	struct zcomp_zstd_cctx *cctx = private;
	size_t ret;

	ret = ZSTD_compressCCtx(cctx->cctx, dst, PAGE_SIZE * 2, src, PAGE_SIZE,
				cctx->params);
	if (ZSTD_isError(ret))
		return -EINVAL;

	*dst_len = ret;
	return 0;
}

static int zcomp_zstd_decompress(const unsigned char *src, size_t src_len,
		unsigned char *dst)
{
	struct zcomp_zstd_dctx *dctx = get_cpu_ptr(zcomp_zstd_dctxs);
	size_t ret;

	ret = ZSTD_decompressDCtx(dctx->dctx, dst, PAGE_SIZE, src, src_len);
	put_cpu_ptr(zcomp_zstd_dctxs);

	if (ZSTD_isError(ret) || ret != PAGE_SIZE)
		return -EINVAL;

	return 0;
}

struct zcomp_backend zcomp_zstd = {
	.compress = zcomp_zstd_compress,
	.decompress = zcomp_zstd_decompress,
	.create = zcomp_zstd_create,
	.destroy = zcomp_zstd_destroy,
	.name = "zstd",
};
