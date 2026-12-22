CPPFLAGS = -I ../

include ../config.mk

TEST_PROGS = test-util \
			 test-shortcut \
			 test-handler \
			 test-file-storage \
			 test-util-file \
			 test-util-completion \
			 test-shortcut-completion \
			 test-map \
			 test-completion \
			 test-history \
			 test-autocmd \
			 test-util-path \
			 test-setting \
			 test-hints \
			 test-util-expansion \
			 test-ext-util \
			 test-bookmark \
			 test-ex \
			 test-normal \
			 test-main

all: $(TEST_PROGS)
	$(Q)LD_LIBRARY_PATH="$(LD_LIBRARY_PATH):." gtester --verbose $(TEST_PROGS)

${TEST_PROGS}: ../$(SRCDIR)/vimb.so

# the web extension helpers are not part of vimb.so, build them into the test
test-ext-util: test-ext-util.c ../$(SRCDIR)/webextension/ext-util.c
	@echo "${CC} $@"
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ test-ext-util.c ../$(SRCDIR)/webextension/ext-util.c ../$(SRCDIR)/vimb.so $(LDFLAGS)

test-%: test-%.c
	@echo "${CC} $@"
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $< ../$(SRCDIR)/vimb.so $(LDFLAGS)

clean:
	$(RM) $(TEST_PROGS)
