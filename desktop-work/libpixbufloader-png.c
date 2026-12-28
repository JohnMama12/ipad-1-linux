// SPDX-License-Identifier: MIT
/*
 * Minimal in-process PNG GdkPixbufModule using libpng16.
 *
 * Replaces sandboxed glycin-image-rs on gdk-pixbuf 2.44+ for low-RAM ARMv7
 * targets where bwrap/glycin fails or burns CPU.
 */
#define GDK_PIXBUF_ENABLE_BACKEND
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <png.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct mem_reader {
	const unsigned char *data;
	size_t size;
	size_t pos;
};

static void mem_read_fn(png_structp png, png_bytep out, png_size_t len)
{
	struct mem_reader *r = (struct mem_reader *)png_get_io_ptr(png);

	if (r->pos + len > r->size) {
		png_error(png, "truncated PNG data");
		return;
	}
	memcpy(out, r->data + r->pos, len);
	r->pos += len;
}

static void silent_warn_fn(png_structp png, png_const_charp msg)
{
	(void)png;
	(void)msg;
}

static void silent_err_fn(png_structp png, png_const_charp msg)
{
	(void)msg;
	png_longjmp(png, 1);
}

static void free_pixels(guchar *pixels, gpointer data)
{
	(void)data;
	free(pixels);
}

static GdkPixbuf *decode_png_bytes(const unsigned char *data, size_t size,
				   GError **error)
{
	png_structp png = NULL;
	png_infop info = NULL;
	struct mem_reader reader = { data, size, 0 };
	png_uint_32 w, h, y;
	int bit_depth, color_type, has_alpha, rowbytes;
	guchar *pixels = NULL;
	png_bytep *rows = NULL;
	GdkPixbuf *pb = NULL;

	if (size < 8 || png_sig_cmp(data, 0, 8) != 0) {
		g_set_error_literal(error, GDK_PIXBUF_ERROR,
				    GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
				    "Not a PNG image");
		return NULL;
	}

	png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL,
				     silent_err_fn, silent_warn_fn);
	if (!png)
		return NULL;
	info = png_create_info_struct(png);
	if (!info) {
		png_destroy_read_struct(&png, NULL, NULL);
		return NULL;
	}

	if (setjmp(png_jmpbuf(png))) {
		free(rows);
		free(pixels);
		png_destroy_read_struct(&png, &info, NULL);
		g_set_error_literal(error, GDK_PIXBUF_ERROR,
				    GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
				    "Failed to decode PNG");
		return NULL;
	}

	png_set_read_fn(png, &reader, mem_read_fn);
	png_read_info(png, info);

	png_get_IHDR(png, info, &w, &h, &bit_depth, &color_type,
		     NULL, NULL, NULL);
	if (w == 0 || h == 0 || w > 16384 || h > 16384)
		png_error(png, "invalid dimensions");

	if (bit_depth == 16)
		png_set_strip_16(png);
	if (color_type == PNG_COLOR_TYPE_PALETTE)
		png_set_palette_to_rgb(png);
	if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
		png_set_expand_gray_1_2_4_to_8(png);
	if (png_get_valid(png, info, PNG_INFO_tRNS))
		png_set_tRNS_to_alpha(png);
	if (color_type == PNG_COLOR_TYPE_GRAY ||
	    color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
		png_set_gray_to_rgb(png);
	png_set_interlace_handling(png);
	png_read_update_info(png, info);

	has_alpha = (png_get_channels(png, info) == 4);
	rowbytes = (int)png_get_rowbytes(png, info);
	pixels = (guchar *)malloc((size_t)rowbytes * h);
	rows = (png_bytep *)malloc(sizeof(png_bytep) * h);
	if (!pixels || !rows)
		png_error(png, "out of memory");

	for (y = 0; y < h; y++)
		rows[y] = pixels + (size_t)y * rowbytes;

	png_read_image(png, rows);
	png_read_end(png, NULL);

	free(rows);
	png_destroy_read_struct(&png, &info, NULL);

	pb = gdk_pixbuf_new_from_data(pixels, GDK_COLORSPACE_RGB, has_alpha, 8,
				      (int)w, (int)h, rowbytes,
				      free_pixels, NULL);
	if (!pb)
		free(pixels);
	return pb;
}

static GdkPixbuf *png_load(FILE *f, GError **error)
{
	unsigned char *buf = NULL;
	size_t cap = 65536, len = 0;
	GdkPixbuf *pb;

	buf = (unsigned char *)malloc(cap);
	if (!buf)
		return NULL;
	for (;;) {
		size_t n;

		if (len == cap) {
			unsigned char *nb;

			if (cap > 64 * 1024 * 1024) {
				free(buf);
				return NULL;
			}
			cap *= 2;
			nb = (unsigned char *)realloc(buf, cap);
			if (!nb) {
				free(buf);
				return NULL;
			}
			buf = nb;
		}
		n = fread(buf + len, 1, cap - len, f);
		len += n;
		if (n == 0)
			break;
	}
	pb = decode_png_bytes(buf, len, error);
	free(buf);
	return pb;
}

struct inc_ctx {
	GdkPixbufModuleSizeFunc size_func;
	GdkPixbufModulePreparedFunc prepared_func;
	GdkPixbufModuleUpdatedFunc updated_func;
	gpointer user_data;
	unsigned char *buf;
	size_t len;
	size_t cap;
};

static gpointer png_begin_load(GdkPixbufModuleSizeFunc size_func,
			       GdkPixbufModulePreparedFunc prepared_func,
			       GdkPixbufModuleUpdatedFunc updated_func,
			       gpointer user_data,
			       GError **error)
{
	struct inc_ctx *c;

	(void)error;
	c = (struct inc_ctx *)calloc(1, sizeof(*c));
	if (!c)
		return NULL;
	c->size_func = size_func;
	c->prepared_func = prepared_func;
	c->updated_func = updated_func;
	c->user_data = user_data;
	return c;
}

static gboolean png_load_increment(gpointer data, const guchar *buf,
				   guint size, GError **error)
{
	struct inc_ctx *c = (struct inc_ctx *)data;

	(void)error;
	if (!c || size == 0)
		return TRUE;
	if (c->len + size > c->cap) {
		size_t ncap = c->cap ? c->cap * 2 : 16384;
		unsigned char *nb;

		while (ncap < c->len + size)
			ncap *= 2;
		nb = (unsigned char *)realloc(c->buf, ncap);
		if (!nb) {
			g_set_error_literal(error, GDK_PIXBUF_ERROR,
					    GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
					    "Out of memory buffering PNG");
			return FALSE;
		}
		c->buf = nb;
		c->cap = ncap;
	}
	memcpy(c->buf + c->len, buf, size);
	c->len += size;
	return TRUE;
}

static gboolean png_stop_load(gpointer data, GError **error)
{
	struct inc_ctx *c = (struct inc_ctx *)data;
	GdkPixbuf *pb;

	if (!c)
		return FALSE;
	pb = decode_png_bytes(c->buf, c->len, error);
	free(c->buf);
	if (pb) {
		int w = gdk_pixbuf_get_width(pb);
		int h = gdk_pixbuf_get_height(pb);

		if (c->size_func)
			c->size_func(&w, &h, c->user_data);
		if (c->prepared_func)
			c->prepared_func(pb, NULL, c->user_data);
		if (c->updated_func)
			c->updated_func(pb, 0, 0,
					gdk_pixbuf_get_width(pb),
					gdk_pixbuf_get_height(pb),
					c->user_data);
		g_object_unref(pb);
	}
	free(c);
	return pb != NULL;
}

G_MODULE_EXPORT void fill_vtable(GdkPixbufModule *module)
{
	module->load = png_load;
	module->begin_load = png_begin_load;
	module->load_increment = png_load_increment;
	module->stop_load = png_stop_load;
}

G_MODULE_EXPORT void fill_info(GdkPixbufFormat *info)
{
	static const GdkPixbufModulePattern signature[] = {
		{ "\x89PNG\r\n\x1a\n", NULL, 100 },
		{ NULL, NULL, 0 }
	};
	static const gchar *mime_types[] = {
		"image/png",
		NULL
	};
	static const gchar *extensions[] = {
		"png",
		NULL
	};

	info->name = "png";
	info->domain = "gdk-pixbuf";
	info->description = "PNG (in-process libpng16 loader)";
	info->signature = (GdkPixbufModulePattern *)signature;
	info->mime_types = (gchar **)mime_types;
	info->extensions = (gchar **)extensions;
	info->flags = GDK_PIXBUF_FORMAT_THREADSAFE;
	info->license = "MIT";
}
