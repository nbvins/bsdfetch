
# vim:ts=8

CC	?= cc
CFLAGS	?= -O2
CFLAGS	+= -Wall -Wextra
PREFIX	?= /usr/local
BINDIR	?= $(PREFIX)/bin

INSTALL_PROGRAM?= install -m 755

PROG 	= bsdfetch
SRCS 	= bsdfetch.c

OS 	!= uname -s
.if $(OS) == "OpenBSD"
SRCS	+= sysctlbyname.c
.endif

OBJS    = $(SRCS:.c=.o)

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) -o $@ $(OBJS)

.c.o:
	$(CC) $(CFLAGS) -c $< -o $@

install: all
	mkdir -p $(DESTDIR)$(BINDIR)
	$(INSTALL_PROGRAM) $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(PROG)

clean:
	rm -f $(PROG) $(PROG).core $(OBJS)

.PHONY: all install uninstall clean
