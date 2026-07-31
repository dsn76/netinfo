/*
 * netinfo — main entry point
 *
 * Usage:
 *   netinfo example.com
 *   netinfo @1.1.1.1 example.com
 *   netinfo -r @8.8.8.8 example.com
 *   netinfo --json example.com
 */

#include "netinfo.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    struct netinfo_ctx *ctx = xmalloc(sizeof(*ctx));
    char *domain = NULL;
    int rc;
    int output_rc = 0;

    if (parse_args(argc, argv, ctx, &domain) < 0) {
        free(ctx);
        return NETINFO_ERR_ARGS;
    }

    if (tree_init(ctx, domain) < 0) {
        fprintf(stderr, "Invalid domain: %s\n", domain);
        free(ctx);
        return NETINFO_ERR_ARGS;
    }

    rc = tree_walk(ctx, domain);
    if (rc == -2) {
        fprintf(stderr, "No NetInfo record found.\n");
        free(ctx);
        return NETINFO_ERR_DATA;
    }
    if (rc == -3) {
        free(ctx);
        return NETINFO_ERR_LOOP;
    }
    if (rc < 0) {
        fprintf(stderr, "DNS server did not respond.\n");
        free(ctx);
        return NETINFO_ERR_DNS;
    }

    if (ctx->flags & OPT_JSON)
        output_rc = printer_json(ctx, domain);
    else if (ctx->flags & OPT_YAML)
        output_rc = printer_yaml(ctx, domain);
    else if (ctx->flags & OPT_RAW)
        output_rc = printer_raw(ctx, domain);
    else
        output_rc = printer_text(ctx, domain, (ctx->flags & OPT_RECURSIVE) != 0);

    free(ctx);
    return output_rc < 0 ? NETINFO_ERR_DATA : NETINFO_OK;
}
