
CC	?= cc
CFLAGS	?= -O2
CFLAGS	+= -Wall -Wextra
PREFIX	?= /usr/local
BINDIR	?= $(PREFIX)/bin
MANDIR	?= $(PREFIX)/man

INSTALL		?= install
INSTALL_PROGRAM	?= $(INSTALL) -m 755
INSTALL_MAN	?= $(INSTALL) -m644

PROG 	= bsdfetch
SRCS 	= bsdfetch.c

OS 	!= uname -s
.if $(OS) == "OpenBSD"
SRCS	+= sysctlbyname.c
.endif

OBJS    = $(SRCS:.c=.o)

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) -o $@ $(OBJS) $(LDFLAGS)

.c.o:
	$(CC) $(CFLAGS) -c $< -o $@

install: all
	mkdir -p $(DESTDIR)$(BINDIR)
	$(INSTALL_PROGRAM) $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)

install-man: install
	mkdir -p $(DESTDIR)$(MANDIR)/man1
	$(INSTALL_MAN) $(PROG).1 $(DESTDIR)$(MANDIR)/man1/

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(PROG)

clean:
	rm -f $(PROG) $(OBJS)

.PHONY: all install uninstall clean
