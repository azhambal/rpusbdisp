/*
 *    RoboPeak USB LCD Display Linux Driver
 *    
 *    Copyright (C) 2009 - 2013 RoboPeak Team
 *    This file is licensed under the GPL. See LICENSE in the package.
 *
 *    http://www.robopeak.net
 *
 *    Author Shikai Chen
 *
 *   ---------------------------------------------------
 *    Frame Buffer Handlers
 */


#include "inc/common.h"
#include "inc/fbhandlers.h"
#include <linux/fb.h>
#include <linux/vmalloc.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/atomic.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/version.h>
#include <linux/device.h>
#include "inc/devconf.h"
#include "inc/usbhandlers.h"


struct dirty_rect {
	int  left;
	int  top;
	int  right;
	int  bottom;
	atomic_t dirty_flag;
};  

enum {
	DISPLAY_UPDATE_HINT_NONE       = 0,
	DISPLAY_UPDATE_HINT_BITBLT     = 1,
	DISPLAY_UPDATE_HINT_FILLRECT   = 2,
	DISPLAY_UPDATE_HINT_COPYAREA   = 3,
};

struct rpusbdisp_fb_private {
	u32 pseudo_palette[16];
	struct dirty_rect dirty_rect;
	struct mutex      operation_lock;
	struct rpusbdisp_dev *usbdev;
	struct fb_deferred_io defio;

	/* lock free area */
	atomic_t               unsync_flag;
};

static const struct fb_fix_screeninfo vfb_fix = {
	.id =	    "rpusbdisp-fb",
	.type =		FB_TYPE_PACKED_PIXELS,
	.visual =	FB_VISUAL_TRUECOLOR,
	.accel =	FB_ACCEL_NONE,
	.line_length = RP_DISP_DEFAULT_WIDTH * RP_DISP_DEFAULT_PIXEL_BITS / 8,
};

static const struct fb_var_screeninfo var_info = {
	.xres = RP_DISP_DEFAULT_WIDTH,
	.yres = RP_DISP_DEFAULT_HEIGHT,
	.xres_virtual = RP_DISP_DEFAULT_WIDTH,
	.yres_virtual = RP_DISP_DEFAULT_HEIGHT,
	.width = RP_DISP_DEFAULT_WIDTH,
	.height = RP_DISP_DEFAULT_HEIGHT,
	.bits_per_pixel =        RP_DISP_DEFAULT_PIXEL_BITS,
	.red = {0, 5, 0},
	.green = {5, 6, 0},
	.blue = {11, 5, 0},
	.activate = FB_ACTIVATE_NOW,
	.vmode = FB_VMODE_NONINTERLACED,
};

static inline struct rpusbdisp_fb_private *get_fb_private(struct fb_info *info)
{
	return (struct rpusbdisp_fb_private *)info->par;
}

static void clear_dirty_rect(struct dirty_rect *rect)
{
	rect->left = RP_DISP_DEFAULT_WIDTH;
	rect->right = -1;
	rect->top = RP_DISP_DEFAULT_HEIGHT;
	rect->bottom = -1;
	atomic_set(&rect->dirty_flag, 0);
}

static void display_update(struct fb_info *p, int x, int y, int width, int height, int hint, const void *hint_data)
{
	struct rpusbdisp_fb_private *pa = get_fb_private(p);
	struct rpusbdisp_dev *dev;
	int clear_dirty = 0;
	int sent;

	mutex_lock(&pa->operation_lock);
	dev = pa->usbdev;
	if (!dev)
		goto final;
	
	/* 1. update the dirty rect */
	if (atomic_xchg(&pa->unsync_flag, 0)) {
		/* force the dirty rect to cover the full display area if the display is not synced. */
		pa->dirty_rect.left = 0;
		pa->dirty_rect.right = p->var.xres - 1;
		pa->dirty_rect.top = 0;
		pa->dirty_rect.bottom = p->var.yres - 1;
		clear_dirty = 1;
	} else {
		if (pa->dirty_rect.top > y)
			pa->dirty_rect.top = y;
		if (pa->dirty_rect.bottom < height + y - 1)
			pa->dirty_rect.bottom = height + y - 1;
		if (pa->dirty_rect.left > x)
			pa->dirty_rect.left = x;
		if (pa->dirty_rect.right < width + x - 1)
			pa->dirty_rect.right = width + x - 1;
	}

	if (pa->dirty_rect.top > pa->dirty_rect.bottom || pa->dirty_rect.left > pa->dirty_rect.right)
		goto final;
	
	atomic_set(&pa->dirty_rect.dirty_flag, 1);

	switch (hint) {
	case DISPLAY_UPDATE_HINT_FILLRECT: {
		const struct fb_fillrect *rect = hint_data;

		sent = rpusbdisp_usb_try_draw_rect(dev, rect->dx, rect->dy,
				rect->dx + rect->width - 1, rect->dy + rect->height - 1,
				rect->color, rect->rop == ROP_XOR ?
				RPUSBDISP_OPERATION_XOR : RPUSBDISP_OPERATION_COPY);
		break;
	}
	case DISPLAY_UPDATE_HINT_COPYAREA: {
		const struct fb_copyarea *area = hint_data;

		sent = rpusbdisp_usb_try_copy_area(dev, area->sx, area->sy,
				area->dx, area->dy, area->width, area->height);
		break;
	}
	default:
		sent = rpusbdisp_usb_try_send_image(dev, (const u16 *)p->screen_buffer,
				pa->dirty_rect.left, pa->dirty_rect.top,
				pa->dirty_rect.right, pa->dirty_rect.bottom,
				p->fix.line_length / (RP_DISP_DEFAULT_PIXEL_BITS / 8),
				clear_dirty);
		break;
	}
	if (sent)
		clear_dirty_rect(&pa->dirty_rect);
final:
	mutex_unlock(&pa->operation_lock);
}

static void display_fillrect(struct fb_info *p, const struct fb_fillrect *rect)
{
	sys_fillrect(p, rect);
	display_update(p, rect->dx, rect->dy, rect->width, rect->height, DISPLAY_UPDATE_HINT_FILLRECT, rect);
}

static void display_imageblit(struct fb_info *p, const struct fb_image *image)
{
	sys_imageblit(p, image);
	display_update(p, image->dx, image->dy, image->width, image->height, DISPLAY_UPDATE_HINT_BITBLT, image);
}

static void display_copyarea(struct fb_info *p, const struct fb_copyarea *area)
{
	/* Perform the copy operation */
	sys_copyarea(p, area);
	/* Update the display with the copied area */
	display_update(p, area->dx, area->dy, area->width, area->height, DISPLAY_UPDATE_HINT_COPYAREA, area);
}

static ssize_t display_write(struct fb_info *p, const char *buf __user, size_t count, loff_t *ppos)
{
	/* TODO: Review full screen update in _display_write for potential optimization. */
	int retval;

	/* Write to the framebuffer using the system's framebuffer write function */
	retval = fb_sys_write(p, buf, count, ppos);

	/* Update the entire display after writing */
	display_update(p, 0, 0, p->var.xres, p->var.yres, DISPLAY_UPDATE_HINT_NONE, NULL);
	return retval;
}

static int display_setcolreg(u_int regno, u_int red, u_int green, u_int blue, u_int transp, struct fb_info *info)
{
	#define CNVT_TOHW(val, width) ((((val) << (width)) + 0x7FFF - (val)) >> 16)
	int ret = 1;

	/* Convert to grayscale if required */
	if (info->var.grayscale)
		red = green = blue = (19595 * red + 38470 * green + 7471 * blue) >> 16;

	/* Handle different framebuffer visual types */
	switch (info->fix.visual) {
	case FB_VISUAL_TRUECOLOR:
		if (regno < 16) {
			u32 *pal = info->pseudo_palette;
			u32 value;

			/* Convert color components to hardware format */
			red = CNVT_TOHW(red, info->var.red.length);
			green = CNVT_TOHW(green, info->var.green.length);
			blue = CNVT_TOHW(blue, info->var.blue.length);
			transp = CNVT_TOHW(transp, info->var.transp.length);

			/* Combine the color components into a single value */
			value = (red << info->var.red.offset) |
				(green << info->var.green.offset) |
				(blue << info->var.blue.offset) |
				(transp << info->var.transp.offset);

			/* Update the pseudo-palette with the calculated value */
			pal[regno] = value;
			ret = 0;
		}
		break;
	case FB_VISUAL_STATIC_PSEUDOCOLOR:
	case FB_VISUAL_PSEUDOCOLOR:
		break;
	}
	return ret;
	#undef CNVT_TOHW
}

/*
 * Deferred I/O handler.
 *
 * Since kernel 6.2 the list passed here holds struct fb_deferred_io_pageref
 * entries linked through their ->list member, not struct page linked through
 * ->lru. Each pageref already carries the byte offset of the touched page
 * inside the framebuffer, so no pfn/address arithmetic is needed.
 */
static void display_defio_handler(struct fb_info *info, struct list_head *pagelist)
{
	struct fb_deferred_io_pageref *pageref;
	int top = RP_DISP_DEFAULT_HEIGHT, bottom = -1;
	int current_val;
	unsigned long offset;

	list_for_each_entry(pageref, pagelist, list) {
		offset = pageref->offset;

		if (offset >= info->fix.smem_len)
			continue;

		/* first scanline touched by this page */
		current_val = offset / info->fix.line_length;
		if (top > current_val)
			top = current_val;

		/* last scanline touched by this page */
		current_val = (offset + PAGE_SIZE - 1) / info->fix.line_length;
		if (bottom < current_val)
			bottom = current_val;
	}

	/* Adjust the bottom limit to prevent overflow */
	if (bottom >= RP_DISP_DEFAULT_HEIGHT)
		bottom = RP_DISP_DEFAULT_HEIGHT - 1;

	/* Update the display with the calculated dirty region */
	if (top <= bottom) /* Ensure valid rect */
		display_update(info, 0, top, info->var.xres, bottom - top + 1, DISPLAY_UPDATE_HINT_NONE, NULL);
}

/*
 * Unregistering the node drops the registration reference. An open file
 * (including one held by an mmap) may keep this buffer alive much longer.
 */
static void display_destroy(struct fb_info *fb)
{
	fb_deferred_io_cleanup(fb);
	fb_dealloc_cmap(&fb->cmap);
	vfree(fb->screen_buffer);
	put_device(fb->device);
	framebuffer_release(fb);
}

/*
 * fb_mmap must stay fb_deferred_io_mmap: it installs the page-fault handler
 * that feeds display_defio_handler(). Mapping the vmalloc pages directly
 * would silently disable all deferred-io screen updates.
 */
static const struct fb_ops display_fbops = {
	.owner = THIS_MODULE,
	.fb_read = fb_sys_read,
	.fb_write = display_write,
	.fb_fillrect = display_fillrect,
	.fb_copyarea = display_copyarea,
	.fb_imageblit = display_imageblit,
	.fb_setcolreg = display_setcolreg,
	.fb_mmap = fb_deferred_io_mmap,
	.fb_destroy = display_destroy,
};

int fbhandler_on_new_device(struct rpusbdisp_dev *dev)
{
	struct rpusbdisp_fb_private *pa;
	struct fb_info *fb;
	int ret;

	/* fbcon needs a real parent. Keep it alive even if an old mapping
	 * outlives the USB disconnect and a new panel takes this fb number.
	 */
	fb = framebuffer_alloc(sizeof(*pa), rpusbdisp_usb_get_devicehandle(dev));
	if (!fb)
		return -ENOMEM;
	get_device(fb->device);

	pa = get_fb_private(fb);
	mutex_init(&pa->operation_lock);
	clear_dirty_rect(&pa->dirty_rect);
	atomic_set(&pa->unsync_flag, 1);

	fb->fix = vfb_fix;
	fb->var = var_info;
	fb->fbops = &display_fbops;
	fb->flags = FBINFO_VIRTFB;
	fb->pseudo_palette = pa->pseudo_palette;
	fb->fix.smem_len = fb->var.yres * fb->fix.line_length;
	fb->screen_buffer = vzalloc(fb->fix.smem_len);
	if (!fb->screen_buffer) {
		ret = -ENOMEM;
		goto release_fb;
	}
	fb->fix.smem_start = (unsigned long)fb->screen_buffer;

	ret = fb_alloc_cmap(&fb->cmap, 256, 0);
	if (ret)
		goto free_buffer;

	pa->defio.delay = HZ / (fps > 0 ? fps : 16);
	pa->defio.deferred_io = display_defio_handler;
	fb->fbdefio = &pa->defio;
	ret = fb_deferred_io_init(fb);
	if (ret)
		goto free_cmap;

	/* fbcon takeover can fail after fbdev has already published the
	 * node. In that case unwind through the normal reference count.
	 */
	fb->node = -1;
	ret = register_framebuffer(fb);
	if (ret) {
		if (fb->node >= 0)
			unregister_framebuffer(fb);
		else
			display_destroy(fb);
		return ret;
	}

	/* fbcon can draw during registration. Allow USB submissions only
	 * once both sides are ready for transfer completion callbacks.
	 */
	mutex_lock(&pa->operation_lock);
	rpusbdisp_usb_set_fbhandle(dev, fb);
	pa->usbdev = dev;
	mutex_unlock(&pa->operation_lock);
	return 0;

free_cmap:
	fb_dealloc_cmap(&fb->cmap);
free_buffer:
	vfree(fb->screen_buffer);
release_fb:
	put_device(fb->device);
	framebuffer_release(fb);
	return ret;
}

/* Wait for the last submitter. Old mappings can still dirty memory, but
 * display_update() will no longer send anything to this USB device.
 */
void fbhandler_stop_updates(struct rpusbdisp_dev *dev)
{
	struct fb_info *fb = rpusbdisp_usb_get_fbhandle(dev);
	struct rpusbdisp_fb_private *pa = get_fb_private(fb);

	mutex_lock(&pa->operation_lock);
	pa->usbdev = NULL;
	mutex_unlock(&pa->operation_lock);
}

/* Only after all URBs and their completion work have stopped. */
void fbhandler_on_remove_device(struct rpusbdisp_dev *dev)
{
	struct fb_info *fb = rpusbdisp_usb_get_fbhandle(dev);

	rpusbdisp_usb_set_fbhandle(dev, NULL);
	unregister_framebuffer(fb);
}

void fbhandler_on_all_transfer_done(struct rpusbdisp_dev *dev)
{
	struct fb_info *fb = rpusbdisp_usb_get_fbhandle(dev);
	struct rpusbdisp_fb_private *pa = get_fb_private(fb);

	if (atomic_read(&pa->dirty_rect.dirty_flag) || atomic_read(&pa->unsync_flag) == 1)
		display_update(fb, 0, 0, fb->var.xres, fb->var.yres,
			       DISPLAY_UPDATE_HINT_NONE, NULL);
}

void fbhandler_set_unsync_flag(struct rpusbdisp_dev *dev)
{
	struct fb_info *fb = rpusbdisp_usb_get_fbhandle(dev);

	atomic_set(&get_fb_private(fb)->unsync_flag, 1);
}
