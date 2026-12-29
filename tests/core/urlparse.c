/* SPDX-License-Identifier: GPL-3.0-or-later
 * CursedC-core version of UrlParse() from Sun/Net/UrlParse.HC: protocol, host, port and path of a URL, into caller buffers
 * (the HolyC original allocates; a core program has no variadic allocator contract, so sizes are explicit and cut safely). */
#include <stdio.h>
#include <string.h>

struct url {
    char protocol[16];
    char host[64];
    int port;
    char path[128];
};

static void copy_cut(char *dst, int max, const char *src, int len)
{
    int i;
    for (i = 0; i < len && i < max - 1; i++)
        dst[i] = src[i];
    dst[i] = 0;
}

static int find_char(const char *s, char c)
{
    int i;
    for (i = 0; s[i]; i++)
        if (s[i] == c)
            return i;
    return -1;
}

static int find_dslash(const char *s)
{
    int i;
    for (i = 0; s[i]; i++)
        if (s[i] == '/' && s[i + 1] == '/')
            return i;
    return -1;
}

void url_parse(const char *u, struct url *out)
{
    int colon = find_char(u, ':'), sep = find_dslash(u), pos = 0, port;
    out->protocol[0] = 0;
    out->host[0] = 0;
    out->path[0] = 0;
    out->port = 0;
    if (colon >= 0 && sep >= 0 && colon < sep) {
        copy_cut(out->protocol, sizeof(out->protocol), u, colon);
        u = u + colon + 1;
        while (*u == '/')
            u++;
    } else
        strcpy(out->protocol, "http");
    while (u[pos]) {
        if (u[pos] == ':' || u[pos] == '/') {
            copy_cut(out->host, sizeof(out->host), u, pos);
            if (u[pos] == ':') {
                port = 0;
                pos++;
                while (u[pos] >= '0' && u[pos] <= '9') {
                    port = port * 10 + (u[pos] - '0');
                    pos++;
                }
                out->port = port;
            }
            copy_cut(out->path, sizeof(out->path), u + pos, (int)strlen(u + pos));
            return;
        }
        pos++;
    }
    copy_cut(out->host, sizeof(out->host), u, pos);
}

static void show(const char *u)
{
    struct url r;
    url_parse(u, &r);
    printf("[%s] -> %s | %s | %d | %s\n", u, r.protocol, r.host, r.port, r.path);
}

int main(void)
{
    show("http://example.org/a/b");
    show("https://example.org:8443/x?y=1");
    show("example.org");
    show("example.org:80");
    show("ftp://host");
    show("host:99/p");
    return 0;
}
