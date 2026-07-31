/*
 * netinfo — distributed domain metadata via DNS TXT records
 *
 * Spec version 1.0 / client 1.0.0
 */

#ifndef NETINFO_H
#define NETINFO_H

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define NETINFO_VERSION   "1.0.0"
#define NETINFO_PREFIX    "_netinfo"

#define MAX_LABEL         256
#define MAX_FQDN          512
#define DNS_MAX_PACKET    65535
#define MAX_KEYS          128
#define MAX_VALUE         1024
#define MAX_CHILDREN      256
#define MAX_DEPTH          64
#define MAX_NODES         512
#define MAX_PATH           64
#define DNS_UDP_PORT       53
#define MAX_EDNS0_SIZE   4096
#define DEFAULT_TIMEOUT    5

/* status codes */
#define NETINFO_OK         0
#define NETINFO_ERR_ARGS   1
#define NETINFO_ERR_DNS    2
#define NETINFO_ERR_LOOP   3
#define NETINFO_ERR_DATA   4
#define NETINFO_ERR_ALLOC  5

/* option flags */
#define OPT_RECURSIVE      (1u << 0)
#define OPT_JSON           (1u << 1)
#define OPT_YAML           (1u << 2)
#define OPT_RAW            (1u << 3)
#define OPT_VERBOSE        (1u << 4)
#define OPT_IP4            (1u << 5)
#define OPT_IP6            (1u << 6)

struct key_value {
    char key[MAX_LABEL];
    char value[MAX_VALUE];
};

struct dns_record {
    char name[MAX_FQDN];
    struct key_value kv[MAX_KEYS];
    int nkv;
};

struct tree_node {
    char name[MAX_FQDN];       /* FQDN queried: _netinfo.<...> */
    char label[MAX_LABEL];     /* display name (domain or child label) */
    struct dns_record rec;
    char children[MAX_CHILDREN][MAX_LABEL];
    int nchildren;
    int depth;
    int visited;
};

struct netinfo_ctx {
    char domain[MAX_LABEL];
    char server[INET6_ADDRSTRLEN + 16];
    int port;
    int timeout;
    int family;                /* AF_INET / AF_INET6 / AF_UNSPEC */
    unsigned flags;
    int depth_limit;
    int verbose;
    struct tree_node nodes[MAX_NODES];
    int nnodes;
    /* cycle detection path (indices into nodes / labels) */
    char path[MAX_PATH][MAX_LABEL];
    int path_len;
};

/* dns.c */
int dns_query(struct netinfo_ctx *ctx, const char *name,
              uint16_t rclass, uint16_t rtype,
              uint8_t *answer, int *answer_len);
int dns_load_resolv_conf(char *server, size_t len);

/* txt.c */
int txt_parse(const uint8_t *data, int len, struct dns_record *rec);
int is_nxdomain(const uint8_t *answer, int answer_len);
int is_truncated(const uint8_t *answer, int answer_len);

/* tree.c */
int tree_init(struct netinfo_ctx *ctx, const char *domain);
int tree_query_node(struct netinfo_ctx *ctx, const char *fqdn,
                    const char *label, int depth, struct tree_node *node);
int tree_walk(struct netinfo_ctx *ctx, const char *domain);
struct tree_node *tree_find_by_fqdn(struct netinfo_ctx *ctx, const char *fqdn);
void tree_child_fqdn(const char *child, const char *domain,
                     char *out, size_t outlen);

/* parser.c */
int parse_args(int argc, char **argv, struct netinfo_ctx *ctx, char **domain_out);

/* printer.c */
int printer_text(struct netinfo_ctx *ctx, const char *domain, int recursive);
int printer_json(struct netinfo_ctx *ctx, const char *domain);
int printer_yaml(struct netinfo_ctx *ctx, const char *domain);
int printer_raw(struct netinfo_ctx *ctx, const char *domain);

/* json.c */
int json_escape(FILE *fp, const char *s);

/* util.c */
void xerror(const char *fmt, ...);
void xwarn(const char *fmt, ...);
void *xmalloc(size_t sz);
int valid_child_label(const char *s);

#endif /* NETINFO_H */
