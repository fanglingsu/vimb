version = 4.1.0
include config.mk

all: version.h src.subdir-all

version.h: Makefile $(wildcard .git/index)
	@echo "create $@"
	$(Q)v="$$(git describe --tags 2>/dev/null)"; \
	echo "#define VERSION \"$${v:-$(version)}\"" > $@

options:
	@echo "vimb build options:"
	@echo "LIBS      = $(LIBS)"
	@echo "CFLAGS    = $(CFLAGS)"
	@echo "LDFLAGS   = $(LDFLAGS)"
	@echo "EXTCFLAGS = $(EXTCFLAGS)"
	@echo "CC        = $(CC)"

install: all
	@# binary
	install -d $(BINPREFIX)
	install -m 755 src/vimb $(BINPREFIX)/vimb
	@# extension
	install -d $(LIBDIR)
	install -m 644 src/webextension/$(EXTTARGET) $(LIBDIR)/$(EXTTARGET)
	@# man page
	install -d $(MANPREFIX)/man1
	@sed -e "s!VERSION!$(version)!g" \
		-e "s!PREFIX!$(PREFIX)!g" \
		-e "s!DATE!`date -u -r $(DOCDIR)/vimb.1 +'%m %Y' 2>/dev/null || date +'%m %Y'`!g" $(DOCDIR)/vimb.1 > $(MANPREFIX)/man1/vimb.1
	@# .desktop file
	install -d $(DOTDESKTOPPREFIX)
	install -m 644 vimb.desktop $(DOTDESKTOPPREFIX)/vimb.desktop
	@# .metainfo.xml file
	install -d $(METAINFOPREFIX)
	install -m 644 vimb.metainfo.xml $(METAINFOPREFIX)/vimb.metainfo.xml

uninstall:
	$(RM) $(BINPREFIX)/vimb
	$(RM) $(DESTDIR)$(MANDIR)/man1/vimb.1
	$(RM) $(LIBDIR)/$(EXTTARGET)
	$(RM) $(DOTDESKTOPPREFIX)/vimb.desktop
	$(RM) $(METAINFOPREFIX)/vimb.metainfo.xml

clean: src.subdir-clean test-clean
	$(Q)$(RM) src/*.gcda src/*.gcno tests/*.gcda tests/*.gcno

# Build and install vimb into a self-contained ./sandbox tree that mirrors the
# configured PREFIX, so it can be run without a system-wide install. The sandbox
# root is derived from PREFIX (sandbox$(PREFIX)) so the binary, extension and
# man layout match a real install of that prefix.
sandbox:
	$(Q)$(MAKE) clean
	$(Q)$(MAKE) RUNPREFIX=$(CURDIR)/sandbox$(PREFIX) PREFIX=$(PREFIX) EXTENSIONDIR=$(CURDIR)/sandbox$(PREFIX)/lib/vimb DESTDIR=./sandbox install

runsandbox: sandbox
	sandbox$(PREFIX)/bin/vimb

test: version.h
	$(MAKE) -C src vimb.so
	$(MAKE) -C tests

# Build with gcov instrumentation, run the tests and print per-file line
# coverage of src/. Starts from a clean tree so no stale counters survive;
# run `make clean` afterwards to get back to a normal build. The report goes
# to stdout without the lists of missed lines (run `gcovr -r . --filter src/`
# after it for those); gcovr is used if installed, else a plain gcov summary.
coverage:
	$(Q)$(MAKE) clean
	$(Q)$(MAKE) CFLAGS="--coverage -O0 -g" LDFLAGS="--coverage" test
	@if command -v gcovr >/dev/null 2>&1; then \
		gcovr -r . --filter 'src/' | cut -c1-66; \
	else \
		echo "line coverage of src/*.c (install gcovr for a full report):"; \
		cd src && for f in *.c; do \
			gcov -n -o . $$f 2>/dev/null | awk -v f="$$f" \
				"\$$0 ~ \"^File '\"f\"'\" {getline; print f \": \" \$$0}"; \
		done; \
	fi

test-clean:
	$(MAKE) -C tests clean

%.subdir-all:
	$(Q)$(MAKE) -C $*

%.subdir-clean:
	$(Q)$(MAKE) -C $* clean

.PHONY: coverage test all options install uninstall clean sandbox runsandbox
