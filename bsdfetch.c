/*
 * Copyright (c) 2022 - 2023 jhx <jhx0x00@gmail.com>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#ifdef __OpenBSD__
#include <errno.h>
#include <sys/time.h>
#include <sys/sensors.h>
#include "sysctlbyname.h"
#endif

#include <err.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>
#if defined(__NetBSD__) || defined(__OpenBSD__)
#include <uvm/uvm_extern.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
    #define MAYBE_UNUSED __attribute__((unused))
#else
    #define MAYBE_UNUSED
#endif

#ifdef __OpenBSD__
#define CPU_ONLINE_FMT "%d of %ld processors online"
#else
#define CPU_ONLINE_FMT "%ld of %ld processors online"
#endif

#define VERSION	"1.1.3"
#define RED	"\033[1;31m"		/* Bright red */
#define BLUE	"\033[1;34m"		/* Bright blue */
#define ORANGE	"\033[38;5;208m"	/* Orange */
#define YELLOW	"\033[1;33m"		/* Bright yellow */
#define GREEN	"\033[1;32m"		/* Bright green */
#define CEND	"\033[0m"		/* Reset color */

#if defined(__NetBSD__)
#define OS_COLOR ORANGE
#elif defined(__OpenBSD__)
#define OS_COLOR YELLOW
#elif defined(__DragonFly__)
#define OS_COLOR GREEN
#else
#define OS_COLOR RED
#endif

static char buf[BUFSIZ];	/* buffer large enough for everything */
static int color_flag;		/* 1 => color; 0 => no color in labels */

/**
 * Print field `fld' in colour `clr' followed by formatted string.
 */
static void cpr(char* fld, char* clr, char* fmt, ...) {
	va_list ap;

	if (color_flag)
		printf("%s%s%s: ", clr, fld, CEND);
	else
		printf("%s: ", fld);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
}

/**
 * Squeeze multiple adjacent blank chars. into a single space.
 */
static void sqz(char* s) {
	for (char* p = s; *p; p++) {
		size_t n;
		if ((n = strspn(p, " \t")) > 0) {
			*p = ' ';
			memmove(p + 1, p + n, strlen(p + n) + 1);
		}
	}
}

/**
 * Retrieve a sysctl value by name.
 */
MAYBE_UNUSED static void getsysctlbyname(const char *name, void *op, 
		size_t osz) {
	size_t sz = osz;

	if (sysctlbyname(name, op, &sz, NULL, 0) == -1)
		err(1, "sysctlbyname(%s)", name);

	if (sz != osz)
		errx(1, "unexpected size returned by sysctlbyname(%s)", name);
}

/**
 * Retrieve a sysctl value by MIB.
 */
MAYBE_UNUSED static void getsysctl(const int *mib,
		u_int miblen, void *op, size_t osz) {
    size_t sz = osz;

    if (sysctl(mib, miblen, op, &sz, NULL, 0) == -1)
        err(1, "sysctl() failed at line %d", __LINE__);

    if (sz != osz)
	errx(1, "unexpected size returned by sysctl(): "
	    "expected %zu bytes, got %zu bytes", osz, sz);
}

static void get_shell(void) {
	struct passwd* pw;
	char* sh, *p;

	if ((sh = getenv("SHELL")) == NULL || *sh == '\0') {
		if ((pw = getpwuid(getuid())) == NULL)
			err(1, "getpwuid() failed");
		sh = pw->pw_shell;
	}
	if ((p = strrchr(sh, '/')) != NULL && *(p+1) != '\0')
		sh = ++p;
	cpr("Shell", OS_COLOR, sh);
}

static void get_user(void) {
	struct passwd* pw;
	char* p;

	if ((p = getenv("USER")) == NULL || *p == '\0') {
		if ((pw = getpwuid(getuid())) == NULL)
			err(1, "getpwuid() failed");
		p = pw->pw_name;
	}
	cpr("User", OS_COLOR, p);
}

static void get_cpu(void) {
	long nmax;
	size_t sz;
#ifndef __OpenBSD__
	long ncpu;
	if ((ncpu = sysconf(_SC_NPROCESSORS_ONLN)) == -1)
		err(1, "sysconf(_SC_NPROCESSORS_ONLN) failed");
#else
	int ncpu;
	int mb[2] = { CTL_HW, HW_NCPUONLINE };
	getsysctl(mb, 2, &ncpu, sizeof ncpu);
#endif
	if ((nmax = sysconf(_SC_NPROCESSORS_CONF)) == -1)
		err(1, "sysconf(_SC_NPROCESSORS_CONF) failed");

	sz = sizeof buf;
	if (sysctlbyname("machdep.cpu_brand", buf, &sz, NULL, 0) == -1) {
		sz = sizeof buf;
		if (sysctlbyname("hw.model", buf, &sz, NULL, 0) == -1)
			err(1, "error getting CPU info.");
	}

	if (sz >= sizeof buf)
   		 errx(1, "CPU brand string too large");

	buf[sz] = '\0';
	sqz(buf);	/* NetBSD needs this */
	cpr("CPU", OS_COLOR, buf);
	cpr("Cores", OS_COLOR, CPU_ONLINE_FMT, ncpu, nmax);

#if defined(__FreeBSD__) || defined(__MidnightBSD__) || defined(__DragonFly__)
#define CELSIUS	273.15
	for (int i = 0; i < (int)ncpu; i++) {
		int temp;

		sz = sizeof temp;
		snprintf(buf, sizeof buf, "dev.cpu.%d.temperature", i);
		if (sysctlbyname(buf, &temp, &sz, NULL, 0) == -1)
			continue;
		if (sz != sizeof temp)
			continue;
		if (color_flag)
			printf(BLUE " -> " CEND);
		else
			printf(" -> ");
		snprintf(buf, sizeof buf, "Core [%d]", i + 1);
		cpr(buf, OS_COLOR, "%.1f °C", (temp * 0.1) - CELSIUS);
 	}

#elif defined(__OpenBSD__)
	struct sensordev dev;
	struct sensor sensors;
	int mib[5];
	int i, j, ncore = 0;

	mib[0] = CTL_HW;
	mib[1] = HW_SENSORS;

	for (i = 0; ; i++) {
		mib[2] = i;
		sz = sizeof dev;

		if (sysctl(mib, 3, &dev, &sz, NULL, 0) == -1) {
			if (errno == ENXIO || errno == ENOENT)
				break;
			err(1, "sysctl(HW_SENSORS)");
		}

		if (strncmp(dev.xname, "cpu", 3) != 0)
			continue;

		for (j = 0; j < dev.maxnumt[SENSOR_TEMP]; j++) {
			mib[2] = dev.num;
			mib[3] = SENSOR_TEMP;
			mib[4] = j;
			sz = sizeof sensors;

			if (sysctl(mib, 5, &sensors, &sz, NULL, 0) == -1)
				continue;
			if (sensors.flags & (SENSOR_FINVALID | SENSOR_FUNKNOWN))
				continue;
			if (color_flag)
				printf(BLUE " -> " CEND);
			else
				printf(" -> ");
			snprintf(buf, sizeof buf, "Core [%d]", ++ncore);
			cpr(buf, OS_COLOR, "%.1f °C",
			    (double)(sensors.value - 273150000LL) / 1E6);
		}
	}

#elif defined(__NetBSD__)
	const char* const cmd = "/usr/sbin/envstat |"
				" awk '/ cpu[0-9]+ temperature: / { print $3 }'";
	FILE* f = popen(cmd, "r");
	if (f == NULL)
		err(1, "popen(%s) failed", cmd);
	int i = 0;

	while (fgets(buf, sizeof buf, f) != NULL) {
		float temp;

		if (sscanf(buf, "%f", &temp) != 1)
			break;
		if (color_flag)
			printf(BLUE " -> " CEND);
		else
			printf(" -> ");
		snprintf(buf, sizeof buf, "Core [%d]", ++i);
		cpr(buf, OS_COLOR, "%.1f °C", temp);
	}

	if (pclose(f) != 0)
		err(1, "pclose(%s) failed", cmd);
#endif
}

static void get_loadavg(void) {
	double lavg[3] = { 0.0 };

	if (getloadavg(lavg, 3) != 3)
		err(1, "getloadavg() failed");
	cpr("Loadavg", OS_COLOR, "%.2lf %.2lf %.2lf", lavg[0], lavg[1], lavg[2]);
}

static void get_packages(void) {

#if defined (__OpenBSD__) || defined (__NetBSD__)
	const char* const cmd = "/usr/sbin/pkg_info";

#elif defined (__DragonFly__) || defined (__FreeBSD__)
	const char* const cmd = "/usr/sbin/pkg info";

#elif defined (__MidnightBSD__)
	const char* const cmd = "/usr/sbin/mport list";

#else
#error	Unsupported BSD variant
#endif

	FILE *f = popen(cmd, "r");
	if (f == NULL)
		err(1, "popen(%s) failed", cmd);

	/* No. of packages == simple line count */
	size_t npkg = 0;
	while (fgets(buf, sizeof buf, f) != NULL)
		if (strchr(buf, '\n') != NULL)
			npkg++;

	if (pclose(f) != 0)
		err(1, "pclose(%s) failed", cmd);

	cpr("Packages", OS_COLOR, "%zu", npkg);
}

static void get_uptime(void) {
	long up, days, hours, mins;
	struct timeval t;

	getsysctlbyname("kern.boottime", &t, sizeof t);

	up = (long)(time(NULL) - t.tv_sec + 30);
	days = up / 86400;
	up %= 86400;
	hours = up / 3600;
	up %= 3600;
	mins = up / 60;

	cpr("Uptime", OS_COLOR, "%dd %dh %dm", days, hours, mins);
}

static void get_memory(void) {
	unsigned long long total, used, pagesize;
	long pagesz;

	if ((pagesz = sysconf(_SC_PAGESIZE)) == -1)
		err(1, "sysconf(_SC_PAGESIZE) failed");
	if (pagesz <= 0)
		errx(1, "invalid system page-size");

	pagesize = (unsigned long long)pagesz;

#if defined(__FreeBSD__) || defined(__DragonFly__) || defined(__MidnightBSD__)
	unsigned long long freepages, freebytes, bufspace;
	u_int pagecount, freecount, inactivecount;
	u_long physmem;
        long buf;

	getsysctlbyname("hw.physmem", &physmem, sizeof physmem);
	total = physmem;

	getsysctlbyname("vm.stats.vm.v_free_count",
		&pagecount, sizeof pagecount);
	freecount = (unsigned long long)pagecount;

	getsysctlbyname("vm.stats.vm.v_inactive_count",
		&pagecount, sizeof pagecount);
	inactivecount = (unsigned long long)pagecount;

	getsysctlbyname("vfs.bufspace", &buf, sizeof buf);
	if (buf < 0)
		errx(1, "negative buffer space");
	bufspace = (unsigned long long)buf;

	if (freecount > ULLONG_MAX - inactivecount)
		errx(1, "free page counter overflow");

	freepages = freecount + inactivecount;

	if (freepages > ULLONG_MAX / pagesize)
		errx(1, "free memory calculation overflow");

	freebytes = freepages * pagesize;

	if (freebytes > total || (unsigned long long)bufspace > total - freebytes)
		errx(1, "free memory exceeds physical memory");

	used = total - freebytes - (unsigned long long)bufspace;

#elif defined(__NetBSD__) || defined(__OpenBSD__)
	unsigned long long usedpages, inactivepages, physpages;
	#ifdef __NetBSD__
	struct uvmexp_sysctl vm;
	int mib[] = { CTL_VM, VM_UVMEXP2 };
	#else
	struct uvmexp vm;
	int mib[] = { CTL_VM, VM_UVMEXP };
	#endif

	getsysctl(mib, 2, &vm, sizeof vm);

	if (vm.npages < 0 || vm.active < 0 ||
	    vm.inactive < 0 || vm.wired < 0)
		errx(1, "negative memory page counter");

	usedpages = (unsigned long long)vm.active;
	physpages = (unsigned long long)vm.npages;
	inactivepages = (unsigned long long)vm.inactive;

	if (usedpages > ULLONG_MAX - inactivepages)
		errx(1, "used page counter overflow");

	usedpages += inactivepages;

	if (usedpages > ULLONG_MAX - (unsigned long long)vm.wired)
		errx(1, "used page counter overflow");

	usedpages += (unsigned long long)vm.wired;

	if (usedpages > physpages)
 		errx(1, "used memory exceeds physical memory");

	if (physpages > ULLONG_MAX / pagesize ||
	    usedpages > ULLONG_MAX / pagesize)
		errx(1, "memory calculation overflow");

	total = (unsigned long long)vm.npages * pagesize;
	used = usedpages * pagesize;

#else
	#error Unsupported BSD variant
#endif

	cpr("RAM", OS_COLOR, "%llu MB / %llu MB",
	    used / (1024ULL * 1024ULL),
	    total / (1024ULL * 1024ULL));
}

static void get_hostname(void) {
	if (gethostname(buf, sizeof buf) == -1)
		err(1, "gethostname() failed");
	buf[sizeof buf - 1] = '\0';

	cpr("Host", OS_COLOR, "%s", buf);
}

static void get_sysinfo(void) {
	struct utsname un;

	if (uname(&un))
		err(1, "uname() failed");
	cpr("OS", OS_COLOR, un.sysname);
	cpr("Release", OS_COLOR, un.release);
	cpr("Arch", OS_COLOR, "%s", un.machine);
}

_Noreturn static void version(void) {
	printf("%s - version %s (%s)\n",
	getprogname(),
	VERSION,
	__DATE__
	);
	exit(EXIT_SUCCESS);
}

_Noreturn static void usage(void) {
	printf( "USAGE: %s [-h|-n|-v]\n"
		"   -h  Show this help text\n"
		"   -n  Turn off colors\n"
		"   -v  Show version\n",
		getprogname());
	exit(EXIT_SUCCESS);
}

int main(int argc, char **argv) {
	color_flag = isatty(1);
	if (argc == 2) {
		if      (strcmp(argv[1], "-h") == 0)
			usage();
		else if (strcmp(argv[1], "-n") == 0)
			color_flag = 0;
		else if (strcmp(argv[1], "-v") == 0)
			version();
	}
	get_sysinfo();
	get_hostname();
	get_shell();
	get_user();
	get_packages();
	get_uptime();
	get_memory();
	get_loadavg();
	get_cpu();

	return EXIT_SUCCESS;
}
