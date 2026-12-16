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
.elif $(OS) == "NetBSD"
LIBS	+= -lprop
.endif

OBJS    = $(SRCS:.c=.o)

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) -o $@ $(OBJS) $(LDFLAGS) $(LIBS)

.c.o:
	$(CC) $(CFLAGS) -c $< -o $@

install: install-bin install-man

install-bin: all
	mkdir -p $(DESTDIR)$(BINDIR)
	$(INSTALL_PROGRAM) $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)

install-man: install-bin
	mkdir -p $(DESTDIR)$(MANDIR)/man1
	$(INSTALL_MAN) $(PROG).1 $(DESTDIR)$(MANDIR)/man1/

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(PROG)
	rm -f $(DESTDIR)$(MANDIR)/man1/$(PROG).1

clean:
	rm -f $(PROG) $(OBJS)

.PHONY: all install install-bin install-man 
.PHONY: uninstall clean
