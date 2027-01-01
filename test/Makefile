# Host-side tests for the pure parts of the IPL patches: no devkitPPC needed, `make -C test`.
# The sources under test are compiled as they are; the IPL-only parts sit behind IPL_CODE.
CC     ?= cc
CFLAGS ?= -std=gnu11 -Wall -Wno-unused-function -Wno-unused-variable
SRC    := ../patches/source

TESTS := padrule_test

all: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; ./$$t || exit 1; done

# the rule's pure code is compiled into the test (its statics are inspected); BS2_DIR=<dir>
# adds the checks on descrambled IPL images, which never live in the repository
padrule_test: padrule_test.c iplpad.c $(SRC)/padrule.c $(SRC)/padrule.h $(SRC)/const.h stubs/gctypes.h
	$(CC) $(CFLAGS) -Istubs -I$(SRC) -o $@ padrule_test.c

# derives a padrule_rev_table row from a descrambled IPL image: ./iplpad bs2_<revision>.bin
iplpad: iplpad.c stubs/gctypes.h
	$(CC) $(CFLAGS) -DIPLPAD_MAIN -Istubs -o $@ iplpad.c

clean:
	rm -f $(TESTS) iplpad

.PHONY: all clean
