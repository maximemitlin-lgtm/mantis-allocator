CC = gcc
CFLAGS = -Wall -Wextra -O2 -fPIC
LDFLAGS = -pthread

# Library name
NAME = mantis
STATIC_LIB = lib$(NAME).a
SHARED_LIB = lib$(NAME).so
TEST_BIN = run_tests

# Source files
HEADER = mantis.h
LIB_SRC = mantis.c
LIB_OBJ = $(LIB_SRC:.c=.o)
TEST_SRC = main.c

all: $(STATIC_LIB) $(SHARED_LIB)

$(STATIC_LIB): $(LIB_OBJ)
	ar rcs $@ $^

$(SHARED_LIB): $(LIB_OBJ)
	$(CC) -shared -o $@ $^ $(LDFLAGS)

%.o: %.c $(HEADER)
	$(CC) $(CFLAGS) -c $< -o $@

test: all
	$(CC) $(CFLAGS) $(TEST_SRC) -L. -Wl,-rpath,. -l$(NAME) $(LDFLAGS) -o $(TEST_BIN)
	./$(TEST_BIN)

debug: CFLAGS = -Wall -Wextra -g -O0 -fPIC
debug: clean all
	$(CC) $(CFLAGS) $(TEST_SRC) -L. -Wl,-rpath,. -l$(NAME) $(LDFLAGS) -o $(TEST_BIN)

# Install the library system-wide (/usr/local/lib and /usr/local/include)
install: all
	install -d /usr/local/include /usr/local/lib
	install -m 644 $(HEADER) /usr/local/include/
	install -m 644 $(STATIC_LIB) /usr/local/lib/
	install -m 755 $(SHARED_LIB) /usr/local/lib/
	ldconfig

uninstall:
	rm -f /usr/local/include/$(HEADER)
	rm -f /usr/local/lib/$(STATIC_LIB)
	rm -f /usr/local/lib/$(SHARED_LIB)
	ldconfig

clean:
	rm -f $(LIB_OBJ) $(STATIC_LIB) $(SHARED_LIB) $(TEST_BIN)

.PHONY: all test debug install uninstall clean
