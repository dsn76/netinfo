/*
 * tree.c — build and walk the _netinfo tree
 */

#include "netinfo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tree_init(struct netinfo_ctx *ctx, const char *domain)
{
    if (!ctx || !domain || !*domain)
        return -1;

    strncpy(ctx->domain, domain, MAX_LABEL - 1);
    ctx->domain[MAX_LABEL - 1] = '\0';
    ctx->nnodes = 0;
    ctx->path_len = 0;
    if (ctx->depth_limit <= 0)
        ctx->depth_limit = MAX_DEPTH;

    return 0;
}

void tree_child_fqdn(const char *child, const char *domain,
                     char *out, size_t outlen)
{
    snprintf(out, outlen, "%s.%s.%s", NETINFO_PREFIX, child, domain);
}

struct tree_node *tree_find_by_fqdn(struct netinfo_ctx *ctx, const char *fqdn)
{
    int i;

    for (i = 0; i < ctx->nnodes; i++) {
        if (strcmp(ctx->nodes[i].name, fqdn) == 0)
            return &ctx->nodes[i];
    }
    return NULL;
}

static int parse_children(const char *val, struct tree_node *node)
{
    const char *p = val;

    node->nchildren = 0;

    while (*p && node->nchildren < MAX_CHILDREN) {
        const char *start;
        int len;
        char tmp[MAX_LABEL];

        while (*p == ' ' || *p == '\t' || *p == ',')
            p++;
        if (!*p)
            break;

        start = p;
        while (*p && *p != ',' && *p != ' ' && *p != '\t')
            p++;

        len = (int)(p - start);
        if (len <= 0 || len >= MAX_LABEL)
            continue;

        memcpy(tmp, start, (size_t)len);
        tmp[len] = '\0';

        if (!valid_child_label(tmp)) {
            fprintf(stderr, "Ignoring malformed TXT:\nchildren label '%s'\n", tmp);
            continue;
        }

        memcpy(node->children[node->nchildren], tmp, (size_t)len + 1);
        node->nchildren++;
    }

    return 0;
}

int tree_query_node(struct netinfo_ctx *ctx, const char *fqdn,
                    const char *label, int depth, struct tree_node *node)
{
    uint8_t *answer;
    int answer_len;
    int rc;
    int i;

    memset(node, 0, sizeof(*node));
    strncpy(node->name, fqdn, MAX_FQDN - 1);
    node->name[MAX_FQDN - 1] = '\0';
    if (label && *label) {
        strncpy(node->label, label, MAX_LABEL - 1);
        node->label[MAX_LABEL - 1] = '\0';
    }
    node->depth = depth;

    answer = xmalloc(DNS_MAX_PACKET);
    answer_len = DNS_MAX_PACKET;

    rc = dns_query(ctx, fqdn, 1, 16, answer, &answer_len);
    if (rc < 0) {
        free(answer);
        return -1;
    }

    if (is_nxdomain(answer, answer_len)) {
        free(answer);
        return -2;
    }

    if (txt_parse(answer, answer_len, &node->rec) < 0) {
        free(answer);
        return -1;
    }
    free(answer);

    strncpy(node->rec.name, fqdn, MAX_FQDN - 1);

    for (i = 0; i < node->rec.nkv; i++) {
        if (strcmp(node->rec.kv[i].key, "children") == 0) {
            parse_children(node->rec.kv[i].value, node);
            break;
        }
    }

    return 0;
}

static void print_loop(struct netinfo_ctx *ctx, const char *again)
{
    int i;

    fprintf(stderr, "Loop detected:\n");
    for (i = 0; i < ctx->path_len; i++) {
        fprintf(stderr, "%s", ctx->path[i]);
        if (i + 1 < ctx->path_len || again)
            fprintf(stderr, " → ");
    }
    if (again)
        fprintf(stderr, "%s", again);
    fprintf(stderr, "\n");
}

static int path_contains(struct netinfo_ctx *ctx, const char *label)
{
    int i;

    for (i = 0; i < ctx->path_len; i++) {
        if (strcmp(ctx->path[i], label) == 0)
            return 1;
    }
    return 0;
}

static int tree_add_node(struct netinfo_ctx *ctx, struct tree_node *node)
{
    if (tree_find_by_fqdn(ctx, node->name))
        return 1;

    if (ctx->nnodes >= MAX_NODES) {
        fprintf(stderr, "Too many nodes (%d)\n", MAX_NODES);
        return -1;
    }

    ctx->nodes[ctx->nnodes] = *node;
    ctx->nodes[ctx->nnodes].visited = 1;
    ctx->nnodes++;
    return 0;
}

static int tree_build_recursive(struct netinfo_ctx *ctx, const char *fqdn,
                                const char *label, int depth)
{
    struct tree_node node;
    int rc;
    int i;

    if (depth > ctx->depth_limit) {
        fprintf(stderr, "Max depth exceeded (%d)\n", ctx->depth_limit);
        return -1;
    }

    if (path_contains(ctx, label)) {
        print_loop(ctx, label);
        return -3;
    }

    if (ctx->path_len >= MAX_PATH) {
        fprintf(stderr, "Max path length exceeded\n");
        return -1;
    }

    strncpy(ctx->path[ctx->path_len], label, MAX_LABEL - 1);
    ctx->path[ctx->path_len][MAX_LABEL - 1] = '\0';
    ctx->path_len++;

    rc = tree_query_node(ctx, fqdn, label, depth, &node);
    if (rc == -2) {
        ctx->path_len--;
        return -2;
    }
    if (rc < 0) {
        ctx->path_len--;
        return -1;
    }

    rc = tree_add_node(ctx, &node);
    if (rc < 0) {
        ctx->path_len--;
        return -1;
    }

    if (ctx->flags & OPT_RECURSIVE) {
        for (i = 0; i < node.nchildren; i++) {
            char child_fqdn[MAX_FQDN];

            tree_child_fqdn(node.children[i], ctx->domain, child_fqdn, sizeof(child_fqdn));
            rc = tree_build_recursive(ctx, child_fqdn, node.children[i], depth + 1);
            if (rc == -3) {
                ctx->path_len--;
                return -3;
            }
            if (rc == -1 && ctx->verbose)
                fprintf(stderr, "DNS error querying %s\n", child_fqdn);
            /* NXDOMAIN / missing child: skip */
        }
    }

    ctx->path_len--;
    return 0;
}

/*
 * Returns:
 *   0  success
 *  -1  DNS / hard error
 *  -2  no NetInfo record (NXDOMAIN / empty root)
 *  -3  loop detected
 */
int tree_walk(struct netinfo_ctx *ctx, const char *domain)
{
    char root_fqdn[MAX_FQDN];
    int rc;

    snprintf(root_fqdn, sizeof(root_fqdn), "%s.%s", NETINFO_PREFIX, domain);
    ctx->path_len = 0;

    rc = tree_build_recursive(ctx, root_fqdn, domain, 0);
    if (rc == -2 || (rc == 0 && ctx->nnodes == 0))
        return -2;
    if (rc == 0 && ctx->nnodes > 0 && ctx->nodes[0].rec.nkv == 0)
        return -2; /* NOERROR but no usable TXT key=value pairs */
    return rc;
}
