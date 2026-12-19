/* launcher_gbanana_inflate_test.inc - Testzugriffe Inflater/CRC32 (lgb_t_*).
 * W939 V9: mechanisch aus launcher_gbanana.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gbanana.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* Test-Haken (nur Test-/Entwickler-Launcher): Inflater direkt auf eine Datei, CRC32 */
typedef struct {
    unsigned char *buf;
    size_t n, cap;
} lgb_tbuf_t;

static int lgb_t_out(void *ctx, const unsigned char *p, size_t n)
{
    lgb_tbuf_t *b = (lgb_tbuf_t *)ctx;
    if (b->buf && b->n + n <= b->cap) {
        memcpy(b->buf + b->n, p, n);
    }
    b->n += n;
    return 1;
}

int lgb_t_inflate(const char *path_u8, long long csize, long long usize, unsigned *crc, long long *outn,
                  unsigned char *out, size_t cap)
{
    FILE *f = NULL;
    lgb_tbuf_t b;
    int rc;
    if (u8_fopen_s(&f, path_u8, "rb") != 0 || !f) {
        return LGB_E_IO;
    }
    b.buf = out;
    b.n = 0;
    b.cap = cap;
    rc = inf_stream(f, csize, usize, lgb_t_out, &b, NULL, crc, outn);
    fclose(f);
    return rc;
}

unsigned lgb_t_crc(const void *p, size_t n)
{
    return crc_add(0, p, n);
}
