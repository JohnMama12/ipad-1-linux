// SPDX-License-Identifier: MIT
/*
 * ipad1-buttond - map the iPad 1 physical buttons to desktop keys.
 *
 * Hardware: gpio-keys input device (KEY_HOME, KEY_POWER, KEY_VOLUMEUP,
 * KEY_VOLUMEDOWN) driven by the gpio-s5l8930 driver.  The daemon grabs the
 * evdev node so Xorg never sees the raw keys, and injects synthetic keys via
 * XTest:
 *
 *   Home (single tap)     -> Openbox root menu (Super+space, bound to ShowMenu)
 *   Home (double tap)     -> lxterminal
 *   Volume Up             -> menu: Up        app: Shift+Tab
 *   Volume Down           -> menu: Down      app: Tab
 *   Power (short press)   -> menu: Return    app: Return
 *   Power (long hold)     -> ignored
 *   Home while menu open  -> Escape
 *
 * Menu state is detected from the X tree: the Openbox root menu is an
 * override-redirect top-level window (its focused child, or a window whose
 * WM_CLASS/WM_NAME mentions openbox).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>

#define HOME_MENU_DELAY_MS 350
#define POWER_LONG_MS      1200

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

static int64_t now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int diag_fd = -1;

static void diag_open(void)
{
	const char *p;

	if (diag_fd >= 0)
		return;
	p = getenv("IPAD1_BUTTOND_DIAG");
	if (!p || !*p)
		p = "/var/log/ipad1-buttond-diag.log";
	diag_fd = open(p, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
}

/* Timestamped line to stdout and to a durable (fsync'ed) diagnostic file so
 * the breadcrumb trail survives a hard power cut on the iPad. */
static void logmsg(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	struct timespec ts;
	int n;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	n = snprintf(buf, sizeof(buf), "[%lld.%03ld] ",
		     (long long)ts.tv_sec, ts.tv_nsec / 1000000L);
	if (n < 0)
		n = 0;
	if (n > (int)sizeof(buf) - 1)
		n = (int)sizeof(buf) - 1;
	va_start(ap, fmt);
	vsnprintf(buf + n, sizeof(buf) - (size_t)n, fmt, ap);
	va_end(ap);
	fputs(buf, stdout);
	fflush(stdout);
	if (diag_fd < 0)
		diag_open();
	if (diag_fd >= 0) {
		size_t len = strlen(buf), off = 0;

		while (off < len) {
			ssize_t w = write(diag_fd, buf + off, len - off);

			if (w <= 0)
				break;
			off += (size_t)w;
		}
		fsync(diag_fd);
	}
}

static Display *dpy;
static Window root;

static int64_t last_xfail_log;

static bool ensure_display(void)
{
	int ev, er, maj = 0, min = 0;

	if (dpy)
		return true;
	if (!getenv("DISPLAY"))
		setenv("DISPLAY", ":0", 1);
	dpy = XOpenDisplay(NULL);
	if (!dpy) {
		int64_t t = now_ms();

		if (t - last_xfail_log >= 5000) {
			last_xfail_log = t;
			logmsg("XOpenDisplay failed (DISPLAY=%s XAUTHORITY=%s HOME=%s), will retry\n",
			       getenv("DISPLAY") ? getenv("DISPLAY") : "(unset)",
			       getenv("XAUTHORITY") ? getenv("XAUTHORITY") : "(unset)",
			       getenv("HOME") ? getenv("HOME") : "(unset)");
		}
		return false;
	}
	root = DefaultRootWindow(dpy);
	if (!XTestQueryExtension(dpy, &ev, &er, &maj, &min))
		logmsg("WARNING: XTEST extension not available\n");
	else
		logmsg("X display connected (DISPLAY=%s, XAUTHORITY=%s, XTEST %d.%d)\n",
		       getenv("DISPLAY"), getenv("XAUTHORITY") ? getenv("XAUTHORITY") : "(unset)",
		       maj, min);
	if (diag_fd < 0)
		diag_open();
	return true;
}

static bool send_keysym(KeySym sym, bool shift)
{
	KeyCode kc, shiftkc = 0;

	if (!ensure_display())
		return false;
	kc = XKeysymToKeycode(dpy, sym);
	if (!kc) {
		logmsg("no keycode for keysym 0x%lx\n", (unsigned long)sym);
		return false;
	}
	if (shift) {
		shiftkc = XKeysymToKeycode(dpy, XK_Shift_L);
		if (!shiftkc)
			return false;
		XTestFakeKeyEvent(dpy, shiftkc, True, CurrentTime);
	}
	bool ok = true;

	ok &= XTestFakeKeyEvent(dpy, kc, True, CurrentTime) != 0;
	ok &= XTestFakeKeyEvent(dpy, kc, False, CurrentTime) != 0;
	if (shift)
		ok &= XTestFakeKeyEvent(dpy, shiftkc, False, CurrentTime) != 0;
	XSync(dpy, False);
	if (!ok)
		logmsg("WARNING: XTestFakeKeyEvent failed for keysym 0x%lx\n",
		       (unsigned long)sym);
	return ok;
}

/* Openbox root menu is bound to W-space in rc.xml (Super_L + space). */
static bool send_menu_chord(void)
{
	KeyCode sup, spc;

	if (!ensure_display())
		return false;
	sup = XKeysymToKeycode(dpy, XK_Super_L);
	spc = XKeysymToKeycode(dpy, XK_space);
	if (!sup || !spc) {
		logmsg("menu chord keysym unmapped (super=%u space=%u)\n",
		       (unsigned)sup, (unsigned)spc);
		return false;
	}
	bool ok = true;

	ok &= XTestFakeKeyEvent(dpy, sup, True, CurrentTime) != 0;
	ok &= XTestFakeKeyEvent(dpy, spc, True, CurrentTime) != 0;
	ok &= XTestFakeKeyEvent(dpy, spc, False, CurrentTime) != 0;
	ok &= XTestFakeKeyEvent(dpy, sup, False, CurrentTime) != 0;
	XSync(dpy, False);
	if (!ok)
		logmsg("WARNING: XTest menu chord injection failed\n");
	return ok;
}

static bool window_has_openbox_hint(Window w)
{
	XClassHint ch;
	char *name = NULL;
	bool res = false;

	if (XGetClassHint(dpy, w, &ch)) {
		if ((ch.res_name && strcasestr(ch.res_name, "openbox")) ||
		    (ch.res_class && strcasestr(ch.res_class, "openbox")))
			res = true;
		if (ch.res_name)
			XFree(ch.res_name);
		if (ch.res_class)
			XFree(ch.res_class);
	}
	if (!res && XFetchName(dpy, w, &name) && name) {
		if (strcasestr(name, "openbox"))
			res = true;
		XFree(name);
	}
	return res;
}

static bool window_has_popup_menu_type(Window w)
{
	Atom type = None, wt, popup;
	int format = 0;
	unsigned long nitems = 0, after = 0;
	unsigned char *data = NULL;
	bool res = false;

	wt = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
	popup = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_POPUP_MENU", False);
	if (XGetWindowProperty(dpy, w, wt, 0, 8, False, XA_ATOM, &type,
			       &format, &nitems, &after, &data) == Success &&
	    data) {
		if (format == 32) {
			Atom *atoms = (Atom *)data;
			unsigned long j;

			for (j = 0; j < nitems; j++) {
				if (atoms[j] == popup) {
					res = true;
					break;
				}
			}
		}
		XFree(data);
	}
	return res;
}

/* A real Openbox menu is a viewable top-level window of menu size on
 * screen.  This deliberately ignores Openbox's permanent 1x1 "Openbox"
 * helper window parked off-screen at -100,-100. */
static bool is_menu_candidate(Window w)
{
	XWindowAttributes a;
	Window child;
	int ax = 0, ay = 0;
	int sw = DisplayWidth(dpy, DefaultScreen(dpy));
	int sh = DisplayHeight(dpy, DefaultScreen(dpy));

	if (!XGetWindowAttributes(dpy, w, &a))
		return false;
	if (a.map_state != IsViewable || a.width < 24 || a.height < 24)
		return false;
	if (!XTranslateCoordinates(dpy, w, root, 0, 0, &ax, &ay, &child))
		return false;
	if (ax + a.width <= 0 || ay + a.height <= 0 || ax >= sw || ay >= sh)
		return false;
	return true;
}

static bool menu_is_open(void)
{
	Window r, parent, *kids = NULL;
	unsigned int n = 0, i;
	bool found = false;

	if (!ensure_display())
		return false;
	if (!XQueryTree(dpy, root, &r, &parent, &kids, &n))
		return false;
	for (i = 0; i < n; i++) {
		if (!is_menu_candidate(kids[i]))
			continue;
		/* Openbox tags its popup menus with
		 * _NET_WM_WINDOW_TYPE_POPUP_MENU.  Never treat a
		 * focused application window as a menu. */
		if (window_has_popup_menu_type(kids[i]) ||
		    window_has_openbox_hint(kids[i])) {
			found = true;
			break;
		}
	}
	if (kids)
		XFree(kids);
	return found;
}

static void spawn_terminal(void)
{
	const char *term = getenv("IPAD1_TERMINAL");
	pid_t pid;

	if (!term || !*term)
		term = "/usr/bin/lxterminal";
	pid = fork();

	if (pid == 0) {
		int dn;

		setsid();
		dn = open("/dev/null", O_RDWR);
		if (dn >= 0) {
			dup2(dn, 0);
			dup2(dn, 1);
			dup2(dn, 2);
			if (dn > 2)
				close(dn);
		}
		execl(term, term, (char *)NULL);
		_exit(127);
	}
	if (pid < 0)
		logmsg("fork failed: %s\n", strerror(errno));
	else
		logmsg("forked terminal pid=%d (%s)\n", (int)pid, term);
}

static bool pending_home;
static int64_t pending_home_at;
static int64_t last_home_at;
static bool power_down;
static int64_t power_down_at;

static void fire_pending_home_if_due(int64_t t)
{
	if (!pending_home || t < pending_home_at)
		return;
	pending_home = false;
	last_home_at = 0;
	if (ensure_display() && menu_is_open()) {
		logmsg("HOME single: menu already open, not re-injecting\n");
		return;
	}
	logmsg("HOME single tap -> inject Super+space (menu)\n");
	if (!send_menu_chord())
		logmsg("WARNING: failed to inject menu chord\n");
}

static void handle_key(unsigned int code, int value, int64_t t)
{
	bool menu;

	if (value == 2)
		return;
	menu = ensure_display() && menu_is_open();
	logmsg("KEY code=%u value=%d menu_open=%d\n", code, value, menu ? 1 : 0);
	switch (code) {
	case KEY_HOME:
		if (value != 1)
			break;
		if (menu) {
			pending_home = false;
			last_home_at = 0;
			logmsg("HOME: menu open -> Escape\n");
			send_keysym(XK_Escape, false);
			break;
		}
		if (pending_home && t - last_home_at <= HOME_MENU_DELAY_MS) {
			pending_home = false;
			last_home_at = 0;
			logmsg("HOME: double tap -> lxterminal\n");
			spawn_terminal();
		} else {
			pending_home = true;
			last_home_at = t;
			pending_home_at = t + HOME_MENU_DELAY_MS;
			logmsg("HOME: press recorded (single-tap menu in %d ms)\n",
			       HOME_MENU_DELAY_MS);
		}
		break;
	case KEY_VOLUMEUP:
		if (value != 1)
			break;
		if (menu) {
			logmsg("VOL+: menu -> Up\n");
			send_keysym(XK_Up, false);
		} else {
			logmsg("VOL+: app -> Shift+Tab\n");
			send_keysym(XK_Tab, true);
		}
		break;
	case KEY_VOLUMEDOWN:
		if (value != 1)
			break;
		if (menu) {
			logmsg("VOL-: menu -> Down\n");
			send_keysym(XK_Down, false);
		} else {
			logmsg("VOL-: app -> Tab\n");
			send_keysym(XK_Tab, false);
		}
		break;
	case KEY_POWER:
		if (value == 1) {
			power_down = true;
			power_down_at = t;
			break;
		}
		if (value == 0 && power_down) {
			int64_t held = t - power_down_at;

			power_down = false;
			if (held < POWER_LONG_MS) {
				logmsg("POWER: short press (%lld ms, %s) -> Return\n",
				       (long long)held, menu ? "menu" : "app");
				send_keysym(XK_Return, false);
			} else {
				logmsg("POWER: long hold (%lld ms) ignored\n",
				       (long long)held);
			}
		}
		break;
	default:
		logmsg("unhandled key code %u value %d\n", code, value);
		break;
	}
}

static bool read_sysfs_name(const char *path, char *out, size_t outsz)
{
	const char *base = strrchr(path, '/');
	char sp[160];
	FILE *f;

	if (!base)
		return false;
	snprintf(sp, sizeof(sp), "/sys/class/input%s/device/name", base);
	f = fopen(sp, "r");
	if (!f)
		return false;
	if (!fgets(out, (int)outsz, f)) {
		fclose(f);
		return false;
	}
	fclose(f);
	out[strcspn(out, "\r\n")] = '\0';
	return out[0] != '\0';
}

/* Returns: 1 = name match, 0 = no match, -1 = cannot open.
 * The name comes from EVIOCGNAME, or from sysfs if the ioctl is unavailable
 * (e.g. under qemu-user in the test chroot).  We deliberately match by name
 * only: a key-code heuristic would also match ordinary PC keyboards. */
static int dev_is_buttons(const char *path, char *name_out, size_t name_sz)
{
	char name[128] = {0};
	int fd, r;

	fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0)
		return -1;
	r = ioctl(fd, EVIOCGNAME(sizeof(name)), name);
	if (r < 0 || !name[0]) {
		name[0] = '\0';
		read_sysfs_name(path, name, sizeof(name));
	}
	close(fd);
	if (name_out && name_sz)
		snprintf(name_out, name_sz, "%s", name);
	if (strstr(name, "gpio-keys") || strstr(name, "gpio_keys"))
		return 1;
	return 0;
}

static int open_buttons_dev(int verbose)
{
	char path[64], name[128];
	int i, found = -1;

	for (i = 0; i < 32; i++) {
		int r, fd;

		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		if (access(path, F_OK) != 0)
			continue;
		name[0] = '\0';
		r = dev_is_buttons(path, name, sizeof(name));
		if (verbose && r >= 0)
			logmsg("probe %s: match=%d name='%s'\n",
			       path, r, name);
		if (r != 1)
			continue;
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0) {
			logmsg("WARNING: open %s: %s\n", path, strerror(errno));
			continue;
		}
		if (ioctl(fd, EVIOCGRAB, 1) < 0)
			logmsg("WARNING: EVIOCGRAB %s: %s\n", path,
			       strerror(errno));
		else
			logmsg("EVIOCGRAB %s ok\n", path);
		logmsg("grabbed %s (name='%s')\n", path, name);
		found = fd;
		break;
	}
	return found;
}

int main(void)
{
	struct sigaction sa;
	int fd = -1;
	int wait_attempts = 0;
	unsigned long long events = 0;
	int64_t last_hb = 0;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	signal(SIGCHLD, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);

	diag_open();
	logmsg("===== ipad1-buttond starting (pid=%d) =====\n", (int)getpid());
	logmsg("env: DISPLAY=%s XAUTHORITY=%s HOME=%s USER=%s\n",
	       getenv("DISPLAY") ? getenv("DISPLAY") : "(unset)",
	       getenv("XAUTHORITY") ? getenv("XAUTHORITY") : "(unset)",
	       getenv("HOME") ? getenv("HOME") : "(unset)",
	       getenv("USER") ? getenv("USER") : "(unset)");
	logmsg("ipad1-buttond starting: HOME single=menu double=terminal, "
	       "VOL=Up/Down (menu) or Shift+Tab/Tab (app), POWER=Return\n");
	{
		DIR *d = opendir("/dev/input");
		struct dirent *de;

		if (d) {
			while ((de = readdir(d)) != NULL)
				if (strncmp(de->d_name, "event", 5) == 0)
					logmsg("dev present: /dev/input/%s\n",
					       de->d_name);
			closedir(d);
		} else {
			logmsg("/dev/input missing: %s\n", strerror(errno));
		}
	}

	while (running) {
		int timeout = 5000, pr;
		int64_t t;
		struct pollfd pfd;

		if (fd < 0) {
			fd = open_buttons_dev(wait_attempts < 2);
			if (fd < 0) {
				wait_attempts++;
				if (wait_attempts <= 5 || wait_attempts % 10 == 0)
					logmsg("waiting for gpio-keys input device (attempt %d)...\n",
					       wait_attempts);
				/* also log what X says even before device shows up */
				ensure_display();
				sleep_ms(1000);
				continue;
			}
			wait_attempts = 0;
			last_hb = now_ms();
		}
		ensure_display();
		if (pending_home) {
			int64_t dt = pending_home_at - now_ms();

			timeout = dt > 0 ? (int)dt : 0;
		}
		pfd.fd = fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, timeout);
		t = now_ms();
		if (pr < 0) {
			if (errno == EINTR)
				continue;
			logmsg("poll: %s\n", strerror(errno));
			sleep_ms(100);
			continue;
		}
		if (pr == 0) {
			fire_pending_home_if_due(t);
			if (t - last_hb >= 10000) {
				last_hb = t;
				logmsg("heartbeat: events=%llu display=%s menu_open=%d\n",
				       events, dpy ? "connected" : "none",
				       (dpy && menu_is_open()) ? 1 : 0);
			}
			continue;
		}
		if (pfd.revents & POLLIN) {
			struct input_event evs[16];
			ssize_t n = read(fd, evs, sizeof(evs));
			int cnt, i;

			if (n < 0) {
				if (errno == EAGAIN || errno == EINTR)
					continue;
				logmsg("read: %s\n", strerror(errno));
				close(fd);
				fd = -1;
				continue;
			}
			if (n == 0) {
				logmsg("input device EOF, reopening\n");
				close(fd);
				fd = -1;
				continue;
			}
			cnt = (int)(n / (ssize_t)sizeof(struct input_event));
			for (i = 0; i < cnt; i++) {
				if (evs[i].type == EV_KEY) {
					events++;
					handle_key(evs[i].code, evs[i].value, t);
				}
			}
		}
		if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
			logmsg("input device error/hup (revents=0x%x), reopening\n",
			       pfd.revents);
			close(fd);
			fd = -1;
			sleep_ms(200);
		}
	}
	if (fd >= 0)
		close(fd);
	if (dpy)
		XCloseDisplay(dpy);
	logmsg("ipad1-buttond exiting\n");
	return 0;
}
