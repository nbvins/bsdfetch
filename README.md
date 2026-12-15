# bsdfetch

**bsdfetch** displays system information on FreeBSD, OpenBSD, NetBSD,
MidnightBSD and DragonFly BSD.

Originally written by jhx0 in 2023, the project was revived in 2026 by
vins, with further development and maintenance focused on improving
the code and keeping the tool usable across the supported systems.

## Installation

Build the program:

    make

Install the binary and manual page (default prefix: `/usr/local`):

    doas make install

The installation prefix can be changed:

    make PREFIX=/usr install

For available options and further information, see `bsdfetch(1)`.

## Packages and Ports

bsdfetch is also available through:

- **NetBSD:** `sysutils/bsdfetch` ([pkgsrc](https://pkgsrc.se/sysutils/bsdfetch))
- **MidnightBSD:** `sysutils/bsdfetch` ([mports](https://github.com/MidnightBSD/mports/tree/master/sysutils/bsdfetch))

## Screenshot

<img width="336" height="299" alt="2026-12-15-224644_336x299_scrot" src="https://github.com/user-attachments/assets/d3c6df57-96e9-48b8-9db7-523dd57d7338" />

## Thanks

Thanks to everyone who contributed code, fixes, testing and suggestions:

- **Felix Palmen** — tty handling, initialization, colour output and packaging.
- **Laurent Cheylus** — OpenBSD architecture and memory support, and sensor handling fixes.
- **Lucas Holt** — MidnightBSD port.
- **rilysh** — NetBSD and DragonFly BSD ports, code cleanup and improvements.
- **Thomas Adam** — function prototype improvements.
- **Alexander Naumochkin** — USER/UID fixes and compiler warning fixes.
- **Nick Brown** — pointing out a broken README link.
