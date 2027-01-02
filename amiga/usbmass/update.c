/* SPDX-License-Identifier: GPL-2.0-or-later
 * A newer kernel from GitHub, when somebody asks for it in the menu. Everything here is done by AmigaOS: its network
 * (bsdsocket.library), its secure connections (AmiSSL), and fat95 for the card. Included by usbmass.device.c.
 *
 * Looking: the list of releases, the newest one for this Pi, the first lines of what it says is new.
 * Installing, in this order, so that the Pi starts whatever happens:
 *   1. the kernel in memory, and its SHA-256 as GitHub names it: anything else is thrown away;
 *   2. the menu's saved settings out of the running kernel's file into it;
 *   3. onto the card as a NEW file, and read back;
 *   4. config.txt is kept as config.before-update.txt, then its kernel= line names the new file, with the old one in a
 *      comment above. The old kernel stays where it is. */
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/filehandler.h>
#include <proto/dos.h>
#include <resources/filesysres.h>
#ifndef ADNF_STARTPROC
#define ADNF_STARTPROC 1
#endif
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <proto/bsdsocket.h>
extern struct Library *AmiSSLBase, *AmiSSLExtBase;       /* only for the headers' own functions; ours have theirs on the stack */
#include <libraries/amisslmaster.h>
#include <proto/amisslmaster.h>
#include <proto/amissl.h>
#include <openssl/ssl.h>

#define UP_LIST  (768u * 1024u)
#define UP_IMAGE (12u * 1024u * 1024u)
struct Upd {
    volatile struct frf_um_update *w;
    struct DosLibrary *dos; struct Library *sock, *master, *ssl, *sslext;
    SSL_CTX *ctx; LONG err;
    char url[3000], name[300], head[8192], line[256];
    char root[40]; UBYTE *cfg; ULONG cfg_n, cfg_max;
};
static ULONG u_len(const char *s) { ULONG n = 0; while (s[n]) n++; return n; }
static void u_copy(char *to, const char *from, ULONG max) { ULONG i = 0; for (; i + 1 < max && from[i]; i++) to[i] = from[i]; to[i] = 0; }
static void u_add(char *to, const char *from, ULONG max) { ULONG n = u_len(to); if (n < max) u_copy(to + n, from, max - n); }
static void u_num(char *to, ULONG v, ULONG max) { char t[12]; ULONG n = 11; t[11] = 0; do t[--n] = (char)('0' + v % 10); while ((v /= 10) && n); u_add(to, t + n, max); }
static int u_starts(const char *s, const char *what, int any_case)
{
    for (; *what; s++, what++) if (*s != *what && !(any_case && (*s | 32) == (*what | 32) && (*s | 32) >= 'a' && (*s | 32) <= 'z')) return 0;
    return 1;
}
static const char *u_find(const char *s, const char *end, const char *what)
{
    for (ULONG n = u_len(what); s + n <= end; s++) if (*s == *what && u_starts(s, what, 0)) return s;
    return 0;
}
/* ---- SHA-256 (FIPS 180-4) ---- */
static const ULONG sha_k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
static void sha_block(ULONG *h, const UBYTE *p)
{
    ULONG w[64], v[8];
#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))
    for (ULONG i = 0; i < 16; i++) w[i] = (ULONG)p[4 * i] << 24 | (ULONG)p[4 * i + 1] << 16 | (ULONG)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (ULONG i = 16; i < 64; i++) {
        ULONG a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (ROR(a, 7) ^ ROR(a, 18) ^ a >> 3) + w[i - 7] + (ROR(b, 17) ^ ROR(b, 19) ^ b >> 10);
    }
    for (ULONG i = 0; i < 8; i++) v[i] = h[i];
    for (ULONG i = 0; i < 64; i++) {
        ULONG e = v[4], a = v[0];
        ULONG x = v[7] + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & v[5]) ^ (~e & v[6])) + sha_k[i] + w[i];
        ULONG y = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6]; v[6] = v[5]; v[5] = e; v[4] = v[3] + x; v[3] = v[2]; v[2] = v[1]; v[1] = a; v[0] = x + y;
    }
    for (ULONG i = 0; i < 8; i++) h[i] += v[i];
}
static void sha256(const UBYTE *p, ULONG n, ULONG *h)
{
    static const ULONG first[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    UBYTE t[128]; ULONG left = n, k;
    for (ULONG i = 0; i < 8; i++) h[i] = first[i];
    for (; left >= 64; left -= 64, p += 64) sha_block(h, p);
    k = left < 56 ? 64 : 128;
    for (ULONG i = 0; i < k; i++) t[i] = i < left ? p[i] : 0;
    t[left] = 0x80;
    for (ULONG i = 0; i < 4; i++) t[k - 1 - i] = (UBYTE)(n << 3 >> 8 * i);
    t[k - 5] = (UBYTE)(n >> 29);
    sha_block(h, t); if (k == 128) sha_block(h, t + 64);
}
static int sha_same(const ULONG *h, const char *hex)
{
    for (ULONG i = 0; i < 64; i++) {
        ULONG c = (UBYTE)hex[i], v = h[i / 8] >> (28 - 4 * (i & 7)) & 15;
        if (c != (v < 10 ? '0' + v : 'a' + v - 10)) return 0;
    }
    return 1;
}
/* ---- one file by https; redirects are followed. 0: all of it is in `to` ---- */
#ifndef FRF_UPDATE_TEST
static ULONG get_one(struct Upd *u, UBYTE *to, ULONG max, ULONG *got, ULONG whole, int *again)
{
    struct Library *SocketBase = u->sock, *AmiSSLBase = u->ssl, *AmiSSLExtBase = u->sslext; (void)AmiSSLExtBase;
    char *host = u->name, *path; struct hostent *e; struct sockaddr_in a; SSL *s = 0; LONG fd, n; ULONG r = FRF_UPE_HOST, hn = 0, chunked = 0, code;
    *again = 0; *got = 0;
    if (!u_starts(u->url, "https://", 0)) return FRF_UPE_ANSWER;
    u_copy(host, u->url + 8, sizeof u->name);
    for (path = host; *path && *path != '/'; path++) ;
    *path = 0; path = u->url + 8 + u_len(host);
    for (ULONG i = 0; i < sizeof a; i++) ((UBYTE *)&a)[i] = 0;
    e = gethostbyname(host); if (!e) return r;
    a.sin_len = sizeof a; a.sin_family = AF_INET; a.sin_port = 443;
    for (ULONG i = 0; i < 4; i++) ((UBYTE *)&a.sin_addr)[i] = ((UBYTE *)e->h_addr_list[0])[i];
    fd = socket(AF_INET, SOCK_STREAM, 0); if (fd < 0) return FRF_UPE_NET;
    { struct timeval t; t.tv_sec = 30; t.tv_usec = 0; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t); }
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) { r = FRF_UPE_NET; goto out; }
    s = SSL_new(u->ctx); r = FRF_UPE_SSL; if (!s) goto out;
    SSL_set_fd(s, fd);
    SSL_ctrl(s, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name, host);
    if (!SSL_set1_host(s, host)) goto out;
    if (SSL_connect(s) != 1) { LONG v = SSL_get_verify_result(s); u->w->detail = v; if (v) r = v == 9 || v == 10 ? FRF_UPE_CLOCK : FRF_UPE_CERT; goto out; }
    r = FRF_UPE_HTTP;
    u_copy(u->head, "GET ", sizeof u->head); u_add(u->head, path, sizeof u->head);
    u_add(u->head, " HTTP/1.1\r\nHost: ", sizeof u->head); u_add(u->head, host, sizeof u->head);
    u_add(u->head, "\r\nUser-Agent: EMU68AGA\r\nAccept: */*\r\nConnection: close\r\n\r\n", sizeof u->head);
    n = u_len(u->head); if (SSL_write(s, u->head, n) != n) goto out;
    for (;;) {                                          /* the head, a byte at a time: what follows belongs to the file */
        if (hn + 1 >= sizeof u->head) {                 /* a long one: what matters stands in lines of its own, drop the first half */
            for (ULONG i = 0; i < 4096; i++) u->head[16 + i] = u->head[hn - 4096 + i];
            hn = 4112;
        }
        if (SSL_read(s, u->head + hn, 1) != 1) goto out;
        u->head[++hn] = 0;
        if (hn >= 2 && u->head[hn - 1] == '\n' && (u->head[hn - 2] == '\n' || (hn >= 4 && u->head[hn - 3] == '\n'))) break;
        if (hn >= 2 && u->head[hn - 1] == '\n') {       /* a whole line: taken at once */
            ULONG b = hn - 1; while (b && u->head[b - 1] != '\n') b--;
            if (u_starts(u->head + b, "location:", 1)) {
                const char *p = u->head + b + 9; ULONG k = 0;
                while (*p == ' ') p++;
                while (*p > ' ' && k + 1 < sizeof u->url) u->url[k++] = *p++;
                u->url[k] = 0; *again = 1;
            }
            if (u_starts(u->head + b, "transfer-encoding: chunked", 1)) chunked = 1;
        }
    }
    code = (ULONG)(u->head[9] - '0') * 100 + (ULONG)(u->head[10] - '0') * 10 + (ULONG)(u->head[11] - '0');
    u->w->detail = code;
    if (code >= 300 && code < 400 && *again) { r = 0; goto out; }
    *again = 0;
    if (code != 200) goto out;
    for (ULONG left = 0;;) {
        if (chunked && !left) {
            ULONG v = 0, any = 0; char c;
            for (;;) {
                if (SSL_read(s, &c, 1) != 1) goto out;
                if (c == '\n') { if (any) break; continue; }
                if (c == '\r') continue;
                if (any == 2) continue;
                if (c >= '0' && c <= '9') v = v * 16 + (c - '0'); else if ((c | 32) >= 'a' && (c | 32) <= 'f') v = v * 16 + ((c | 32) - 'a' + 10); else { any = 2; continue; }
                any = 1;
            }
            if (!v) { r = 0; break; }
            left = v;
        }
        n = (LONG)(max - *got); if (!n) { r = FRF_UPE_ANSWER; break; }
        if (n > 16384) n = 16384;
        if (chunked && (ULONG)n > left) n = (LONG)left;
        n = SSL_read(s, to + *got, n);
        if (n <= 0) { if (!chunked && *got && (!whole || *got == whole)) r = 0; break; }
        *got += (ULONG)n; if (chunked) left -= (ULONG)n;
        if (whole) { u->w->percent = *got / (whole / 100 + 1); if (*got == whole) { r = 0; break; } }
    }
out:
    if (s) { SSL_shutdown(s); SSL_free(s); }
    CloseSocket(fd);
    return r;
}
static ULONG get(struct Upd *u, UBYTE *to, ULONG max, ULONG *got, ULONG whole)
{
    int again = 1; ULONG r = 0;
    for (ULONG i = 0; i < 6 && again && !r; i++) r = get_one(u, to, max, got, whole, &again);
    return r ? r : again ? FRF_UPE_HTTP : 0;
}
static ULONG net_open(struct Upd *u)
{
    struct Library *AmiSSLMasterBase, *AmiSSLBase; struct TagItem t[7]; struct DosLibrary *DOSBase = u->dos;
    struct DateStamp now;
    DateStamp(&now); if (now.ds_Days < 17530) return FRF_UPE_CLOCK;     /* before 2026: certificates would all be from the future */
    u->sock = OpenLibrary("bsdsocket.library", 4); if (!u->sock) return FRF_UPE_NET;
    u->master = AmiSSLMasterBase = OpenLibrary("amisslmaster.library", AMISSLMASTER_MIN_VERSION); if (!u->master) return FRF_UPE_SSL;
    t[0].ti_Tag = AmiSSL_UsesOpenSSLStructs; t[0].ti_Data = FALSE;
    t[1].ti_Tag = AmiSSL_GetAmiSSLBase; t[1].ti_Data = (ULONG)&u->ssl;
    t[2].ti_Tag = AmiSSL_GetAmiSSLExtBase; t[2].ti_Data = (ULONG)&u->sslext;
    t[3].ti_Tag = AmiSSL_SocketBase; t[3].ti_Data = (ULONG)u->sock;
    t[4].ti_Tag = AmiSSL_ErrNoPtr; t[4].ti_Data = (ULONG)&u->err;
    t[5].ti_Tag = TAG_DONE; t[5].ti_Data = 0;
    if (OpenAmiSSLTagList(AMISSL_V3xx, t) || !u->ssl) { u->ssl = 0; return FRF_UPE_SSL; }
    AmiSSLBase = u->ssl;
    u->ctx = SSL_CTX_new(TLS_client_method()); if (!u->ctx) return FRF_UPE_SSL;
    SSL_CTX_set_default_verify_paths(u->ctx);
    SSL_CTX_set_verify(u->ctx, SSL_VERIFY_PEER, 0);
    return 0;
}
static void net_close(struct Upd *u)
{
    struct Library *AmiSSLMasterBase = u->master, *AmiSSLBase = u->ssl;
    if (u->ctx) SSL_CTX_free(u->ctx);
    if (u->ssl) CloseAmiSSL();
    if (u->master) CloseLibrary(u->master);
    if (u->sock) CloseLibrary(u->sock);
    u->ctx = 0; u->ssl = u->master = u->sock = 0;
}
#else           /* the same from files, for an emulator without a network */
static ULONG get(struct Upd *u, UBYTE *to, ULONG max, ULONG *got, ULONG whole)
{
    struct DosLibrary *DOSBase = u->dos; LONG n; BPTR f = Open(whole ? "SYS:image" : "SYS:list", MODE_OLDFILE);
    *got = 0; if (!f) return FRF_UPE_HTTP;
    while ((n = Read(f, to + *got, max - *got > 65536 ? 65536 : max - *got)) > 0) { *got += n; if (whole) u->w->percent = *got / (whole / 100 + 1); }
    Close(f); return 0;
}
static ULONG net_open(struct Upd *u) { (void)u; return 0; }
static void net_close(struct Upd *u) { (void)u; }
#endif
/* ---- as much JSON as the list needs. Every function: where to go on, 0 at something broken ---- */
static const char *j_space(const char *p, const char *e) { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; return p; }
static const char *j_string(const char *p, const char *e) { for (p++; p < e; p++) { if (*p == '\\') p++; else if (*p == '"') return p + 1; } return 0; }
static const char *j_skip(const char *p, const char *e)
{
    ULONG deep = 0;
    for (p = j_space(p, e); p && p < e; p = j_space(p, e)) {
        if (*p == '"') p = j_string(p, e);
        else if (*p == '{' || *p == '[') { deep++; p++; continue; }
        else if (*p == '}' || *p == ']') { if (!deep) return p; deep--; p++; }
        else if (*p == ',' || *p == ':') { p++; continue; }
        else while (p < e && *p != ',' && *p != '}' && *p != ']' && *p > ' ') p++;
        if (!p || !deep) return p;
    }
    return 0;
}
static const char *j_member(const char *obj, const char *e, const char *key)    /* the value, or 0 */
{
    const char *p = j_space(obj, e); ULONG n = u_len(key);
    if (p >= e || *p != '{') return 0;
    for (p++; p; ) {
        const char *k = p = j_space(p, e);
        if (p >= e || *p != '"') return 0;
        p = j_string(p, e); if (!p) return 0;
        int it = (ULONG)(p - k) == n + 2 && u_starts(k + 1, key, 0);
        p = j_space(p, e); if (p >= e || *p != ':') return 0;
        p = j_space(p + 1, e); if (it) return p;
        p = j_skip(p, e); if (!p) return 0;
        p = j_space(p, e); if (p >= e || *p != ',') return 0;
        p++;
    }
    return 0;
}
static void j_text(const char *p, const char *e, char *to, ULONG max)           /* a string's value, plain letters */
{
    ULONG n = 0; to[0] = 0;
    if (!p || p >= e || *p != '"') return;
    for (p++; p < e && *p != '"' && n + 1 < max; p++) { if (*p == '\\' && p + 1 < e) p++; to[n++] = *p; }
    to[n] = 0;
}
static ULONG j_number(const char *p, const char *e) { ULONG v = 0; while (p && p < e && *p >= '0' && *p <= '9') v = v * 10 + (ULONG)(*p++ - '0'); return v; }
/* What is new, out of the release's text: its points ("- ..."), without the marks for bold and code, in lines */
static void news(struct Upd *u, const char *p, const char *e)
{
    volatile struct frf_um_update *w = u->w; ULONG row = 0, col = 0, in = 0, start = 1; char word[FRF_UP_WIDTH + 2]; ULONG wn = 0;
    for (ULONG i = 0; i < FRF_UP_LINES; i++) w->news[i][0] = 0;
    if (!p || *p != '"') return;
    for (p++; p < e && row < FRF_UP_LINES; p++) {
        char c = *p; int line_end = 0;
        if (c == '"') { c = ' '; line_end = 1; e = p; }
        else if (c == '\\' && p + 1 < e) {
            c = *++p;
            if (c == 'r') continue;
            if (c == 'n') { line_end = 1; c = ' '; } else if (c == 't') c = ' '; else if (c == 'u') { p += 4; c = '-'; }
        }
        if (start && !line_end) {
            if (c == '-' && p[1] == ' ') {              /* a new point */
                if (col) { row++; col = 0; }
                if (row >= FRF_UP_LINES) break;
                in = 1; start = 0; w->news[row][0] = '-'; w->news[row][1] = ' '; w->news[row][2] = 0; col = 2; continue;
            }
            if (c == '#' || (c != ' ' && !in)) in = 0;
            start = 0;
        }
        if (line_end) { if (start) in = 0; start = 1; }        /* an empty line ends a point */
        if (!in || c == '*' || c == '`') { if (line_end) wn = 0; continue; }
        if (c & 0x80) { if ((c & 0xc0) == 0x80) continue; c = '-'; }
        if (c != ' ') { if (wn < FRF_UP_WIDTH - 2) word[wn++] = c; continue; }
        if (!wn) continue;
        if (col + wn + (col > 2) > FRF_UP_WIDTH) { if (++row >= FRF_UP_LINES) break; w->news[row][0] = w->news[row][1] = ' '; w->news[row][2] = 0; col = 2; }
        if (col > 2) w->news[row][col++] = ' ';
        for (ULONG i = 0; i < wn; i++) w->news[row][col++] = word[i];
        w->news[row][col] = 0; wn = 0;
    }
}
/* the newest release for this Pi: its number, and where its kernel is */
struct Found { ULONG rc, size; const char *release; char url[300], sum[80]; };
static ULONG newest(struct Upd *u, const char *p, const char *e, struct Found *f)
{
    f->rc = 0; p = j_space(p, e);
    if (p >= e || *p != '[') return FRF_UPE_ANSWER;
    for (p++; p; ) {
        const char *a; ULONG rc; char tag[40];
        p = j_space(p, e); if (p >= e || *p != '{') break;
        j_text(j_member(p, e, "tag_name"), e, tag, sizeof tag);
        a = u_find(tag, tag + u_len(tag), (const char *)u->w->mark);
        rc = a ? j_number(a + u_len((const char *)u->w->mark), tag + u_len(tag)) : 0;
        if (rc > f->rc && (a = j_member(p, e, "assets")) && *a == '[') {
            for (a = j_space(a + 1, e); a && a < e && *a == '{'; ) {
                char nm[80]; ULONG n;
                j_text(j_member(a, e, "name"), e, nm, sizeof nm); n = u_len(nm);
                if (n > 4 && u_starts(nm + n - 4, ".img", 1)) {
                    char sum[80];
                    j_text(j_member(a, e, "digest"), e, sum, sizeof sum);
                    if (u_starts(sum, "sha256:", 0) && u_len(sum) == 71) {
                        f->rc = rc; f->release = p; u_copy(f->sum, sum + 7, sizeof f->sum); f->size = j_number(j_member(a, e, "size"), e);
                        j_text(j_member(a, e, "browser_download_url"), e, f->url, sizeof f->url);
                        u_copy((char *)u->w->tag, tag, sizeof u->w->tag);
                    }
                }
                a = j_skip(a, e); if (!a) break;
                a = j_space(a, e); if (a < e && *a == ',') a = j_space(a + 1, e);
            }
        }
        p = j_skip(p, e); if (!p) return FRF_UPE_ANSWER;
        p = j_space(p, e); if (p >= e || *p != ',') break;
        p++;
    }
    return f->rc && f->size > 1048576u && f->size < UP_IMAGE ? 0 : FRF_UPE_ANSWER;
}
static ULONG look(struct Upd *u, struct Found *f)
{
    UBYTE *b = AllocMem(UP_LIST, MEMF_PUBLIC); ULONG n, r;
    if (!b) return FRF_UPE_MEMORY;
    u_copy(u->url, "https://api.github.com/repos/", sizeof u->url); u_add(u->url, (const char *)u->w->repo, sizeof u->url);
    u_add(u->url, "/releases?per_page=8", sizeof u->url);
    r = get(u, b, UP_LIST, &n, 0);
    if (!r) r = newest(u, (char *)b, (char *)b + n, f);
    if (!r) { news(u, j_member(f->release, (char *)b + n, "body"), (char *)b + n); u->w->found = f->rc; }
    f->release = 0;
    FreeMem(b, UP_LIST); return r;
}
/* ---- the card ---- */
static BPTR u_open(struct Upd *u, const char *file, LONG mode)
{
    struct DosLibrary *DOSBase = u->dos;
    u_copy(u->name, u->root, sizeof u->name); u_add(u->name, file, sizeof u->name);
    return Open(u->name, mode);
}
static LONG u_size(struct Upd *u, BPTR f) { struct DosLibrary *DOSBase = u->dos; LONG n; Seek(f, 0, OFFSET_END); n = Seek(f, 0, OFFSET_BEGINNING); return n; }
static int has_config(struct Upd *u) { struct DosLibrary *DOSBase = u->dos; BPTR f = u_open(u, "config.txt", MODE_OLDFILE); if (f) Close(f); return f != 0; }
/* The card's FAT partition as a DOS drive. Somebody may have mounted it already: then that one, never a second time. */
static ULONG card(struct Upd *u)
{
    static const char *const dev[2] = { "brcm-emmc.device", "brcm-sdhc.device" };
    struct DosLibrary *DOSBase = u->dos; struct DosList *l; char n[8][36]; ULONG k = 0;
    l = LockDosList(LDF_DEVICES | LDF_READ);
    while ((l = NextDosEntry(l, LDF_DEVICES)) && k < 8) {
        struct FileSysStartupMsg *m = BADDR(l->dol_misc.dol_handler.dol_Startup); const UBYTE *d, *b = BADDR(l->dol_Name); const ULONG *env;
        if ((ULONG)l->dol_misc.dol_handler.dol_Startup < 64 || !TypeOfMem(m)) continue;
        d = BADDR(m->fssm_Device); env = BADDR(m->fssm_Environ);
        if (!d || !TypeOfMem((APTR)d) || !env || !TypeOfMem((APTR)env) || env[0] < DE_DOSTYPE || env[0] > 64 || (env[DE_DOSTYPE] >> 8) != 0x464154u) continue;
        if (!u_starts((const char *)d + 1, dev[0], 1) && !u_starts((const char *)d + 1, dev[1], 1)) continue;
        for (ULONG i = 0; i < b[0] && i < 32; i++) { n[k][i] = b[i + 1]; n[k][i + 1] = ':'; n[k][i + 2] = 0; }
        k++;
    }
    UnLockDosList(LDF_DEVICES | LDF_READ);
    for (ULONG i = 0; i < k; i++) { u_copy(u->root, n[i], sizeof u->root); if (has_config(u)) return 0; }
    if (k) return FRF_UPE_CARD;                         /* mounted, but not the one we know: hands off */
    for (ULONG i = 0; i < 2; i++) {
        struct MsgPort *port = CreateMsgPort(); struct IOStdReq *io = port ? (struct IOStdReq *)CreateIORequest(port, sizeof *io) : 0; BYTE bad = 1;
        struct ExpansionBase *ExpansionBase; struct FileSysResource *r; struct FileSysEntry *e; struct DeviceNode *dn; BPTR seg = 0; ULONG par[24];
        if (io && !(bad = OpenDevice((STRPTR)dev[i], 0, (struct IORequest *)io, 0))) CloseDevice((struct IORequest *)io);
        if (io) DeleteIORequest((struct IORequest *)io);
        if (port) DeleteMsgPort(port);
        if (bad) continue;
        r = OpenResource("FileSystem.resource");
        if (r) for (e = (struct FileSysEntry *)r->fsr_FileSysEntries.lh_Head; e->fse_Node.ln_Succ; e = (struct FileSysEntry *)e->fse_Node.ln_Succ)
            if ((e->fse_DosType >> 8) == 0x464154u && e->fse_SegList) { seg = e->fse_SegList; break; }
        if (!seg) seg = LoadSeg("L:fat95");
        ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 37);
        if (!seg || !ExpansionBase) return FRF_UPE_CARD;
        for (ULONG j = 0; j < 24; j++) par[j] = 0;
        par[0] = (ULONG)"FRFBOOT"; par[1] = (ULONG)dev[i];
        par[4] = 16; par[4 + DE_SIZEBLOCK] = 128; par[4 + DE_NUMHEADS] = 1; par[4 + DE_SECSPERBLK] = 1; par[4 + DE_BLKSPERTRACK] = 1;
        par[4 + DE_NUMBUFFERS] = 80; par[4 + DE_BUFMEMTYPE] = 1; par[4 + DE_MAXTRANSFER] = 0x1fe00; par[4 + DE_MASK] = 0x7ffffffeu; par[4 + DE_DOSTYPE] = 0x46415401u;
        dn = MakeDosNode((APTR)par);
        if (dn) {
            dn->dn_SegList = seg; dn->dn_GlobalVec = -1; dn->dn_StackSize = 8192; dn->dn_Priority = 5;
            if (!AddDosNode(-128, ADNF_STARTPROC, dn)) dn = 0;
        }
        CloseLibrary((struct Library *)ExpansionBase);
        if (!dn) return FRF_UPE_CARD;
        u_copy(u->root, "FRFBOOT:", sizeof u->root);
        for (ULONG j = 0; j < 10; j++) { if (has_config(u)) return 0; Delay(25); }
        return FRF_UPE_CARD;
    }
    return FRF_UPE_CARD;
}
/* config.txt: which kernel= line counts for this Pi? The last one in a part that is meant for it. at 0: none */
struct Conf { ULONG at, end; char file[128]; };
static ULONG conf_read(struct Upd *u, struct Conf *c)
{
    const char *me = (const char *)u->w->board, *p = (const char *)u->cfg, *e = p + u->cfg_n; int mine = 1;
    c->at = c->end = 0; c->file[0] = 0;
    while (p < e) {
        const char *l = p, *q; while (p < e && *p != '\n') p++;
        q = p; while (q > l && (q[-1] == '\r' || q[-1] == ' ')) q--;
        if (p < e) p++;
        while (l < q && *l == ' ') l++;
        if (*l == '[') {
            ULONG n = u_len(me);
            mine = u_starts(l, "[all]", 1) || (u_starts(l + 1, me, 1) && (l[1 + n] == ']' || l[1 + n] == '+' || (l[1 + n] == '0' && l[2 + n] == '0')));
            if (l[1 + n] == '+' || l[1 + n] == '0') mine = mine ? 2 : 0;        /* [pi3+], [pi400]: perhaps this one */
            continue;
        }
        if (!mine) continue;
        if (u_starts(l, "os_prefix=", 1) || u_starts(l, "include ", 1)) return FRF_UPE_CONFIG;
        if (!u_starts(l, "kernel=", 1)) continue;
        if (mine == 2) return FRF_UPE_CONFIG;                                   /* two kernels for one kind of Pi: not ours to sort out */
        l += 7; if ((ULONG)(q - l) >= sizeof c->file || l == q) return FRF_UPE_CONFIG;
        for (ULONG i = 0; l + i <= q; i++) c->file[i] = l + i < q ? l[i] : 0;
        c->at = (ULONG)(l - 7 - (const char *)u->cfg) + 1; c->end = (ULONG)(q - (const char *)u->cfg);
    }
    if (!c->at) u_copy(c->file, "kernel8.img", sizeof c->file);
    return 0;
}
static ULONG fnv(const UBYTE *p, ULONG n) { ULONG s = 2166136261u; while (n--) s = (s ^ *p++) * 16777619u; return s; }
/* the blocks a kernel's file keeps the menu's settings in: 9 of them, 512 bytes each, one after another */
static int is_block(const UBYTE *b, ULONG game)         /* the name in two parts: this program is in the kernel too */
{
    return u_starts((const char *)b, "FRF-EMU68AGA-", 0) && u_starts((const char *)b + 13, game ? "GAMES-1 " : "SETTINGS-1 ", 0);
}
static UBYTE *blocks(UBYTE *b, ULONG n)
{
    for (ULONG i = 0; i + 9 * 512 <= n; i += 512) if (b[i] == 'F' && is_block(b + i, 0) && is_block(b + i + 512, 1)) return b + i;
    return 0;
}
static ULONG load(struct Upd *u, const char *file, UBYTE **to, ULONG *n)
{
    struct DosLibrary *DOSBase = u->dos; BPTR f = u_open(u, file, MODE_OLDFILE); LONG l; ULONG r = FRF_UPE_CARD;
    *to = 0; if (!f) return r;
    l = u_size(u, f);
    if (l > 0 && (ULONG)l < UP_IMAGE && (*to = AllocMem(l, MEMF_PUBLIC))) { *n = (ULONG)l; if (Read(f, *to, l) == l) r = 0; else { FreeMem(*to, l); *to = 0; } }
    Close(f); return r;
}
static ULONG store(struct Upd *u, const char *file, const UBYTE *b, ULONG n, LONG mode)  /* and read back */
{
    struct DosLibrary *DOSBase = u->dos; BPTR f = u_open(u, file, mode); ULONG r = FRF_UPE_WRITE, at = 0; UBYTE *t;
    if (!f) return r;
    while (at < n) {
        LONG k = n - at > 65536 ? 65536 : n - at;
        if (Write(f, (APTR)(b + at), k) != k) break;
        at += k; if (n > 1048576u) u->w->percent = at / (n / 100 + 1);
    }
    if (at == n && mode != MODE_NEWFILE && SetFileSize(f, n, OFFSET_BEGINNING) != (LONG)n) at = 0;
    if (!Close(f) || at != n) return r;
    f = u_open(u, file, MODE_OLDFILE); t = AllocMem(65536, MEMF_PUBLIC);
    if (f && t && u_size(u, f) == (LONG)n) {
        for (at = 0; at < n; ) {
            LONG k = Read(f, t, 65536); ULONG i;
            if (k <= 0) break;
            for (i = 0; i < (ULONG)k && t[i] == b[at + i]; i++) ;
            if (i < (ULONG)k) break;
            at += k;
        }
        if (at == n) r = 0;
    }
    if (t) FreeMem(t, 65536);
    if (f) Close(f);
    return r;
}
static ULONG install(struct Upd *u, struct Found *f)
{
    struct DosLibrary *DOSBase = u->dos; volatile struct frf_um_update *w = u->w; struct Conf c; ULONG r, n, old_n = 0, h[8], cut = 0, cn; UBYTE *img = 0, *old = 0, *a, *b, *cfg = 0; struct InfoData *inf; BPTR l;
    /* is this card, and its config.txt, what we think it is? Before anything is fetched */
    if ((r = card(u))) return r;
    if (load(u, "config.txt", &u->cfg, &u->cfg_n)) return FRF_UPE_CONFIG;
    u->cfg_max = u->cfg_n;
    if (u->cfg_n > 32768 || (r = conf_read(u, &c))) { r = FRF_UPE_CONFIG; goto out; }
    if (load(u, c.file, &old, &old_n)) { r = FRF_UPE_KERNEL; goto out; }
    a = blocks(old, old_n);
    if (!a || !u_find((char *)a, (char *)a + 64, (const char *)w->running)) { r = FRF_UPE_KERNEL; goto out; }    /* config.txt names another kernel than this one */
    img = AllocMem(f->size, MEMF_PUBLIC); if (!img) { r = FRF_UPE_MEMORY; goto out; }
    w->state = FRF_UP_LOADING; w->percent = 0;
    u_copy(u->url, f->url, sizeof u->url);
    if ((r = get(u, img, f->size, &n, f->size))) goto out;
    sha256(img, n, h);
    b = blocks(img, n);
    if (n != f->size || !sha_same(h, f->sum) || !b) { r = FRF_UPE_SUM; goto out; }
    w->state = FRF_UP_WRITING; w->percent = 0;
    for (ULONG k = 0; k < 9; k++) {                     /* settings of the same kind go along; the name in front is the new one's */
        UBYTE *x = a + 512 * k, *y = b + 512 * k; ULONG ln = *(ULONG *)(x + 64);
        if (!ln || ln > 440 || fnv(x + 72, ln) != *(ULONG *)(x + 68) || !is_block(y, k) || (k && x[21] != y[21])) continue;
        for (ULONG i = 64; i < 512; i++) y[i] = x[i];
    }
    /* its name: frf-pi3-rc67.img, in the folder of the one before */
    for (ULONG i = 0; c.file[i]; i++) if (c.file[i] == '/') cut = i + 1;
    for (ULONG i = 0; i < cut; i++) u->line[i] = c.file[i];
    u->line[cut] = 0; u_add(u->line, "frf-", 200); u_add(u->line, (const char *)w->board, 200); u_add(u->line, "-rc", 200); u_num(u->line, f->rc, 200);
    { ULONG z = u_len(u->line); u_add(u->line, ".img", 200); if (u_starts(c.file, u->line, 1)) { u->line[z] = 0; u_add(u->line, "b.img", 200); } }
    u_copy((char *)w->file, u->line + cut, sizeof w->file);
    inf = AllocMem(sizeof *inf, MEMF_PUBLIC); l = Lock(u->root, ACCESS_READ); r = FRF_UPE_CARD;
    if (inf && l && Info(l, inf)) r = (ULONG)(inf->id_NumBlocks - inf->id_NumBlocksUsed) > n / (ULONG)inf->id_BytesPerBlock + 2048 ? 0 : FRF_UPE_ROOM;
    if (l) UnLock(l);
    if (inf) FreeMem(inf, sizeof *inf);
    if (r) goto out;
    if ((r = store(u, u->line, img, n, MODE_NEWFILE))) { u_copy(u->name, u->root, sizeof u->name); u_add(u->name, u->line, sizeof u->name); DeleteFile(u->name); goto out; }
    if ((r = store(u, "config.before-update.txt", u->cfg, u->cfg_n, MODE_NEWFILE))) goto out;
    cfg = AllocMem(u->cfg_n + 1024, MEMF_PUBLIC | MEMF_CLEAR); if (!cfg) { r = FRF_UPE_MEMORY; goto out; }
    cn = 0;
#define PUT(s) do { for (const char *s_ = (s); *s_; s_++) cfg[cn++] = (UBYTE)*s_; } while (0)
    if (c.at) {
        for (ULONG i = 0; i + 1 < c.at; i++) cfg[cn++] = u->cfg[i];
        PUT("# Before the update: kernel="); PUT(c.file); PUT("\nkernel="); PUT(u->line);
        for (ULONG i = c.end; i < u->cfg_n; i++) cfg[cn++] = u->cfg[i];
    } else {
        for (ULONG i = 0; i < u->cfg_n; i++) cfg[cn++] = u->cfg[i];
        PUT("\n["); PUT((const char *)w->board); PUT("]\n# Before the update: kernel=kernel8.img\nkernel="); PUT(u->line); PUT("\n[all]\n");
    }
    r = store(u, "config.txt", cfg, cn, MODE_OLDFILE);          /* in place: the file is never missing */
    if (r) store(u, "config.txt", u->cfg, u->cfg_n, MODE_OLDFILE);
    else {                                                      /* fat95 writes its last sectors */
        struct MsgPort *p = DeviceProc(u->root); if (p) DoPkt(p, ACTION_FLUSH, 0, 0, 0, 0, 0);
        Delay(150);
    }
out:
    if (cfg) FreeMem(cfg, u->cfg_n + 1024);
    if (img) FreeMem(img, f->size);
    if (old) FreeMem(old, old_n);
    if (u->cfg) { FreeMem(u->cfg, u->cfg_max); u->cfg = 0; }
    return r;
}
static void __attribute__((used)) updateProc(void)
{
    struct ExpansionBase *ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 36); struct ConfigDev *cfg = ExpansionBase ? FindConfigDev(NULL, FRF_UM_VENDOR, FRF_UM_PRODUCT) : 0;
    struct Upd *u = AllocMem(sizeof *u, MEMF_PUBLIC | MEMF_CLEAR); volatile struct frf_um_update *w; struct Found *f = AllocMem(sizeof *f, MEMF_PUBLIC | MEMF_CLEAR); ULONG r = FRF_UPE_MEMORY, ask;
    if (!cfg || !cfg->cd_BoardAddr) goto out;
    w = (volatile struct frf_um_update *)((UBYTE *)cfg->cd_BoardAddr + FRF_UM_UPDATE_OFFSET); ask = w->ask;
    if (u && f) {
        u->w = w; u->dos = (struct DosLibrary *)OpenLibrary("dos.library", 37);
        r = net_open(u);
        if (!r) r = look(u, f);
        if (!r && w->what == 2) { r = install(u, f); if (!r) w->state = FRF_UP_READY; }
        else if (!r) w->state = f->rc > w->rc ? FRF_UP_NEWER : FRF_UP_LATEST;
        net_close(u);
        if (u->dos) CloseLibrary((struct Library *)u->dos);
    }
    w->error = r; if (r) w->state = FRF_UP_FAILED;
    w->done = ask;
out:
    if (f) FreeMem(f, sizeof *f);
    if (u) FreeMem(u, sizeof *u);
    if (ExpansionBase) CloseLibrary((struct Library *)ExpansionBase);
}
/* from the settings' task, four times a second */
static void update_look(volatile struct frf_um_update *w, ULONG *seen)
{
    struct DosLibrary *DOSBase; ULONG ask; struct TagItem t[12]; ULONG k = 0;
    if (w->magic != FRF_UM_UPDATE_MAGIC || (ask = w->ask) == *seen) return;
    *seen = ask; w->error = w->detail = w->percent = 0; w->state = FRF_UP_LOOKING;
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    if (DOSBase) {
#define TAG(a, b) do { t[k].ti_Tag = (a); t[k++].ti_Data = (ULONG)(b); } while (0)
        TAG(NP_Entry, updateProc); TAG(NP_Name, "EMU68AGA update"); TAG(NP_StackSize, 131072); TAG(NP_Priority, 0);
        TAG(NP_Input, 0); TAG(NP_Output, 0); TAG(NP_CurrentDir, 0); TAG(NP_HomeDir, 0); TAG(NP_CopyVars, FALSE); TAG(NP_WindowPtr, -1); TAG(TAG_DONE, 0);
        if (CreateNewProc(t)) { CloseLibrary((struct Library *)DOSBase); return; }
        CloseLibrary((struct Library *)DOSBase);
    }
    w->error = FRF_UPE_START; w->state = FRF_UP_FAILED; w->done = ask;
}
