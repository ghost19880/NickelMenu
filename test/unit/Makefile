# Unit tests for the parts which don't depend on nickel. These are built for the
# host, and require GCC and Qt 5 (e.g., qtbase5-dev).

SRC      := ../../src
TMP      := $(CURDIR)/tmp
CPPFLAGS += -I$(SRC) -I../../NickelHook -DNM_CONFIG_DIR='"$(TMP)"' -DNM_CONFIG_DIR_DISP='"nm"' -DNH_VERSION='"test"'
CFLAGS   += -std=gnu11 -g -Wall -Wextra $(SANITIZE)
CXXFLAGS += -std=gnu++11 -g -fPIC -Wall -Wextra $(SANITIZE) $(shell pkg-config --cflags Qt5Core)
LIBS     += $(shell pkg-config --libs Qt5Core)

test: config_test argtransform_test
	rm -rf $(TMP) && mkdir $(TMP)
	./config_test
	./argtransform_test

config_test: config_test.c stubs.c $(SRC)/config.c $(SRC)/generator.c $(SRC)/util.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

util.o: $(SRC)/util.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $^

argtransform_test: argtransform_test.cc $(SRC)/argtransform.cc util.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ $^ $(LIBS)

clean:
	rm -rf config_test argtransform_test util.o $(TMP)

.PHONY: test clean
