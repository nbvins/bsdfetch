/*
 * Copyright (c) 2022 - 2023 jhx <jhx0x00@gmail.com>
 * Copyright (c) 2026 Paolo Vincenzo Olivo <vins@NetBSD.org>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE
 * FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY
 * DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER
 * IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#if defined(__FreeBSD__) || defined(__MidnightBSD__) || \
    defined(__DragonFly__)
#include <sys/user.h>
#endif

#if defined(__FreeBSD__) || defined(__MidnightBSD__)
#include <kenv.h>
#elif defined(__OpenBSD__)
#include <errno.h>
#include <sys/sensors.h>
#include <uvm/uvm_extern.h>
#elif defined(__NetBSD__)
#include <fcntl.h>
#include <sys/envsys.h>
#include <prop/proplib.h>
#include <uvm/uvm_extern.h>
#endif

#include <err.h>
#include <limits.h>
#include <paths.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define VERSION	"1.2"
#define RED	"\033[1;31m"		/* Bright red */
#define BLUE	"\033[1;34m"		/* Bright blue */
#define ORANGE	"\033[38;5;208m"	/* Bright orange */
#define YELLOW	"\033[1;33m"		/* Bright yellow */
#define GREEN	"\033[1;32m"		/* Bright green */
#define PURPLE	"\033[1;35m"		/* Bright purple */
#define CEND	"\033[0m"		/* Reset color */

#if defined(__NetBSD__)
#define OS_COLOR	ORANGE
#elif defined(__OpenBSD__)
#define OS_COLOR	YELLOW
#elif defined(__DragonFly__)
#define OS_COLOR	GREEN
#else
#define OS_COLOR	RED
#endif

#define KELVIN_OFFSET	273.15
#define LABEL_WIDTH	12

enum {
	PRINT_SYSINFO	= 1 << 0,
	PRINT_USER	= 1 << 1,
	PRINT_PACKAGES	= 1 << 2,
	PRINT_UPTIME	= 1 << 3,
	PRINT_MEMORY	= 1 << 4,
	PRINT_LOADAVG	= 1 << 5,
	PRINT_CPU	= 1 << 6,
	PRINT_DISK	= 1 << 7,
	PRINT_ALL	= (1 << 8) - 1
};

static int color_flag;
static int align_right;
static const char *label_c;

/* Print a labelled field. */
static void
cpr(const char *fld, const char *clr, const char *fmt, ...)
{
	va_list ap;

	if (color_flag)
		printf("%s", label_c != NULL ? label_c : clr);

	printf(align_right ? "%*s" : "%-*s", LABEL_WIDTH, fld);

	if (color_flag)
		printf("%s", CEND);
	printf(": ");

	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);

	putchar('\n');
}

static void
print_arrow(void)
{
	if (color_flag)
		printf("%*s" BLUE "-> " CEND, LABEL_WIDTH + 2, "");
	else
		printf("%*s-> ", LABEL_WIDTH + 2, "");
}

/* Squeeze adjacent spaces and tabs into a single space. */
static void
sqz(char *s)
{
	char *p, *q;

	for (p = q = s; *p != '\0'; p++) {
		if (*p == ' ' || *p == '\t') {
			*q++ = ' ';
			while (*p == ' ' || *p == '\t')
				p++;
			if (*p == '\0')
				break;
		}
		*q++ = *p;
	}
	*q = '\0';
}

/* Read a sysctl value by name, exiting on error or size mismatch. */
#ifndef __OpenBSD__
static void
getsysctlbyname(const char *name, void *op, size_t osz)
{
	size_t sz = osz;

	if (sysctlbyname(name, op, &sz, NULL, 0) == -1)
		err(1, "sysctlbyname(%s)", name);
	if (sz != osz)
		errx(1, "unexpected size returned by sysctlbyname(%s)",
		    name);
}
#endif

/* Read a sysctl value by MIB, exiting on error. */
#if defined(__NetBSD__) || defined(__OpenBSD__)
static size_t
getsysctl(const int *mib, u_int miblen, void *op, size_t osz)
{
	size_t sz = osz;

	if (sysctl(mib, miblen, op, &sz, NULL, 0) == -1)
		err(1, "sysctl");

	return sz;
}
#endif

static const char *
get_color(const char *color)
{
	if (strcmp(color, "red") == 0)
		return RED;
	if (strcmp(color, "blue") == 0)
		return BLUE;
	if (strcmp(color, "orange") == 0)
		return ORANGE;
	if (strcmp(color, "yellow") == 0)
		return YELLOW;
	if (strcmp(color, "green") == 0)
		return GREEN;
	if (strcmp(color, "purple") == 0)
		return PURPLE;

	errx(1, "unknown color: %s", color);
}

static unsigned int
parse_print_list(char *arg)
{
	unsigned int flags = 0;
	char *p;

	while ((p = strsep(&arg, ",")) != NULL) {
		if (strcmp(p, "sysinfo") == 0)
			flags |= PRINT_SYSINFO;
		else if (strcmp(p, "user") == 0)
			flags |= PRINT_USER;
		else if (strcmp(p, "packages") == 0)
			flags |= PRINT_PACKAGES;
		else if (strcmp(p, "uptime") == 0)
			flags |= PRINT_UPTIME;
		else if (strcmp(p, "memory") == 0)
			flags |= PRINT_MEMORY;
		else if (strcmp(p, "disk") == 0)
        		flags |= PRINT_DISK;
		else if (strcmp(p, "loadavg") == 0)
			flags |= PRINT_LOADAVG;
		else if (strcmp(p, "cpu") == 0)
			flags |= PRINT_CPU;
		else if (strcmp(p, "disk") == 0)
			flags |= PRINT_DISK;
		else
			errx(1, "unknown section: %s", p);
	}
	return flags;
}

static void
get_shell(void)
{
	struct passwd *pw;
	const char *shell, *p;

	if ((shell = getenv("SHELL")) == NULL || *shell == '\0') {
		if ((pw = getpwuid(getuid())) == NULL)
			errx(1, "getpwuid");
		shell = pw->pw_shell;
		if (shell == NULL || *shell == '\0')
			shell = _PATH_BSHELL;
	}

	if ((p = strrchr(shell, '/')) != NULL && p[1] != '\0')
		shell = p + 1;

	cpr("Shell", OS_COLOR, "%s", shell);
}

static int
get_procinfo(pid_t pid, char *name, size_t namesz, pid_t *ppid)
{
	size_t sz;

	if (pid <= 0 || name == NULL || namesz == 0 || ppid == NULL)
		return -1;

#if defined(__NetBSD__)
	struct kinfo_proc2 kp;
	int mib[] = {
		CTL_KERN, KERN_PROC2, KERN_PROC_PID,
		(int)pid, sizeof(kp), 1
	};

	sz = sizeof(kp);
	if (sysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &kp, &sz, NULL, 0) == -1 || sz != sizeof(kp))
		return -1;

	snprintf(name, namesz, "%s", kp.p_comm);
	*ppid = kp.p_ppid;

#elif defined(__OpenBSD__)
	struct kinfo_proc kp;
	int mib[] = {
		CTL_KERN, KERN_PROC, KERN_PROC_PID,
		(int)pid, sizeof(kp), 1
	};

	sz = sizeof(kp);
	if (sysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &kp, &sz, NULL, 0) == -1 || sz != sizeof(kp))
		return -1;

	snprintf(name, namesz, "%s", kp.p_comm);
	*ppid = kp.p_ppid;

#elif defined(__DragonFly__)
	struct kinfo_proc kp;
	int mib[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid };

	sz = sizeof(kp);
	if (sysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &kp, &sz, NULL, 0) == -1 || sz != sizeof(kp))
		return -1;

	snprintf(name, namesz, "%s", kp.kp_comm);
	*ppid = kp.kp_ppid;

#elif defined(__FreeBSD__) || defined(__MidnightBSD__)
	struct kinfo_proc kp;
	int mib[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid };

	sz = sizeof(kp);
	if (sysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &kp, &sz, NULL, 0) == -1 || sz != sizeof(kp))
		return -1;

	snprintf(name, namesz, "%s", kp.ki_comm);
	*ppid = kp.ki_ppid;
#endif

	return 0;
}

static const char *
term_name(const char *name)
{
	static const struct {
		const char *proc;
		const char *term;
	} terms[] = {
		{ "xterm", "XTerm" },
		{ "urxvt", "rxvt-unicode" },
		{ "st", "st" },
		{ "alacritty", "Alacritty" },
		{ "xfce4-terminal", "XFCE Terminal" },
		{ "konsole", "Konsole" },
		{ "kitty", "kitty" },
		{ "wezterm-gui", "WezTerm" },
		{ "wezterm", "WezTerm" },
		{ "gnome-terminal-server", "GNOME Terminal" },
		{ "gnome-terminal-", "GNOME Terminal" },
		{ "screen", "GNU Screen" },
		{ "SCREEN", "GNU Screen" }
	};
	size_t i;

	for (i = 0; i < sizeof(terms) / sizeof(terms[0]); i++) {
		if (strcmp(name, terms[i].proc) == 0)
			return terms[i].term;
	}

	if (strncmp(name, "tmux", 4) == 0 &&
	    (name[4] == '\0' || name[4] == ':'))
		return "tmux";

	return NULL;
}

static void
get_term(void)
{
	char name[BUFSIZ];
	const char *term;
	pid_t pid, ppid;
	int i;

	/*
	 * Walk the parent-process chain. The nearest recognized
	 * terminal process takes precedence over inherited environment
	 * variables.
	 */
	pid = getppid();
	for (i = 0; i < 32 && pid > 1; i++) {
		if (get_procinfo(pid, name, sizeof(name), &ppid) == -1)
			break;

		if ((term = term_name(name)) != NULL)
			goto done;

		if (ppid <= 1 || ppid == pid)
			break;

		pid = ppid;
	}

	if ((term = getenv("TMUX")) != NULL && *term != '\0') {
		term = "tmux";
		goto done;
	}
	if ((term = getenv("STY")) != NULL && *term != '\0') {
		term = "GNU Screen";
		goto done;
	}
	if ((term = getenv("XTERM_VERSION")) != NULL && *term != '\0') {
		term = "XTerm";
		goto done;
	}
	if ((term = getenv("KONSOLE_VERSION")) != NULL &&
	    *term != '\0') {
		term = "Konsole";
		goto done;
	}
	if (((term = getenv("KITTY_PID")) != NULL && *term != '\0') ||
	    ((term = getenv("KITTY_INSTALLATION_DIR")) != NULL &&
	    *term != '\0')) {
		term = "kitty";
		goto done;
	}
	if ((term = getenv("WEZTERM_PANE")) != NULL && *term != '\0') {
		term = "WezTerm";
		goto done;
	}
	if (((term = getenv("GNOME_TERMINAL_SCREEN")) != NULL &&
	    *term != '\0') ||
	    ((term = getenv("GNOME_TERMINAL_SERVICE")) != NULL &&
	    *term != '\0')) {
		term = "GNOME Terminal";
		goto done;
	}

	/* Fall back to the terminal device. */
	term = NULL;
	if (isatty(STDOUT_FILENO))
		term = ttyname(STDOUT_FILENO);
	if (term == NULL && isatty(STDIN_FILENO))
		term = ttyname(STDIN_FILENO);
	if (term == NULL && isatty(STDERR_FILENO))
		term = ttyname(STDERR_FILENO);

done:
	if (term == NULL || *term == '\0')
		return;

	cpr("Terminal", OS_COLOR, "%s", term);
}

static void
get_user(void)
{
	struct passwd *pw;

	if ((pw = getpwuid(getuid())) == NULL)
		errx(1, "unknown uid %u", getuid());

	cpr("User", OS_COLOR, "%s", pw->pw_name);
}

static void
get_cpu(void)
{
	char buf[BUFSIZ];
	size_t sz;
#ifdef __OpenBSD__
	int model_mib[] = { CTL_HW, HW_MODEL };
#endif

#ifdef __OpenBSD__
	sz = getsysctl(model_mib, 2, buf, sizeof(buf));
#else
	sz = sizeof(buf);
	if (sysctlbyname("machdep.cpu_brand", buf, &sz, NULL, 0) == -1) {
		sz = sizeof(buf);
		if (sysctlbyname("hw.model", buf, &sz, NULL, 0) == -1)
			err(1, "sysctl(hw.model)");
	}
#endif

	if (sz >= sizeof(buf))
		errx(1, "CPU brand string too large");

	buf[sz] = '\0';
	sqz(buf);

	cpr("CPU", OS_COLOR, "%s", buf);
}

static void
get_cores(void)
{
	long nmax;
#ifndef __OpenBSD__
	long ncpu;

	ncpu = sysconf(_SC_NPROCESSORS_ONLN);
	if (ncpu == -1)
		err(1, "sysconf(_SC_NPROCESSORS_ONLN)");
#else
	int ncpu;
	int c_mib[] = { CTL_HW, HW_NCPUONLINE };

	if (getsysctl(c_mib, 2, &ncpu, sizeof(ncpu)) != sizeof(ncpu))
		errx(1, "unexpected size returned by sysctl");
#endif

	nmax = sysconf(_SC_NPROCESSORS_CONF);
	if (nmax == -1)
		err(1, "sysconf(_SC_NPROCESSORS_CONF)");
	cpr("Cores", OS_COLOR, "%llu of %llu processors online",
	    (unsigned long long)ncpu, (unsigned long long)nmax);

#if defined(__FreeBSD__) || defined(__MidnightBSD__) || \
    defined(__DragonFly__)
	char buf[BUFSIZ];
	size_t sz;

	for (int i = 0; i < ncpu; i++) {
		int temp;

		sz = sizeof(temp);
		snprintf(buf, sizeof(buf), "dev.cpu.%d.temperature", i);
		if (sysctlbyname(buf, &temp, &sz, NULL, 0) == -1)
			continue;
		if (sz != sizeof(temp))
			continue;

		print_arrow();
		printf("CPU [%d]: %.1f °C\n", i + 1,
		    (temp * 0.1) - KELVIN_OFFSET);
	}

/* OpenBSD reports sensor temperatures in microkelvin. */
#elif defined(__OpenBSD__)
	struct sensordev dev;
	struct sensor sensors;
	size_t sz;
	int mib[5];
	int i, j, ncore = 0;

	mib[0] = CTL_HW;
	mib[1] = HW_SENSORS;

	for (i = 0; i < 1024; i++) {
		mib[2] = i;
		sz = sizeof(dev);

		if (sysctl(mib, 3, &dev, &sz, NULL, 0) == -1) {
			if (errno == ENXIO || errno == ENOENT)
				continue;
			err(1, "sysctl(HW_SENSORS)");
		}
		if (strncmp(dev.xname, "cpu", 3) != 0 &&
		    strncmp(dev.xname, "kate", 4) != 0 &&
		    strncmp(dev.xname, "km", 2) != 0 &&
		    strncmp(dev.xname, "ksmn", 4) != 0)
			continue;

		for (j = 0; j < dev.maxnumt[SENSOR_TEMP]; j++) {
			mib[2] = dev.num;
			mib[3] = SENSOR_TEMP;
			mib[4] = j;
			sz = sizeof(sensors);

			if (sysctl(mib, 5, &sensors, &sz, NULL, 0) == -1)
				continue;
			if (sz != sizeof(sensors))
				continue;
			if (sensors.flags & (SENSOR_FINVALID |
			    SENSOR_FUNKNOWN))
				continue;

			print_arrow();
			printf("CPU [%d]: %.1f °C\n", ++ncore,
			    (double)(sensors.value - 273150000LL) / 1e6);
		}
	}

/* Read CPU temperatures from envsys. */
#elif defined(__NetBSD__)
	prop_dictionary_t dict;
	prop_array_t array;
	prop_object_iterator_t iter, siter;
	prop_object_t obj, sensor;
	const char *desc, *p;
	double temp;
	int fd, error, i = 0;

	fd = open("/dev/sysmon", O_RDONLY);
	if (fd == -1)
		err(1, "open(/dev/sysmon)");

	error = prop_dictionary_recv_ioctl(fd, ENVSYS_GETDICTIONARY,
	    &dict);
	(void)close(fd);
	if (error != 0)
		errx(1, "ENVSYS_GETDICTIONARY: %s", strerror(error));

	iter = prop_dictionary_iterator(dict);
	if (iter == NULL)
		errx(1, "prop_dictionary_iterator");

	while ((obj = prop_object_iterator_next(iter)) != NULL) {
		array = prop_dictionary_get_keysym(dict, obj);
		if (prop_object_type(array) != PROP_TYPE_ARRAY)
			continue;

		siter = prop_array_iterator(array);
		if (siter == NULL)
			errx(1, "prop_array_iterator");

		while ((sensor = prop_object_iterator_next(siter)) != NULL) {
			if (prop_object_type(sensor) != PROP_TYPE_DICTIONARY)
				continue;

			obj = prop_dictionary_get(sensor, "description");
			if (prop_object_type(obj) != PROP_TYPE_STRING)
				continue;

			desc = prop_string_value(obj);
			if (strncmp(desc, "cpu", 3) != 0)
				continue;

			p = desc + 3;
			if (*p == ' ')
				p++;
			if (*p < '0' || *p > '9')
				continue;
			while (*p >= '0' && *p <= '9')
				p++;
			if (strcmp(p, " temperature") != 0)
				continue;

			obj = prop_dictionary_get(sensor, "type");
			if (prop_object_type(obj) != PROP_TYPE_STRING ||
			    !prop_string_equals_string(obj, "Temperature"))
				continue;

			obj = prop_dictionary_get(sensor, "state");
			if (prop_object_type(obj) != PROP_TYPE_STRING)
				continue;
			if (prop_string_equals_string(obj, "invalid") ||
			    prop_string_equals_string(obj, "unknown"))
				continue;

			obj = prop_dictionary_get(sensor, "cur-value");
			if (prop_object_type(obj) != PROP_TYPE_NUMBER)
				continue;

			temp = prop_number_signed_value(obj) / 1e6 - 273.15;

			print_arrow();
			printf("CPU [%d]: %.1f °C\n", ++i, temp);
		}

		prop_object_iterator_release(siter);
	}

	prop_object_iterator_release(iter);
	prop_object_release(dict);
#endif
}

static void
get_loadavg(void)
{
	double lavg[3];
	long ncpu;

	if (getloadavg(lavg, 3) != 3)
		err(1, "getloadavg");

	ncpu = sysconf(_SC_NPROCESSORS_ONLN);
	if (ncpu == -1)
		err(1, "sysconf(_SC_NPROCESSORS_ONLN)");
	if (ncpu == 0)
		errx(1, "no online CPUs");

	cpr("Load/CPU", OS_COLOR,
	    "%.2f, 5m %.2f, 15m %.2f",
	    lavg[0] / ncpu,
	    lavg[1] / ncpu,
	    lavg[2] / ncpu);
}

static void
get_packages(void)
{
#if defined(__OpenBSD__) || defined(__NetBSD__)
	const char *cmd = "/usr/sbin/pkg_info";
#elif defined(__DragonFly__) || defined(__FreeBSD__)
	const char *cmd = "/usr/sbin/pkg info";
#elif defined(__MidnightBSD__)
	const char *cmd = "/usr/sbin/mport list";
#else
#error Unsupported BSD variant
#endif

	FILE *f;
	size_t npkg = 0;
	int ch, have_line = 0, read_error, status;

	f = popen(cmd, "r");
	if (f == NULL)
		err(1, "popen");

	while ((ch = fgetc(f)) != EOF) {
		if (ch == '\n') {
			npkg++;
			have_line = 0;
		} else
			have_line = 1;
	}

	if (have_line)
		npkg++;
	read_error = ferror(f);
	status = pclose(f);

	if (status == -1)
		err(1, "pclose");
	if (read_error)
		errx(1, "error reading package list");
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
		errx(1, "%s failed", cmd);;

	cpr("Packages", OS_COLOR, "%zu", npkg);
}

static void
get_uptime(void)
{
	struct timeval boot;
	long up, days, hours, mins;
#ifdef __OpenBSD__
	int mib[] = { CTL_KERN, KERN_BOOTTIME };

	if (getsysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &boot, sizeof(boot)) != sizeof(boot))
		errx(1, "unexpected size returned by sysctl");
#else
	getsysctlbyname("kern.boottime", &boot, sizeof(boot));
#endif

	up = (long)(time(NULL) - boot.tv_sec + 30);
	days = up / 86400;
	hours = (up / 3600) % 24;
	mins = (up / 60) % 60;

	if (days > 0)
		cpr("Uptime", OS_COLOR, "%ld day%s, %ldh %02ldm",
		    days, days == 1 ? "" : "s", hours, mins);
	else
		cpr("Uptime", OS_COLOR, "%ldh %02ldm", hours, mins);
}

static void
get_memory(void)
{
	unsigned long long total, used, pagesize;
	long pagesz;

	pagesz = sysconf(_SC_PAGESIZE);
	if (pagesz == -1)
		err(1, "sysconf(_SC_PAGESIZE)");
	if (pagesz <= 0)
		errx(1, "invalid page size");

	pagesize = pagesz;

/* FreeBSD-family systems account for inactive pages and buffer space. */
#if defined(__FreeBSD__) || defined(__DragonFly__) || \
    defined(__MidnightBSD__)
	unsigned long long freepages, freebytes, bufspace;
	u_int pagecount, freecount, inactivecount;
	u_long physmem;
	long buf;

	getsysctlbyname("hw.physmem", &physmem, sizeof(physmem));
	total = physmem;

	getsysctlbyname("vm.stats.vm.v_free_count",
	    &pagecount, sizeof(pagecount));
	freecount = pagecount;

	getsysctlbyname("vm.stats.vm.v_inactive_count",
	    &pagecount, sizeof(pagecount));
	inactivecount = pagecount;

	getsysctlbyname("vfs.bufspace", &buf, sizeof(buf));
	if (buf < 0)
		errx(1, "negative buffer space");
	bufspace = buf;

	if (freecount > ULLONG_MAX - inactivecount)
		errx(1, "free page counter overflow");

	freepages = freecount + inactivecount;

	if (freepages > ULLONG_MAX / pagesize)
		errx(1, "free memory calculation overflow");

	freebytes = freepages * pagesize;
	if (freebytes > total || bufspace > total - freebytes)
		errx(1, "free memory exceeds physical memory");

	used = total - freebytes - bufspace;

/* NetBSD and OpenBSD report memory usage through UVM statistics. */
#elif defined(__NetBSD__) || defined(__OpenBSD__)
	unsigned long long usedpages, physpages;
#ifdef __NetBSD__
	struct uvmexp_sysctl vm;
	int mib[] = { CTL_VM, VM_UVMEXP2 };
#else
	struct uvmexp vm;
	int mib[] = { CTL_VM, VM_UVMEXP };
#endif
	if (getsysctl(mib, 2, &vm, sizeof(vm)) != sizeof(vm))
		errx(1, "unexpected size returned by sysctl");

	if (vm.npages < 0 || vm.free < 0)
		errx(1, "negative memory page counter");

	physpages = (unsigned long long)vm.npages;

#ifdef __NetBSD__
	if (vm.active < 0 || vm.wired < 0 || vm.paging < 0)
		errx(1, "negative memory page counter");

	usedpages = (unsigned long long)vm.active;

	if (usedpages > ULLONG_MAX - (unsigned long long)vm.wired)
		errx(1, "used page counter overflow");
	usedpages += (unsigned long long)vm.wired;

	if (usedpages > ULLONG_MAX - (unsigned long long)vm.paging)
		errx(1, "used page counter overflow");
	usedpages += (unsigned long long)vm.paging;

	if (usedpages > physpages)
		errx(1, "used memory exceeds physical memory");
#else
	if ((unsigned long long)vm.free > physpages)
		errx(1, "free memory exceeds physical memory");

	usedpages = physpages - (unsigned long long)vm.free;
#endif

	if (physpages > ULLONG_MAX / pagesize ||
	    usedpages > ULLONG_MAX / pagesize)
		errx(1, "memory calculation overflow");

	total = physpages * pagesize;
	used = usedpages * pagesize;
#else
#error Unsupported BSD variant
#endif

	cpr("RAM", OS_COLOR, "%.2f%% (%llu MB / %llu MB)",
	    (double)used / total * 100,
	    used / (1024ULL * 1024ULL),
	    total / (1024ULL * 1024ULL));
}

static void
get_disk(const char *mountpoint)
{
	struct statvfs sv;
	unsigned long frsize;
	long double total, used;

	if (statvfs(mountpoint, &sv) == -1)
		err(1, "statvfs: %s", mountpoint);

	/* Fall back to the preferred I/O block size. */
	frsize = sv.f_frsize != 0 ? sv.f_frsize : sv.f_bsize;

	if (frsize == 0 ||
	    sv.f_blocks == (fsblkcnt_t)-1 ||
	    sv.f_bfree == (fsblkcnt_t)-1 ||
	    sv.f_bfree > sv.f_blocks)
		return;

	total = (long double)sv.f_blocks * frsize;
	if (total == 0)
		return;

	used = ((long double)sv.f_blocks - sv.f_bfree) * frsize;

	cpr("Disk", OS_COLOR, "%s: %.2Lf%% (%.2Lf GB / %.2Lf GB)",
	    mountpoint, used / total * 100,
	    used / 1e9L, total / 1e9L);
}

static void
get_host(void)
{
	char vendor[BUFSIZ], product[BUFSIZ];
	size_t sz;

	vendor[0] = '\0';
	product[0] = '\0';

#if defined(__NetBSD__)
	/* Prefer the DMI product name; fall back to the system version. */
	sz = sizeof(product);
	if (sysctlbyname("machdep.dmi.system-product", product,
	    &sz, NULL, 0) == 0 && sz > 0 && sz < sizeof(product))
		product[sz] = '\0';
	else
		product[0] = '\0';

	if (product[0] == '\0') {
		sz = sizeof(product);
		if (sysctlbyname("machdep.dmi.system-version", product,
		    &sz, NULL, 0) == 0 && sz > 0 && sz < sizeof(product))
			product[sz] = '\0';
		else
			product[0] = '\0';
	}

	sz = sizeof(vendor);
	if (sysctlbyname("machdep.dmi.system-vendor", vendor,
	    &sz, NULL, 0) == 0 && sz > 0 && sz < sizeof(vendor))
		vendor[sz] = '\0';
	else
		vendor[0] = '\0';

#elif defined(__OpenBSD__)
	int mib[2] = { CTL_HW, HW_VENDOR };

	sz = sizeof(vendor);
	if (sysctl(mib, 2, vendor, &sz, NULL, 0) == 0 &&
	    sz > 0 && sz < sizeof(vendor))
		vendor[sz] = '\0';
	else
		vendor[0] = '\0';

	mib[1] = HW_PRODUCT;
	sz = sizeof(product);
	if (sysctl(mib, 2, product, &sz, NULL, 0) == 0 &&
	    sz > 0 && sz < sizeof(product))
		product[sz] = '\0';
	else
		product[0] = '\0';

#elif defined(__FreeBSD__) || defined(__MidnightBSD__)
	if (kenv(KENV_GET, "smbios.system.maker",
	    vendor, sizeof(vendor)) == -1)
		vendor[0] = '\0';
	else
		vendor[sizeof(vendor) - 1] = '\0';

	if (kenv(KENV_GET, "smbios.system.product",
	    product, sizeof(product)) == -1)
		product[0] = '\0';
	else
		product[sizeof(product) - 1] = '\0';

#elif defined(__DragonFly__)
	sz = sizeof(product);
	if (sysctlbyname("hw.model", product, &sz, NULL, 0) == 0 &&
	    sz > 0 && sz < sizeof(product))
		product[sz] = '\0';
	else
		product[0] = '\0';
#endif

	if (vendor[0] != '\0' && product[0] != '\0')
		cpr("Host", OS_COLOR, "%s %s", vendor, product);
	else if (product[0] != '\0')
		cpr("Host", OS_COLOR, "%s", product);
	else if (vendor[0] != '\0')
		cpr("Host", OS_COLOR, "%s", vendor);
}

static void
get_sysinfo(void)
{
	struct utsname un;

	if (uname(&un) == -1)
		err(1, "uname");

	cpr("OS", OS_COLOR, "%s", un.sysname);
	cpr("Release", OS_COLOR, "%s", un.release);
	cpr("Arch", OS_COLOR, "%s", un.machine);
}

_Noreturn static void
version(void)
{
	printf("%s v%s (built %s %s)\n",
	    getprogname(), VERSION, __DATE__, __TIME__);
	exit(EXIT_SUCCESS);
}

_Noreturn static void
usage(int status)
{
	FILE *out = status == EXIT_SUCCESS ? stdout : stderr;

	fprintf(out, "usage: %s [-h|-n|-v] [-a left|right] "
	    "[-f mountpoint] [-p sections] [-c color]\n"
	    "   -h          Show this help text\n"
	    "   -n          Turn off colors\n"
	    "   -v          Show version and build info\n"
	    "   -a          Label alignment (left or right; default: left)\n"
	    "   -f          Filesystem mountpoint (default: /)\n"
	    "   -p          Comma-separated sections to print\n"
	    "   -c          Set label color\n",
	    getprogname());

	exit(status);
}

int
main(int argc, char **argv)
{
	const char *mountpoint = "/";
	unsigned int flags = PRINT_ALL;
	int ch;

	color_flag = isatty(STDOUT_FILENO);
	while ((ch = getopt(argc, argv, "a:hnvf:p:c:")) != -1) {
		switch (ch) {
		case 'h':
			usage(EXIT_SUCCESS);
			break;
		case 'n':
			color_flag = 0;
			break;
		case 'v':
			version();
			break;
		case 'a':
			if (strcmp(optarg, "right") == 0)
				align_right = 1;
			else if (strcmp(optarg, "left") != 0)
				errx(1, "invalid alignment: %s", optarg);
			break;
		case 'f':
			mountpoint = optarg;
			break;
		case 'p':
			flags = parse_print_list(optarg);
			break;
		case 'c':
			label_c = get_color(optarg);
			color_flag = 1;
			break;
		default:
			usage(EXIT_FAILURE);
		}
	}

	if (optind != argc)
		usage(EXIT_FAILURE);

	if (flags & PRINT_SYSINFO) {
		get_sysinfo();
		get_host();
	}
	if (flags & PRINT_USER) {
		get_user();
		get_shell();
		get_term();
	}
	if (flags & PRINT_PACKAGES)
		get_packages();
	if (flags & PRINT_UPTIME)
		get_uptime();
	if (flags & PRINT_MEMORY)
		get_memory();
	if (flags & PRINT_DISK)
		get_disk(mountpoint);
	if (flags & PRINT_CPU)
		get_cpu();
	if (flags & PRINT_LOADAVG)
		get_loadavg();
	if (flags & PRINT_CPU)
		get_cores();

	return EXIT_SUCCESS;
}
