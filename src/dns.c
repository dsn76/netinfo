/*
 * dns.c — minimal DNS client (UDP + TCP fallback, EDNS0)
 */

#define _POSIX_C_SOURCE 200809L

#include "netinfo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/select.h>
#include <netdb.h>

#ifndef DNS_FLAG_RD
#define DNS_FLAG_RD  0x0100
#endif
#ifndef DNS_FLAG_TC
#define DNS_FLAG_TC  0x0200
#endif
#ifndef DNS_RCODE_NXDOMAIN
#define DNS_RCODE_NXDOMAIN 3
#endif

#define DNS_TYPE_OPT 41

struct dns_header {
    uint16_t id;
    uint16_t flags;
    uint16_t qdcount;
    uint16_t ancount;
    uint16_t nscount;
    uint16_t arcount;
};

int dns_load_resolv_conf(char *server, size_t len)
{
    FILE *fp;
    char line[256];

    if (!server || len == 0)
        return -1;

    server[0] = '\0';
    fp = fopen("/etc/resolv.conf", "r");
    if (!fp)
        return -1;

    while (fgets(line, sizeof(line), fp)) {
        char addr[128];
        if (sscanf(line, "nameserver %127s", addr) == 1) {
            strncpy(server, addr, len - 1);
            server[len - 1] = '\0';
            fclose(fp);
            return 0;
        }
    }

    fclose(fp);
    return -1;
}

static uint16_t dns_random_id(void)
{
    static int seeded;
    if (!seeded) {
        seeded = 1;
        srand((unsigned)time(NULL) ^ (unsigned)getpid());
    }
    return (uint16_t)(rand() & 0xFFFF);
}

static int build_query(const char *name, uint16_t rclass, uint16_t rtype,
                       uint16_t id, uint8_t *buf, int bufsize)
{
    struct dns_header *h;
    uint8_t *p;
    int len;
    uint16_t net_type, net_class;

    if (!name || !buf || bufsize < 17)
        return -1;

    memset(buf, 0, (size_t)bufsize);
    h = (struct dns_header *)buf;
    h->id = htons(id);
    h->flags = htons(DNS_FLAG_RD);
    h->qdcount = htons(1);
    h->ancount = 0;
    h->nscount = 0;
    h->arcount = 0;

    p = buf + sizeof(*h);
    len = bufsize - (int)sizeof(*h);

    while (*name) {
        const char *dot = strchr(name, '.');
        int ll = dot ? (int)(dot - name) : (int)strlen(name);

        if (ll <= 0 || ll > 63 || len < ll + 1)
            return -1;

        *p++ = (uint8_t)ll;
        memcpy(p, name, (size_t)ll);
        p += ll;
        len -= ll + 1;

        if (!dot)
            break;
        name = dot + 1;
        if (*name == '\0')
            break; /* trailing dot */
    }

    if (len < 5)
        return -1;

    *p++ = 0; /* root label */
    net_type = htons(rtype);
    net_class = htons(rclass);
    memcpy(p, &net_type, 2);
    memcpy(p + 2, &net_class, 2);
    return (int)(p - buf) + 4;
}

static int add_edns0(uint8_t *buf, int pkt_len, int bufsize, int udp_size)
{
    struct dns_header *h;
    uint8_t *p;
    uint16_t type, klass, rdlen;
    uint32_t ttl;

    if (pkt_len + 11 > bufsize)
        return -1;

    h = (struct dns_header *)buf;
    h->arcount = htons(1);

    p = buf + pkt_len;
    *p++ = 0; /* NAME = root */

    type = htons(DNS_TYPE_OPT);
    memcpy(p, &type, 2);
    p += 2;

    klass = htons((uint16_t)udp_size); /* CLASS = UDP payload size */
    memcpy(p, &klass, 2);
    p += 2;

    ttl = 0; /* VERSION=0, no flags */
    memcpy(p, &ttl, 4);
    p += 4;

    rdlen = 0;
    memcpy(p, &rdlen, 2);
    p += 2;

    return (int)(p - buf);
}

static int set_sock_timeout(int s, int timeout)
{
    struct timeval tv;

    tv.tv_sec = timeout;
    tv.tv_usec = 0;
    if (setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0)
        return -1;
    if (setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) < 0)
        return -1;
    return 0;
}

static int read_n(int fd, void *buf, size_t n)
{
    uint8_t *p = buf;
    size_t got = 0;

    while (got < n) {
        ssize_t nr = read(fd, p + got, n - got);
        if (nr < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (nr == 0)
            return -1;
        got += (size_t)nr;
    }
    return 0;
}

static int write_n(int fd, const void *buf, size_t n)
{
    const uint8_t *p = buf;
    size_t sent = 0;

    while (sent < n) {
        ssize_t nw = write(fd, p + sent, n - sent);
        if (nw < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (nw == 0)
            return -1;
        sent += (size_t)nw;
    }
    return 0;
}

int is_nxdomain(const uint8_t *answer, int len)
{
    uint16_t flags;

    if (len < 12)
        return 0;
    memcpy(&flags, answer + 2, 2);
    flags = ntohs(flags);
    return (flags & 0x000F) == DNS_RCODE_NXDOMAIN;
}

int is_truncated(const uint8_t *answer, int len)
{
    uint16_t flags;

    if (len < 12)
        return 0;
    memcpy(&flags, answer + 2, 2);
    flags = ntohs(flags);
    return (flags & DNS_FLAG_TC) != 0;
}

static int response_id_ok(const uint8_t *answer, int len, uint16_t expect_id)
{
    uint16_t id;

    if (len < 12)
        return 0;
    memcpy(&id, answer, 2);
    return ntohs(id) == expect_id;
}

static int dns_query_tcp(struct netinfo_ctx *ctx, const struct addrinfo *ai,
                         const uint8_t *query, int qlen,
                         uint8_t *answer, int *answer_len, uint16_t expect_id)
{
    int ts;
    uint16_t ql, rl;
    int cap = *answer_len;

    ts = socket(ai->ai_family, SOCK_STREAM, 0);
    if (ts < 0)
        return -1;

    set_sock_timeout(ts, ctx->timeout);

    if (connect(ts, ai->ai_addr, ai->ai_addrlen) < 0) {
        close(ts);
        return -1;
    }

    ql = htons((uint16_t)qlen);
    if (write_n(ts, &ql, 2) < 0 || write_n(ts, query, (size_t)qlen) < 0) {
        close(ts);
        return -1;
    }

    if (read_n(ts, &rl, 2) < 0) {
        close(ts);
        return -1;
    }
    rl = ntohs(rl);
    if (rl < 12 || rl > (uint16_t)cap) {
        close(ts);
        return -1;
    }

    if (read_n(ts, answer, rl) < 0) {
        close(ts);
        return -1;
    }
    close(ts);

    if (!response_id_ok(answer, rl, expect_id))
        return -1;

    *answer_len = (int)rl;
    return 0;
}

int dns_query(struct netinfo_ctx *ctx,
              const char *name, uint16_t rclass, uint16_t rtype,
              uint8_t *answer, int *answer_len)
{
    uint8_t query_buf[512];
    int pkt_len;
    uint16_t qid;
    char pstr[16];
    char server_buf[INET6_ADDRSTRLEN + 16];
    const char *server;
    struct addrinfo hints, *res = NULL, *ai;
    int gai;
    int cap;

    if (!ctx || !name || !answer || !answer_len || *answer_len < 12)
        return -1;

    cap = *answer_len;
    qid = dns_random_id();

    pkt_len = build_query(name, rclass, rtype, qid, query_buf, (int)sizeof(query_buf));
    if (pkt_len < 0)
        return -1;

    pkt_len = add_edns0(query_buf, pkt_len, (int)sizeof(query_buf), MAX_EDNS0_SIZE);
    if (pkt_len < 0) {
        pkt_len = build_query(name, rclass, rtype, qid, query_buf, (int)sizeof(query_buf));
        if (pkt_len < 0)
            return -1;
    }

    if (ctx->server[0]) {
        server = ctx->server;
    } else {
        if (dns_load_resolv_conf(server_buf, sizeof(server_buf)) < 0) {
            strncpy(server_buf, "127.0.0.1", sizeof(server_buf) - 1);
            server_buf[sizeof(server_buf) - 1] = '\0';
        }
        server = server_buf;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = ctx->family ? ctx->family : AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = AI_NUMERICSERV;
    snprintf(pstr, sizeof(pstr), "%d", ctx->port);

    gai = getaddrinfo(server, pstr, &hints, &res);
    if (gai != 0) {
        if (ctx->verbose)
            fprintf(stderr, "dns: cannot resolve server '%s': %s\n",
                    server, gai_strerror(gai));
        return -1;
    }

    for (ai = res; ai; ai = ai->ai_next) {
        int s;
        ssize_t n;

        s = socket(ai->ai_family, SOCK_DGRAM, 0);
        if (s < 0)
            continue;

        set_sock_timeout(s, ctx->timeout);

        if (sendto(s, query_buf, (size_t)pkt_len, 0, ai->ai_addr, ai->ai_addrlen) < 0) {
            close(s);
            continue;
        }

        n = recvfrom(s, answer, (size_t)cap, 0, NULL, NULL);
        close(s);

        if (n < 12)
            continue;

        if (!response_id_ok(answer, (int)n, qid))
            continue;

        *answer_len = (int)n;

        if (is_truncated(answer, *answer_len)) {
            struct addrinfo thints, *tres = NULL, *tai;

            memset(&thints, 0, sizeof(thints));
            thints.ai_family = ai->ai_family;
            thints.ai_socktype = SOCK_STREAM;
            thints.ai_flags = AI_NUMERICSERV;

            if (getaddrinfo(server, pstr, &thints, &tres) != 0)
                continue;

            for (tai = tres; tai; tai = tai->ai_next) {
                *answer_len = cap;
                if (dns_query_tcp(ctx, tai, query_buf, pkt_len,
                                  answer, answer_len, qid) == 0) {
                    freeaddrinfo(tres);
                    freeaddrinfo(res);
                    return 0;
                }
            }
            freeaddrinfo(tres);
            continue;
        }

        freeaddrinfo(res);
        return 0;
    }

    freeaddrinfo(res);
    return -1;
}
