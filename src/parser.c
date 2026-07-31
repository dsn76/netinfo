/*
 * parser.c — dig-like CLI argument parser
 */

#include "netinfo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>

/*
 * Parse @server forms:
 *   @1.1.1.1
 *   @1.1.1.1:53
 *   @8.8.8.8:5353
 *   @[2001:4860:4860::8888]
 *   @[2001:4860:4860::8888]:53
 *   @2001:4860:4860::8888
 */
static int parse_server_arg(const char *arg, struct netinfo_ctx *ctx)
{
    const char *s = arg;

    if (*s == '@')
        s++;

    if (*s == '[') {
        const char *end = strchr(s + 1, ']');
        size_t n;

        if (!end)
            return -1;
        n = (size_t)(end - (s + 1));
        if (n == 0 || n >= sizeof(ctx->server))
            return -1;
        memcpy(ctx->server, s + 1, n);
        ctx->server[n] = '\0';
        if (end[1] == ':' && end[2]) {
            int port = atoi(end + 2);
            if (port <= 0 || port > 65535)
                return -1;
            ctx->port = port;
        } else if (end[1] != '\0') {
            return -1;
        }
        return 0;
    }

    /* IPv4 or hostname with optional :port — only if a single colon and numeric port */
    {
        const char *colon = strrchr(s, ':');
        if (colon && strchr(s, ':') == colon) {
            /* exactly one colon */
            char *endptr = NULL;
            long port = strtol(colon + 1, &endptr, 10);
            if (endptr && *endptr == '\0' && port > 0 && port <= 65535) {
                size_t n = (size_t)(colon - s);
                if (n == 0 || n >= sizeof(ctx->server))
                    return -1;
                memcpy(ctx->server, s, n);
                ctx->server[n] = '\0';
                ctx->port = (int)port;
                return 0;
            }
        }
    }

    /* bare host / IPv6 without brackets */
    if (strlen(s) >= sizeof(ctx->server))
        return -1;
    strncpy(ctx->server, s, sizeof(ctx->server) - 1);
    ctx->server[sizeof(ctx->server) - 1] = '\0';
    return 0;
}

int parse_args(int argc, char **argv, struct netinfo_ctx *ctx, char **domain_out)
{
    static struct option long_options[] = {
        {"recursive", no_argument,       NULL, 'r'},
        {"json",      no_argument,       NULL, 'j'},
        {"yaml",      no_argument,       NULL, 'y'},
        {"raw",       no_argument,       NULL, 'R'},
        {"timeout",   required_argument, NULL, 't'},
        {"port",      required_argument, NULL, 'p'},
        {"verbose",   no_argument,       NULL, 'v'},
        {"help",      no_argument,       NULL, 'h'},
        {"version",   no_argument,       NULL, 'V'},
        {NULL, 0, NULL, 0}
    };
    int opt;
    int remaining;
    int arg_idx = 0;

    memset(ctx, 0, sizeof(*ctx));
    ctx->port = DNS_UDP_PORT;
    ctx->timeout = DEFAULT_TIMEOUT;
    ctx->family = AF_UNSPEC;
    ctx->depth_limit = MAX_DEPTH;

    while ((opt = getopt_long(argc, argv, "rjyRt:p:v46hV", long_options, NULL)) != -1) {
        switch (opt) {
        case 'r':
            ctx->flags |= OPT_RECURSIVE;
            break;
        case 'j':
            ctx->flags |= OPT_JSON;
            break;
        case 'y':
            ctx->flags |= OPT_YAML;
            break;
        case 'R':
            ctx->flags |= OPT_RAW;
            break;
        case 't':
            ctx->timeout = atoi(optarg);
            if (ctx->timeout <= 0) {
                fprintf(stderr, "Invalid timeout: %s\n", optarg);
                return -1;
            }
            break;
        case 'p':
            ctx->port = atoi(optarg);
            if (ctx->port <= 0 || ctx->port > 65535) {
                fprintf(stderr, "Invalid port: %s\n", optarg);
                return -1;
            }
            break;
        case 'v':
            ctx->flags |= OPT_VERBOSE;
            ctx->verbose = 1;
            break;
        case '4':
            ctx->family = AF_INET;
            ctx->flags |= OPT_IP4;
            break;
        case '6':
            ctx->family = AF_INET6;
            ctx->flags |= OPT_IP6;
            break;
        case 'h':
            printf("Usage: netinfo [options] [@server] <domain>\n"
                   "\n"
                   "Options:\n"
                   "  -r, --recursive     Recursive tree walk\n"
                   "  -j, --json          Output as JSON\n"
                   "  -y, --yaml          Output as YAML\n"
                   "  -R, --raw           Show raw TXT records\n"
                   "  -t, --timeout SEC   DNS timeout in seconds (default: %d)\n"
                   "  -p, --port PORT     DNS server port (default: %d)\n"
                   "  -v, --verbose       Verbose output\n"
                   "  -4                  Force IPv4\n"
                   "  -6                  Force IPv6\n"
                   "  -h, --help          Show this help\n"
                   "  -V, --version       Show version\n",
                   DEFAULT_TIMEOUT, DNS_UDP_PORT);
            exit(NETINFO_OK);
        case 'V':
            printf("netinfo %s\n", NETINFO_VERSION);
            exit(NETINFO_OK);
        default:
            return -1;
        }
    }

    remaining = argc - optind;
    if (remaining < 1 || remaining > 2) {
        fprintf(stderr, "usage: netinfo [options] [@server] <domain>\n");
        return -1;
    }

    if (argv[optind][0] == '@') {
        if (parse_server_arg(argv[optind], ctx) < 0) {
            fprintf(stderr, "Invalid server address: %s\n", argv[optind]);
            return -1;
        }
        arg_idx = 1;
        if (remaining < 2) {
            fprintf(stderr, "usage: netinfo [options] [@server] <domain>\n");
            return -1;
        }
    }

    *domain_out = argv[optind + arg_idx];
    return 0;
}
