# bsdfetch

**bsdfetch** is a lightweight system information utility for BSD
systems.  It displays information about the running system directly in
your terminal. It supports FreeBSD, OpenBSD, NetBSD, DragonFly BSD and
MidnightBSD.

## Features

- Operating system and hardware information
- CPU information and temperature (when available)
- Memory usage
- Filesystem usage
- Network configuration
- System uptime
- Installed package count
- Shell and terminal information
- Customizable output colours and alignment
- Selective display of information sections

## Building and installation

bsdfetch has no external library dependencies. Building requires a
C99-compatible compiler and BSD make(1).

Build the program:

    $ make

Supported make flags include:

- PREFIX
- BINDIR
- MANDIR
- DESTDIR

Install the binary and manual page (default prefix: `/usr/local`):

    $ doas make install

## Usage

Display selected information:

    $ bsdfetch -p sysinfo,cpu,memory

Disable coloured output:

    $ bsdfetch -n

Display information without the user and hostname header:

    $ bsdfetch -H

A list of available comand-line options can be displayed with:

    $ bsdfetch -h

See bsdfetch(1) for additional documentation.

## Packages and Ports 

bsdfetch is also available through:

- **NetBSD:** `sysutils/bsdfetch` ([pkgsrc](https://pkgsrc.se/sysutils/bsdfetch))
- **MidnightBSD:** `sysutils/bsdfetch` ([mports](https://github.com/MidnightBSD/mports/tree/master/sysutils/bsdfetch))

## Screenshot

<img width="470" height="270" alt="2027-01-01-200232_470x270_scrot" src="https://github.com/user-attachments/assets/6b906934-16fd-41e8-b98a-db9ad7f1d2d1" />


## History

Originally written by jhx0 in 2023, the project was revived by vins in
2026. Development and maintenance have since focused on code quality,
portability, flexibility and continued support across the BSD family.
