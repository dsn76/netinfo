# netinfo — Makefile

CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2
LDFLAGS ?=

SRCS    = main.c dns.c txt.c tree.c parser.c printer.c json.c util.c
OBJS    = $(SRCS:.c=.o)
TARGET  = netinfo
MOCK_PORT ?= 15353

.PHONY: all clean install test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.c netinfo.h
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET) netinfo_dbg

install: $(TARGET)
	install -m 755 $(TARGET) /usr/local/bin/

# Integration test against local mock DNS (Python 3, no extra deps)
test: $(TARGET)
	@./netinfo -h >/dev/null
	@./netinfo -V >/dev/null
	@python3 test_mock_dns.py $(MOCK_PORT) >/tmp/netinfo-mockdns.log 2>&1 & \
		echo $$! > /tmp/netinfo-mockdns.pid; \
		sleep 0.3; \
		set -e; \
		./netinfo -t 2 @127.0.0.1:$(MOCK_PORT) example.com | grep -q 'Example Inc'; \
		./netinfo -r -t 2 @127.0.0.1:$(MOCK_PORT) example.com | grep -q 'REST API'; \
		./netinfo -j -r -t 2 @127.0.0.1:$(MOCK_PORT) example.com | grep -q '"name": "api"'; \
		./netinfo -R -r -t 2 @127.0.0.1:$(MOCK_PORT) example.com | grep -q 'title=Example Inc'; \
		kill `cat /tmp/netinfo-mockdns.pid` 2>/dev/null || true; \
		rm -f /tmp/netinfo-mockdns.pid; \
		echo "test ok"
