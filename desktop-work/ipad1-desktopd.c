// SPDX-License-Identifier: MIT
/*
 * ipad1-desktopd - static wallpaper + live system metrics overlay.
 *
 * Paints the 1024x768 wallpaper 1:1 into a root-window background pixmap,
 * overlays a semi-transparent metrics panel in the top-right corner, and
 * refreshes only that box once per second (no compositor required).
 *
 * Metrics: CPU usage (total/user/sys/iowait), load average, RAM and swap,
 * memory PSI pressure, running/total processes, top-4 RSS processes, uptime,
 * CPU frequency and temperature when the kernel exposes them.
 */
#define _GNU_SOURCE
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#include <dirent.h>
#include <errno.h>
#include <glob.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define WALLPAPER_PATH "/usr/share/ipad1/wallpaper.png"
#define PANEL_WIDTH    340.0
#define PANEL_MARGIN   12.0
#define PANEL_PAD      12.0

struct top_proc {
	char name[32];
	long rss_kb;
};

struct metrics {
	double cpu_usage, cpu_user, cpu_sys, cpu_iowait;
	double load[3];
	int running, total;
	long mem_total, mem_avail, mem_used;
	long swap_total, swap_used;
	double psi_some, psi_full;
	bool psi_ok;
	double uptime;
	long freq_mhz;
	bool freq_ok;
	double temp_c;
	bool temp_ok;
	int ncpu;
	struct top_proc top[4];
};

struct canvas {
	Display *dpy;
	Window root;
	int screen;
	int width, height;
	Pixmap pixmap;
	Window panel;          /* separate metrics window, own background */
	cairo_surface_t *xsurf;
	cairo_t *cr;
	cairo_surface_t *wall;
	int wall_w, wall_h;
	int panel_w, panel_h;
	PangoLayout *layout;
};

static volatile sig_atomic_t running = 1;

static void on_signal(int sig)
{
	(void)sig;
	running = 0;
}

static void sleep_ms(long ms)
{
	struct timespec ts;

	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (ms % 1000) * 1000000L;
	while (nanosleep(&ts, &ts) < 0 && errno == EINTR)
		;
}

/* ---------------- metrics readers ---------------- */

static void read_cpu(struct metrics *m)
{
	static bool have_prev;
	static unsigned long long p_total, p_user, p_sys, p_io, p_idle;
	FILE *f;
	char line[512];
	unsigned long long u = 0, n = 0, s = 0, id = 0, io = 0;
	unsigned long long irq = 0, sirq = 0, st = 0, gu = 0, gn = 0;
	unsigned long long user, sys, idle, total;

	f = fopen("/proc/stat", "r");
	if (!f || !fgets(line, sizeof(line), f)) {
		if (f)
			fclose(f);
		m->cpu_usage = -1;
		return;
	}
	fclose(f);
	if (sscanf(line, "cpu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
		   &u, &n, &s, &id, &io, &irq, &sirq, &st, &gu, &gn) < 5) {
		m->cpu_usage = -1;
		return;
	}
	user = u + n;
	sys = s + irq + sirq + st;
	idle = id + io;
	total = user + sys + idle;
	if (have_prev && total > p_total) {
		double dt = (double)(total - p_total);
		double busy = (double)((total - p_total) - (idle - p_idle));

		m->cpu_usage = 100.0 * busy / dt;
		m->cpu_user = 100.0 * (double)(user - p_user) / dt;
		m->cpu_sys = 100.0 * (double)(sys - p_sys) / dt;
		m->cpu_iowait = 100.0 * (double)(io - p_io) / dt;
		if (m->cpu_usage < 0)
			m->cpu_usage = 0;
		if (m->cpu_usage > 100)
			m->cpu_usage = 100;
	} else {
		m->cpu_usage = m->cpu_user = m->cpu_sys = m->cpu_iowait = 0;
	}
	p_total = total;
	p_user = user;
	p_sys = sys;
	p_io = io;
	p_idle = idle;
	have_prev = true;
}

static void read_load(struct metrics *m)
{
	FILE *f = fopen("/proc/loadavg", "r");

	m->load[0] = m->load[1] = m->load[2] = 0;
	m->running = m->total = 0;
	if (!f)
		return;
	if (fscanf(f, "%lf %lf %lf %d/%d", &m->load[0], &m->load[1],
		   &m->load[2], &m->running, &m->total) != 5) {
		m->load[0] = m->load[1] = m->load[2] = 0;
		m->running = m->total = 0;
	}
	fclose(f);
}

static void read_mem(struct metrics *m)
{
	static const char *names[7] = {
		"MemTotal", "MemAvailable", "MemFree", "Buffers", "Cached",
		"SwapTotal", "SwapFree",
	};
	long vals[7] = { 0 };
	bool have_avail = false;
	FILE *f = fopen("/proc/meminfo", "r");
	char line[256], key[64];

	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		long v;
		int k;

		if (sscanf(line, "%63s %ld", key, &v) != 2)
			continue;
		for (k = 0; k < 7; k++) {
			if (strncmp(key, names[k], strlen(names[k])) == 0) {
				vals[k] = v;
				if (k == 1)
					have_avail = true;
				break;
			}
		}
	}
	fclose(f);
	m->mem_total = vals[0];
	m->mem_avail = have_avail ? vals[1]
				  : vals[2] + vals[3] + vals[4];
	m->mem_used = m->mem_total - m->mem_avail;
	if (m->mem_used < 0)
		m->mem_used = 0;
	m->swap_total = vals[5];
	m->swap_used = vals[5] - vals[6];
}

static void read_psi(struct metrics *m)
{
	FILE *f = fopen("/proc/pressure/memory", "r");
	char line[256];

	m->psi_ok = false;
	m->psi_some = m->psi_full = 0;
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		double v;

		if (sscanf(line, "some avg10=%lf", &v) == 1) {
			m->psi_some = v;
			m->psi_ok = true;
		} else if (sscanf(line, "full avg10=%lf", &v) == 1) {
			m->psi_full = v;
			m->psi_ok = true;
		}
	}
	fclose(f);
}

static void read_uptime(struct metrics *m)
{
	FILE *f = fopen("/proc/uptime", "r");

	m->uptime = 0;
	if (!f)
		return;
	if (fscanf(f, "%lf", &m->uptime) != 1)
		m->uptime = 0;
	fclose(f);
}

static bool read_long_file(const char *path, long *out)
{
	FILE *f = fopen(path, "r");
	long v;

	if (!f)
		return false;
	if (fscanf(f, "%ld", &v) != 1) {
		fclose(f);
		return false;
	}
	fclose(f);
	*out = v;
	return true;
}

static void read_freq(struct metrics *m)
{
	static const char *paths[] = {
		"/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq",
		"/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq",
	};
	long khz;
	size_t i;

	m->freq_ok = false;
	m->freq_mhz = 0;
	for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
		if (read_long_file(paths[i], &khz) && khz > 0) {
			m->freq_mhz = khz / 1000;
			m->freq_ok = true;
			return;
		}
	}
}

static void read_temp(struct metrics *m)
{
	static const char *globs[] = {
		"/sys/class/thermal/thermal_zone*/temp",
		"/sys/class/hwmon/hwmon*/temp1_input",
	};
	size_t i;

	m->temp_ok = false;
	m->temp_c = 0;
	for (i = 0; i < sizeof(globs) / sizeof(globs[0]); i++) {
		glob_t g;
		size_t j;

		if (glob(globs[i], 0, NULL, &g) != 0)
			continue;
		for (j = 0; j < g.gl_pathc; j++) {
			long raw;

			if (!read_long_file(g.gl_pathv[j], &raw))
				continue;
			m->temp_c = raw > 1000 ? raw / 1000.0 : (double)raw;
			m->temp_ok = true;
			break;
		}
		globfree(&g);
		if (m->temp_ok)
			return;
	}
}

static void top_insert(struct top_proc *top, const char *name, long rss_kb)
{
	int pos;

	if (rss_kb <= top[3].rss_kb)
		return;
	pos = 3;
	while (pos > 0 && rss_kb > top[pos - 1].rss_kb) {
		top[pos] = top[pos - 1];
		pos--;
	}
	top[pos].rss_kb = rss_kb;
	snprintf(top[pos].name, sizeof(top[pos].name), "%s", name);
}

static void read_top(struct metrics *m)
{
	DIR *d = opendir("/proc");
	struct dirent *de;
	long page_kb = sysconf(_SC_PAGESIZE) / 1024;
	int i;

	for (i = 0; i < 4; i++) {
		m->top[i].rss_kb = 0;
		m->top[i].name[0] = '\0';
	}
	if (!d)
		return;
	if (page_kb <= 0)
		page_kb = 4;
	while ((de = readdir(d)) != NULL) {
		char path[64], name[32] = "?";
		long pages = 0;
		FILE *f;

		if (de->d_name[0] < '0' || de->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%s/statm", de->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fscanf(f, "%*ld %ld", &pages) != 1)
			pages = 0;
		fclose(f);
		if (pages <= 0)
			continue;
		snprintf(path, sizeof(path), "/proc/%s/comm", de->d_name);
		f = fopen(path, "r");
		if (f) {
			char *nl;

			if (fgets(name, sizeof(name), f)) {
				nl = strchr(name, '\n');
				if (nl)
					*nl = '\0';
			}
			fclose(f);
		}
		top_insert(m->top, name, pages * page_kb);
	}
	closedir(d);
}

static void read_all(struct metrics *m)
{
	memset(m, 0, sizeof(*m));
	m->ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
	if (m->ncpu < 1)
		m->ncpu = 1;
	read_cpu(m);
	read_load(m);
	read_mem(m);
	read_psi(m);
	read_uptime(m);
	read_freq(m);
	read_temp(m);
	read_top(m);
}

/* ---------------- formatting ---------------- */

static void build_body(const struct metrics *m, char *buf, size_t sz)
{
	char cpu[160], freq[32], temp[32], psi[48], names[4][24];
	int i;

	if (m->cpu_usage >= 0)
		snprintf(cpu, sizeof(cpu),
			 "CPU %5.1f%%  user %5.1f  sys %5.1f  io %5.1f",
			 m->cpu_usage, m->cpu_user, m->cpu_sys, m->cpu_iowait);
	else
		snprintf(cpu, sizeof(cpu), "CPU n/a");
	if (m->freq_ok)
		snprintf(freq, sizeof(freq), "%ld MHz", m->freq_mhz);
	else
		snprintf(freq, sizeof(freq), "n/a");
	if (m->temp_ok)
		snprintf(temp, sizeof(temp), "%.1f C", m->temp_c);
	else
		snprintf(temp, sizeof(temp), "n/a");
	if (m->psi_ok)
		snprintf(psi, sizeof(psi), "some %4.1f full %4.1f",
			 m->psi_some, m->psi_full);
	else
		snprintf(psi, sizeof(psi), "n/a");
	for (i = 0; i < 4; i++)
		snprintf(names[i], sizeof(names[i]), "%.14s",
			 m->top[i].name[0] ? m->top[i].name : "-");
	snprintf(buf, sz,
		 "%s\n"
		 "Load %5.2f %5.2f %5.2f   %d CPU\n"
		 "RAM  %4ldM / %4ldM  avail %4ldM\n"
		 "Swap %4ldM / %4ldM  PSI %s\n"
		 "Procs %d running / %d total\n"
		 "Top 1  %-14s %6.1fM\n"
		 "Top 2  %-14s %6.1fM\n"
		 "Top 3  %-14s %6.1fM\n"
		 "Top 4  %-14s %6.1fM\n"
		 "Up %luh%02ldm  Freq %s  Temp %s",
		 cpu,
		 m->load[0], m->load[1], m->load[2], m->ncpu,
		 m->mem_used / 1024, m->mem_total / 1024,
		 m->mem_avail / 1024,
		 m->swap_used / 1024, m->swap_total / 1024, psi,
		 m->running, m->total,
		 names[0], m->top[0].rss_kb / 1024.0,
		 names[1], m->top[1].rss_kb / 1024.0,
		 names[2], m->top[2].rss_kb / 1024.0,
		 names[3], m->top[3].rss_kb / 1024.0,
		 (unsigned long)(m->uptime / 3600),
		 (long)((unsigned long)m->uptime % 3600) / 60,
		 freq, temp);
}

/* ---------------- drawing ---------------- */

static void rounded_rect(cairo_t *cr, double x, double y, double w, double h,
			 double r)
{
	cairo_new_sub_path(cr);
	cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
	cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
	cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
	cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
	cairo_close_path(cr);
}

static void paint_wallpaper(struct canvas *c, cairo_t *cr)
{
	if (c->wall && c->wall_w > 0 && c->wall_h > 0) {
		cairo_save(cr);
		cairo_scale(cr, (double)c->width / c->wall_w,
			    (double)c->height / c->wall_h);
		cairo_set_source_surface(cr, c->wall, 0, 0);
		cairo_pattern_set_filter(cairo_get_source(cr),
					 CAIRO_FILTER_GOOD);
		cairo_paint(cr);
		cairo_restore(cr);
	} else {
		cairo_set_source_rgb(cr, 0.07, 0.10, 0.15);
		cairo_paint(cr);
	}
}

static void set_layout(struct canvas *c, const char *font, const char *text,
		       int *w, int *h)
{
	PangoFontDescription *desc =
		pango_font_description_from_string(font);

	pango_layout_set_font_description(c->layout, desc);
	pango_font_description_free(desc);
	pango_layout_set_width(c->layout, -1);
	pango_layout_set_text(c->layout, text, -1);
	if (w || h)
		pango_layout_get_pixel_size(c->layout, w, h);
}

static void draw_panel(struct canvas *c, const struct metrics *m)
{
	static const char *title = "iPad 1 \xc2\xb7 System";
	const char *font_title = "Adwaita Sans Bold 11";
	const char *font_body = "Adwaita Sans 9";
	char body[1024];
	int tw = 0, th = 0, bw = 0, bh = 0;
	double w, h, ly, pad = PANEL_PAD;
	int px, py, pw, ph;

	build_body(m, body, sizeof(body));
	set_layout(c, font_title, title, &tw, &th);
	set_layout(c, font_body, body, &bw, &bh);
	(void)bw;
	w = PANEL_WIDTH;
	h = pad + th + 5.0 + 1.0 + 7.0 + bh + pad;
	px = (int)(c->width - PANEL_WIDTH - PANEL_MARGIN);
	py = (int)PANEL_MARGIN;
	pw = (int)ceil(w);
	ph = (int)ceil(h);

	if (pw != c->panel_w || ph != c->panel_h) {
		XMoveResizeWindow(c->dpy, c->panel, px, py,
				  (unsigned)pw, (unsigned)ph);
		cairo_xlib_surface_set_size(c->xsurf, pw, ph);
		c->panel_w = pw;
		c->panel_h = ph;
	}

	/* Paint only this window.  The panel background never touches the
	 * desktop or any other window.  Solid colour because there is no
	 * compositor (no alpha stacking/accumulation). */
	cairo_save(c->cr);
	cairo_set_source_rgb(c->cr, 0.055, 0.082, 0.125);
	cairo_paint(c->cr);
	cairo_restore(c->cr);

	cairo_set_source_rgb(c->cr, 0.42, 0.62, 0.88);
	cairo_set_line_width(c->cr, 1.0);
	cairo_rectangle(c->cr, 0.5, 0.5, pw - 1.0, ph - 1.0);
	cairo_stroke(c->cr);

	set_layout(c, font_title, title, NULL, NULL);
	cairo_set_source_rgb(c->cr, 0.90, 0.95, 1.0);
	cairo_move_to(c->cr, pad, pad);
	pango_cairo_show_layout(c->cr, c->layout);

	ly = pad + th + 5.0;
	cairo_set_source_rgb(c->cr, 0.42, 0.62, 0.88);
	cairo_set_line_width(c->cr, 1.0);
	cairo_move_to(c->cr, pad, ly + 0.5);
	cairo_line_to(c->cr, w - pad, ly + 0.5);
	cairo_stroke(c->cr);

	set_layout(c, font_body, body, NULL, NULL);
	cairo_set_source_rgb(c->cr, 0.95, 0.97, 0.99);
	cairo_move_to(c->cr, pad, ly + 7.0);
	pango_cairo_show_layout(c->cr, c->layout);

	cairo_surface_flush(c->xsurf);
	XRaiseWindow(c->dpy, c->panel);
	XFlush(c->dpy);
	(void)tw;
}

static bool init_canvas(struct canvas *c)
{
	int screen;
	XSetWindowAttributes attrs;
	unsigned long mask;
	cairo_surface_t *wall_surf;
	cairo_t *wall_cr;

	memset(c, 0, sizeof(*c));
	if (!getenv("DISPLAY"))
		setenv("DISPLAY", ":0", 1);
	c->dpy = XOpenDisplay(NULL);
	if (!c->dpy) {
		fprintf(stderr, "ipad1-desktopd: cannot open display %s\n",
			getenv("DISPLAY"));
		return false;
	}
	screen = DefaultScreen(c->dpy);
	c->screen = screen;
	c->root = RootWindow(c->dpy, screen);
	c->width = DisplayWidth(c->dpy, screen);
	c->height = DisplayHeight(c->dpy, screen);
	c->pixmap = XCreatePixmap(c->dpy, c->root, c->width, c->height,
				  DefaultDepth(c->dpy, screen));
	c->wall = cairo_image_surface_create_from_png(WALLPAPER_PATH);
	if (cairo_surface_status(c->wall) == CAIRO_STATUS_SUCCESS) {
		c->wall_w = cairo_image_surface_get_width(c->wall);
		c->wall_h = cairo_image_surface_get_height(c->wall);
		fprintf(stdout,
			"ipad1-desktopd: wallpaper %dx%d -> screen %dx%d\n",
			c->wall_w, c->wall_h, c->width, c->height);
	} else {
		fprintf(stderr, "ipad1-desktopd: cannot load %s: %s\n",
			WALLPAPER_PATH,
			cairo_status_to_string(cairo_surface_status(c->wall)));
		cairo_surface_destroy(c->wall);
		c->wall = NULL;
	}

	/* Static wallpaper goes into the root background only. */
	wall_surf = cairo_xlib_surface_create(c->dpy, c->pixmap,
					      DefaultVisual(c->dpy, screen),
					      c->width, c->height);
	wall_cr = cairo_create(wall_surf);
	paint_wallpaper(c, wall_cr);
	cairo_destroy(wall_cr);
	cairo_surface_flush(wall_surf);
	cairo_surface_destroy(wall_surf);
	XSetWindowBackgroundPixmap(c->dpy, c->root, c->pixmap);
	XClearWindow(c->dpy, c->root);

	/* Metrics panel: its own override-redirect window with its own
	 * background, so nothing is painted over the desktop wallpaper. */
	attrs.override_redirect = True;
	attrs.background_pixel = BlackPixel(c->dpy, screen);
	attrs.event_mask = ExposureMask;
	mask = CWOverrideRedirect | CWBackPixel | CWEventMask;
	c->panel_w = (int)PANEL_WIDTH;
	c->panel_h = 130;
	c->panel = XCreateWindow(c->dpy, c->root,
				 c->width - c->panel_w - (int)PANEL_MARGIN,
				 (int)PANEL_MARGIN,
				 (unsigned)c->panel_w, (unsigned)c->panel_h,
				 0, CopyFromParent, InputOutput, CopyFromParent,
				 mask, &attrs);
	XStoreName(c->dpy, c->panel, "ipad1-metrics");
	c->xsurf = cairo_xlib_surface_create(c->dpy, c->panel,
					     DefaultVisual(c->dpy, screen),
					     c->panel_w, c->panel_h);
	c->cr = cairo_create(c->xsurf);
	c->layout = pango_cairo_create_layout(c->cr);
	XMapRaised(c->dpy, c->panel);
	XSync(c->dpy, False);
	fflush(stdout);
	return true;
}

int main(void)
{
	struct canvas c;
	struct metrics m;

	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);
	signal(SIGPIPE, SIG_IGN);
	if (!init_canvas(&c))
		return 1;

	while (running) {
		struct pollfd pfd;
		int pr;

		read_all(&m);
		draw_panel(&c, &m);

		pfd.fd = ConnectionNumber(c.dpy);
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 1000);
		if (pr > 0) {
			while (XPending(c.dpy)) {
				XEvent ev;

				XNextEvent(c.dpy, &ev);
			}
		}
	}
	cairo_destroy(c.cr);
	cairo_surface_destroy(c.xsurf);
	if (c.wall)
		cairo_surface_destroy(c.wall);
	g_object_unref(c.layout);
	XDestroyWindow(c.dpy, c.panel);
	XFreePixmap(c.dpy, c.pixmap);
	XCloseDisplay(c.dpy);
	return 0;
}
