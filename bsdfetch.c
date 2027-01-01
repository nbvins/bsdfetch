/*
 * Copyright (c) 2022 - 2023 jhx <jhx0x00@gmail.com>
 * Copyright (c) 2026 - 2027 Paolo Vincenzo Olivo <vins@NetBSD.org>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES AND FITNESS.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT,
 * OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF
 * USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER
 * TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 * PERFORMANCE OF THIS SOFTWARE.
 */

#include <sys/cdefs.h>
#include <sys/statvfs.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#if defined(__FreeBSD__) || defined(__MidnightBSD__) || \
    defined(__DragonFly__)
#include <sys/user.h>
#endif

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

#if defined(__FreeBSD__) || defined(__MidnightBSD__)
#include <kenv.h>
#elif defined(__OpenBSD__)
#include <sys/sensors.h>
#include <uvm/uvm_extern.h>
#elif defined(__NetBSD__)
#include <fcntl.h>
#include <strings.h>
#include <sys/envsys.h>
#include <prop/proplib.h>
#include <uvm/uvm_extern.h>
#endif

#include <errno.h>
#include <err.h>
#include <inttypes.h>
#include <limits.h>
#include <langinfo.h>
#include <locale.h>
#include <paths.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define VERSION	"2.0"
#define RED	"\033[1;31m"		/* Bright red */
#define BLUE	"\033[1;34m"		/* Bright blue */
#define ORANGE	"\033[38;5;208m"	/* Bright orange */
#define YELLOW	"\033[1;33m"		/* Bright yellow */
#define GREEN	"\033[1;32m"		/* Bright green */
#define PURPLE	"\033[1;35m"		/* Bright purple */
#define BOLD	"\033[1m"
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

#if defined(__FreeBSD__) || defined(__MidnightBSD__) || \
    defined(__DragonFly__)
#ifndef __dead
#define __dead	__dead2
#endif /* __dead */
#endif

#define KELVIN_OFFSET	273.15
#define LABEL_WIDTH	12

enum {
	PRINT_SYSINFO	= 1 << 0,
	PRINT_ENV	= 1 << 1,
	PRINT_PACKAGES	= 1 << 2,
	PRINT_UPTIME	= 1 << 3,
	PRINT_MEMORY	= 1 << 4,
	PRINT_CPU	= 1 << 5,
	PRINT_DISK	= 1 << 6,
	PRINT_NET	= 1 << 7,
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
		fputs(label_c != NULL ? label_c : clr, stdout);

	printf(align_right ? "%*s" : "%-*s", LABEL_WIDTH, fld);
	if (color_flag)
		fputs(CEND, stdout);
	fputs(": ", stdout);

	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);

	putchar('\n');
}

static void
print_arrow(void)
{
	printf("%*s", LABEL_WIDTH + 2, "");
	if (color_flag)
		fputs(BLUE "-> " CEND, stdout);
	else
		fputs("-> ", stdout);
}

static void
print_separator(void)
{
	const char *sep = "------------";

	if (setlocale(LC_CTYPE, "") != NULL &&
	    strcasecmp(nl_langinfo(CODESET), "UTF-8") == 0)
		sep = "────────────";
	fputs(sep, stdout);
	putchar('\n');
}

/* Squeeze adjacent spaces and tabs into a single space. */
static void
sqz(char *s)
{
	char *p, *q;

	for (p = q = s; *p != '\0'; ) {
		if (*p == ' ' || *p == '\t') {
			*q++ = ' ';
			while (*p == ' ' || *p == '\t')
				p++;
		} else
			*q++ = *p++;
	}
	*q = '\0';
}

/* Read a sysctl value by name. */
#ifndef __OpenBSD__
static int
getsysctlbyname(const char *name, void *op, size_t osz)
{
	size_t sz = osz;

	if (sysctlbyname(name, op, &sz, NULL, 0) == -1)
		return -1;
	if (sz != osz) {
		errno = EIO;
		return -1;
	}
	return 0;
}
#endif

/* Read a sysctl value by MIB. */
#if defined(__NetBSD__) || defined(__OpenBSD__)
static int
getsysctl(const int *mib, u_int miblen, void *op, size_t osz)
{
	size_t sz = osz;

	if (sysctl(mib, miblen, op, &sz, NULL, 0) == -1)
		return -1;
	if (sz != osz) {
		errno = EIO;
		return -1;
	}

	return 0;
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

	if (arg == NULL || *arg == '\0')
		errx(1, "empty section list");

	while ((p = strsep(&arg, ",")) != NULL) {
		if (*p == '\0')
			errx(1, "empty section in print list");

		if (strcmp(p, "sysinfo") == 0)
			flags |= PRINT_SYSINFO;
		else if (strcmp(p, "env") == 0)
			flags |= PRINT_ENV;
		else if (strcmp(p, "packages") == 0)
			flags |= PRINT_PACKAGES;
		else if (strcmp(p, "uptime") == 0)
			flags |= PRINT_UPTIME;
		else if (strcmp(p, "memory") == 0)
			flags |= PRINT_MEMORY;
		else if (strcmp(p, "disk") == 0)
			flags |= PRINT_DISK;
		else if (strcmp(p, "net") == 0)
			flags |= PRINT_NET;
		else if (strcmp(p, "cpu") == 0)
			flags |= PRINT_CPU;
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
			shell = _PATH_BSHELL;
		else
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
#if defined(__NetBSD__)
	struct kinfo_proc2 kp;
	int mib[] = {
		CTL_KERN, KERN_PROC2, KERN_PROC_PID,
		(int)pid, sizeof(kp), 1
	};
#elif defined(__OpenBSD__)
	struct kinfo_proc kp;
	int mib[] = {
		CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid
	};
#elif defined(__DragonFly__) || defined(__FreeBSD__) || \
    defined(__MidnightBSD__)
	struct kinfo_proc kp;
	int mib[] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid };
#endif

	if (pid <= 0 || name == NULL || namesz == 0 || ppid == NULL)
		return -1;

	sz = sizeof(kp);
	if (sysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &kp, &sz, NULL, 0) == -1 || sz != sizeof(kp))
		return -1;

#if defined(__NetBSD__) || defined(__OpenBSD__)
	if (kp.p_pid != pid)
		return -1;
	snprintf(name, namesz, "%s", kp.p_comm);
	*ppid = kp.p_ppid;
#elif defined(__DragonFly__)
	if (kp.kp_pid != pid)
		return -1;
	snprintf(name, namesz, "%s", kp.kp_comm);
	*ppid = kp.kp_ppid;
#else
	if (kp.ki_pid != pid)
		return -1;
	snprintf(name, namesz, "%s", kp.ki_comm);
	*ppid = kp.ki_ppid;
#endif

	return 0;
}

static const char *
get_tty(void)
{
	const char *tty;

	if (isatty(STDOUT_FILENO) &&
	    (tty = ttyname(STDOUT_FILENO)) != NULL)
		return tty;

	if (isatty(STDIN_FILENO) &&
	    (tty = ttyname(STDIN_FILENO)) != NULL)
		return tty;

	if (isatty(STDERR_FILENO) &&
	    (tty = ttyname(STDERR_FILENO)) != NULL)
		return tty;

	return NULL;
}

static void
get_header(void)
{
	struct passwd *pw;
	char hostname[BUFSIZ];
	const char *user;

	if ((pw = getpwuid(getuid())) != NULL && pw->pw_name != NULL)
		user = pw->pw_name;
	else
		user = NULL;
	if (gethostname(hostname, sizeof(hostname)) == -1)
		return;
	hostname[sizeof(hostname) - 1] = '\0';
	putchar('\n');

	if (color_flag)
		fputs("\033[1m", stdout);
	if (user != NULL)
		printf("%s@%s\n", user, hostname);
	else
		printf("%u@%s\n", (unsigned int)getuid(), hostname);
	if (color_flag)
		fputs("\033[0m", stdout);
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
	term = get_tty();

done:
	if (term == NULL || *term == '\0')
		return;

	cpr("Terminal", OS_COLOR, "%s", term);
}

static void
get_cpu(void)
{
	char buf[BUFSIZ];
	size_t sz;
#ifdef __OpenBSD__
	int mib[] = { CTL_HW, HW_MODEL };

	sz = sizeof(buf);
	if (sysctl(mib, 2, buf, &sz, NULL, 0) == -1)
		return;

	if (sz == 0 || sz >= sizeof(buf))
		return;

	buf[sz] = '\0';
#else
	sz = sizeof(buf);
	if (sysctlbyname("machdep.cpu_brand", buf, &sz,
	    NULL, 0) == -1) {
		sz = sizeof(buf);
		if (sysctlbyname("hw.model", buf, &sz,
		    NULL, 0) == -1)
			return;
	}
#endif
	if (sz == 0 || sz >= sizeof(buf))
		return;

	buf[sz] = '\0';
	sqz(buf);

	cpr("CPU", OS_COLOR, "%s", buf);
}

static void
get_cores(void)
{
	long ncpu, nmax;
#ifdef __OpenBSD__
	int mib[] = { CTL_HW, HW_NCPUONLINE };
	int count;

	if (getsysctl(mib, 2, &count, sizeof(count)) == -1)
		return;
	ncpu = count;
#else
	ncpu = sysconf(_SC_NPROCESSORS_ONLN);
#endif

	if (ncpu <= 0)
		return;

	nmax = sysconf(_SC_NPROCESSORS_CONF);
	if (nmax < ncpu)
		nmax = ncpu;

	cpr("Cores", OS_COLOR, "%llu of %llu processors online",
	    (unsigned long long)ncpu, (unsigned long long)nmax);
}

#ifdef __NetBSD__
static int
is_cpu_temp(const char *desc)
{
	const char *p;

	if (desc == NULL || strncasecmp(desc, "cpu", 3) != 0)
		return 0;
	p = desc + 3;
	while (*p == ' ')
		p++;
	if (*p >= '0' && *p <= '9') {
		while (*p >= '0' && *p <= '9')
			p++;
	}
	if (*p != ' ')
		return 0;
	while (*p == ' ')
		p++;
	return strcasecmp(p, "temperature") == 0 ||
	    strcasecmp(p, "temp") == 0;
}
#endif

static void
get_cpu_temp(void)
{
#if defined(__FreeBSD__) || defined(__MidnightBSD__) || \
    defined(__DragonFly__)
	char buf[BUFSIZ];
	size_t sz;
	long ncpu;
	int i, temp;

	ncpu = sysconf(_SC_NPROCESSORS_ONLN);
	if (ncpu <= 0)
		return;

	for (i = 0; i < ncpu; i++) {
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

		if (sysctl(mib, 3, &dev, &sz, NULL, 0) == -1)
			continue;
		if (sz != sizeof(dev))
			continue;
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
	double temp;
	int fd, error, i = 0;

	dict = NULL;
	fd = open("/dev/sysmon", O_RDONLY);
	if (fd == -1)
		return;

	error = prop_dictionary_recv_ioctl(fd, ENVSYS_GETDICTIONARY,
	    &dict);
	(void)close(fd);
	if (error != 0 || dict == NULL) {
		if (dict != NULL)
			prop_object_release(dict);
		return;
	}

	iter = prop_dictionary_iterator(dict);
	if (iter == NULL) {
		prop_object_release(dict);
		return;
	}

	while ((obj = prop_object_iterator_next(iter)) != NULL) {
		array = prop_dictionary_get_keysym(dict, obj);
		if (array == NULL || prop_object_type(array) != PROP_TYPE_ARRAY)
			continue;

		siter = prop_array_iterator(array);
		if (siter == NULL)
			continue;

		while ((sensor = prop_object_iterator_next(siter)) != NULL) {
			if (prop_object_type(sensor) != PROP_TYPE_DICTIONARY)
				continue;

			obj = prop_dictionary_get(sensor, "description");
			if (obj == NULL ||
			    prop_object_type(obj) != PROP_TYPE_STRING)
				continue;

			if (!is_cpu_temp(prop_string_value(obj)))
				continue;

			obj = prop_dictionary_get(sensor, "type");
			if (obj == NULL ||
			    prop_object_type(obj) != PROP_TYPE_STRING ||
			    !prop_string_equals_string(obj, "Temperature"))
				continue;

			obj = prop_dictionary_get(sensor, "state");
			if (obj == NULL ||
			    prop_object_type(obj) != PROP_TYPE_STRING ||
			    prop_string_equals_string(obj, "invalid") ||
			    prop_string_equals_string(obj, "unknown"))
				continue;

			obj = prop_dictionary_get(sensor, "cur-value");
			if (obj == NULL ||
			    prop_object_type(obj) != PROP_TYPE_NUMBER)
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
		return;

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

	if (status == -1 || read_error)
		return;
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
		return;

	cpr("Packages", OS_COLOR, "%zu", npkg);
}

static void
get_uptime(void)
{
#ifdef __NetBSD__
	struct timespec boot;
#else
	struct timeval boot;
#endif
	time_t now;
	long up, days, hours, mins;

#ifdef __OpenBSD__
	int mib[] = { CTL_KERN, KERN_BOOTTIME };

	if (getsysctl(mib, sizeof(mib) / sizeof(mib[0]),
	    &boot, sizeof(boot)) == -1)
		return;
#else
	if (getsysctlbyname("kern.boottime", &boot,
	    sizeof(boot)) == -1)
		return;
#endif

	now = time(NULL);
	if (now == (time_t)-1 || boot.tv_sec <= 0 || boot.tv_sec > now)
		return;
	if ((uintmax_t)(now - boot.tv_sec) > LONG_MAX)
		return;

	up = (long)(now - boot.tv_sec);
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
	uint64_t total, used, pagesize;
	long pagesz;

	pagesz = sysconf(_SC_PAGESIZE);
	if (pagesz <= 0)
		return;

	pagesize = pagesz;

/* FreeBSD-family systems account for inactive pages and buffer space. */
#if defined(__FreeBSD__) || defined(__DragonFly__) || \
    defined(__MidnightBSD__)
	uint64_t freecount, inactivecount;
	uint64_t freebytes, bufspace;
	u_int pagecount;
	u_long physmem;
	long buf;

	if (getsysctlbyname("hw.physmem", &physmem,
	    sizeof(physmem)) == -1)
		return;
	total = (uint64_t)physmem;

	if (getsysctlbyname("vm.stats.vm.v_free_count",
	    &pagecount, sizeof(pagecount)) == -1)
		return;
	freecount = (uint64_t)pagecount;

	if (getsysctlbyname("vm.stats.vm.v_inactive_count",
	    &pagecount, sizeof(pagecount)) == -1)
		return;
	inactivecount = (uint64_t)pagecount;

	if (getsysctlbyname("vfs.bufspace", &buf,
	    sizeof(buf)) == -1)
		return;
	if (buf < 0)
		return;
	bufspace = (uint64_t)buf;

	if (freecount > UINT64_MAX - inactivecount)
		return;
	freecount += inactivecount;
	if (freecount > total / pagesize)
		return;
	freebytes = freecount * pagesize;
	if (bufspace > total - freebytes)
		return;

	used = total - freebytes - bufspace;

/* NetBSD and OpenBSD report memory usage through UVM statistics. */
#elif defined(__NetBSD__) || defined(__OpenBSD__)
	uint64_t usedpages, physpages;
#ifdef __NetBSD__
	struct uvmexp_sysctl vm;
	int mib[] = { CTL_VM, VM_UVMEXP2 };
#else
	struct uvmexp vm;
	int mib[] = { CTL_VM, VM_UVMEXP };
#endif

	if (getsysctl(mib, 2, &vm, sizeof(vm)) == -1)
		return;

	if (vm.npages < 0 || vm.free < 0)
		return;

	physpages = (uint64_t)vm.npages;

#ifdef __NetBSD__
	if (vm.active < 0 || vm.wired < 0 || vm.paging < 0)
		return;
	usedpages = (uint64_t)vm.active;

	if (usedpages > UINT64_MAX - (uint64_t)vm.wired)
		return;
	usedpages += (uint64_t)vm.wired;

	if (usedpages > UINT64_MAX - (uint64_t)vm.paging)
		return;
	usedpages += (uint64_t)vm.paging;

	if (usedpages > physpages)
		return;
#else
	if ((uint64_t)vm.free > physpages)
		return;
	usedpages = physpages - (uint64_t)vm.free;
#endif

	if (physpages > UINT64_MAX / pagesize ||
	    usedpages > UINT64_MAX / pagesize)
		return;

	total = physpages * pagesize;
	used = usedpages * pagesize;
#else
#error Unsupported BSD variant
#endif

	if (total == 0)
		return;

	cpr("RAM", OS_COLOR,
	    "%" PRIu64 " MB / %" PRIu64 " MB (%.2f%%)",
	    used / (1024 * 1024),
	    total / (1024 * 1024),
	    (double)used / total * 100);
}

static void
get_disk(const char *mountpoint)
{
	struct statvfs sv;
	unsigned long frsize;
	long double total, used;

	if (statvfs(mountpoint, &sv) == -1)
		return;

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

	cpr("Disk", OS_COLOR, "%.2Lf GB / %.2Lf GB (%.2Lf%%)",
	    used / 1e9L, total / 1e9L, used / total * 100);
}

static void
get_net(const char *preferred_if)
{
	struct ifaddrs *ifap, *ifa;
	struct sockaddr_in *sin;
	struct sockaddr_in6 *sin6;
	char buf[INET6_ADDRSTRLEN];
	int pass, family_pass;

	if (getifaddrs(&ifap) == -1)
		return;

	for (pass = 0; pass < (preferred_if != NULL ? 2 : 1); pass++) {
		/* Prefer IPv4. */
		for (ifa = ifap; ifa != NULL; ifa = ifa->ifa_next) {
			if (ifa->ifa_addr == NULL ||
			    ifa->ifa_name == NULL ||
			    !(ifa->ifa_flags & IFF_UP) ||
			    (ifa->ifa_flags & IFF_LOOPBACK) ||
			    ifa->ifa_addr->sa_family != AF_INET ||
			    ifa->ifa_addr->sa_len < sizeof(*sin) ||
			    (pass == 0 && preferred_if != NULL &&
			    strcmp(ifa->ifa_name, preferred_if) != 0) ||
			    (pass == 1 &&
			    strcmp(ifa->ifa_name, preferred_if) == 0))
				continue;

			sin = (struct sockaddr_in *)ifa->ifa_addr;

			if (sin->sin_addr.s_addr == INADDR_ANY ||
			    sin->sin_addr.s_addr == INADDR_BROADCAST ||
			    IN_MULTICAST(ntohl(sin->sin_addr.s_addr)) ||
			    (ntohl(sin->sin_addr.s_addr) &
			    0xff000000U) == 0x7f000000U)
				continue;
			if (inet_ntop(AF_INET, &sin->sin_addr,
			    buf, sizeof(buf)) == NULL)
				continue;

			cpr("Net", OS_COLOR, "%s (%s)", buf, ifa->ifa_name);
			goto done;
		}

		/* Prefer non-link-local IPv6, then link-local. */
		for (family_pass = 0; family_pass < 2; family_pass++) {
			for (ifa = ifap; ifa != NULL; ifa = ifa->ifa_next) {
				if (ifa->ifa_addr == NULL ||
				    ifa->ifa_name == NULL ||
				    !(ifa->ifa_flags & IFF_UP) ||
				    (ifa->ifa_flags & IFF_LOOPBACK) ||
				    ifa->ifa_addr->sa_family != AF_INET6 ||
				    ifa->ifa_addr->sa_len < sizeof(*sin6) ||
				    (pass == 0 && preferred_if != NULL &&
				    strcmp(ifa->ifa_name, preferred_if) != 0) ||
				    (pass == 1 &&
				    strcmp(ifa->ifa_name, preferred_if) == 0))
					continue;

				sin6 = (struct sockaddr_in6 *)ifa->ifa_addr;

				if (IN6_IS_ADDR_UNSPECIFIED(&sin6->sin6_addr) ||
				    IN6_IS_ADDR_LOOPBACK(&sin6->sin6_addr) ||
				    IN6_IS_ADDR_MULTICAST(&sin6->sin6_addr))
					continue;
				if (IN6_IS_ADDR_LINKLOCAL(&sin6->sin6_addr) !=
				    (family_pass == 1))
					continue;
				if (inet_ntop(AF_INET6, &sin6->sin6_addr,
				    buf, sizeof(buf)) == NULL)
					continue;

				if (IN6_IS_ADDR_LINKLOCAL(&sin6->sin6_addr))
					cpr("Net", OS_COLOR, "%s%%%s (%s)",
					    buf, ifa->ifa_name, ifa->ifa_name);
				else
					cpr("Net", OS_COLOR, "%s (%s)",
					    buf, ifa->ifa_name);
				goto done;
			}
		}
	}

done:
	freeifaddrs(ifap);
}

static int
is_host(const char *s)
{
	static const char * const gnr[] = {
		"To Be Filled By O.E.M.",
		"To Be Filled By OEM",
		"Default string",
		"System Product Name",
		"System manufacturer",
		"System Version",
		"Not Specified",
		"Not Applicable",
		"Not Available",
		"Unknown",
		"Undefined",
		"None",
		"N/A"
	};
	size_t i, len;

	if (s == NULL)
		return 1;
	while (*s == ' ' || *s == '\t')
		s++;

	len = strlen(s);
	while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t'))
		len--;

	for (i = 0; i < sizeof(gnr) / sizeof(gnr[0]); i++) {
		if (len == strlen(gnr[i]) &&
		    strncasecmp(s, gnr[i], len) == 0)
			return 1;
	}
	return len == 0;
}

static void
get_host(void)
{
	char vendor[BUFSIZ], product[BUFSIZ];
#if defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
	size_t sz;
#endif
	vendor[0] = '\0';
	product[0] = '\0';

#if defined(__NetBSD__)
	/* Prefer the DMI product name; fall back to the system version. */
	sz = sizeof(product);
	if (sysctlbyname("machdep.dmi.system-product",
	    product, &sz, NULL, 0) == 0 &&
	    sz > 0 && sz < sizeof(product))
		product[sz] = '\0';
	else
		product[0] = '\0';

	if (product[0] == '\0') {
		sz = sizeof(product);
		if (sysctlbyname("machdep.dmi.system-version",
		    product, &sz, NULL, 0) == 0 &&
		    sz > 0 && sz < sizeof(product))
			product[sz] = '\0';
		else
			product[0] = '\0';
	}
	sz = sizeof(vendor);
	if (sysctlbyname("machdep.dmi.system-vendor",
	    vendor, &sz, NULL, 0) == 0 &&
	    sz > 0 && sz < sizeof(vendor))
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
	if (is_host(vendor))
		vendor[0] = '\0';
	if (is_host(product))
		product[0] = '\0';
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
		return;

	cpr("OS", OS_COLOR, "%s %s (%s)",
	    un.sysname, un.release, un.machine);
}

__dead static void
version(void)
{
	printf("%s v%s (built %s %s)\n",
	    getprogname(), VERSION, __DATE__, __TIME__);
	exit(EXIT_SUCCESS);
}

__dead static void
usage(int status)
{
	FILE *out = status == EXIT_SUCCESS ? stdout : stderr;

	fprintf(out, "usage: %s [-hHnv] [-a left|right] "
	    "[-c color] [-i interface] [-m mountpoint] [-p sections]\n"
	    "   -a          Label alignment (left or right; default: left)\n"
	    "   -c          Set label color\n"
	    "   -h          Show this help text\n"
	    "   -H          Suppress the header\n"
	    "   -i          Preferred network interface\n"
	    "   -m          Filesystem mountpoint (default: /)\n"
	    "   -n          Turn off colors\n"
	    "   -p          Comma-separated sections to print "
	    "(sysinfo,env,packages,uptime,memory,disk,net,cpu)\n"
	    "   -v          Show version and build info\n",
	    getprogname());

	exit(status);
}

int
main(int argc, char **argv)
{
	const char *mountpoint = "/";
	const char *preferred_if = NULL;
	unsigned int flags = PRINT_ALL;
	int header_flag = 1;
	int ch;

	color_flag = isatty(STDOUT_FILENO);
	while ((ch = getopt(argc, argv, "a:c:hHi:m:np:v")) != -1) {
		switch (ch) {
		case 'a':
			if (strcmp(optarg, "right") == 0)
				align_right = 1;
			else if (strcmp(optarg, "left") != 0)
				errx(1, "invalid alignment: %s", optarg);
			break;
		case 'c':
			label_c = get_color(optarg);
			color_flag = 1;
			break;
		case 'h':
			usage(EXIT_SUCCESS);
			break;
		case 'H':
			header_flag = 0;
			break;
		case 'i':
			if (*optarg == '\0')
				errx(1, "empty interface name");
			preferred_if = optarg;
			break;
		case 'm':
			if (*optarg == '\0')
				errx(1, "empty mountpoint");
			mountpoint = optarg;
			break;
		case 'n':
			color_flag = 0;
			break;
		case 'p':
			flags = parse_print_list(optarg);
			break;
		case 'v':
			version();
			break;
		default:
			usage(EXIT_FAILURE);
		}
	}

	if (optind != argc)
		usage(EXIT_FAILURE);
	if (header_flag) {
		get_header();
		print_separator();
	}
	if (flags & PRINT_SYSINFO) {
		get_sysinfo();
		get_host();
	}
	if (flags & PRINT_ENV) {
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
	if (flags & PRINT_NET)
		get_net(preferred_if);
	if (flags & PRINT_CPU)
		get_cpu();
	if (flags & PRINT_CPU) {
		get_cores();
		get_cpu_temp();
	}

	if (fflush(stdout) == EOF || ferror(stdout))
		return EXIT_FAILURE;

	return EXIT_SUCCESS;
}
