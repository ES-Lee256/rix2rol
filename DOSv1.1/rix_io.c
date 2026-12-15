/* rix_io.c -- Utilities, RIX loader, and DOS file/path helpers */
#include "rix2rol.h"

static u8 io_chunk[IO_CHUNK];

u16 read_u16(const u8 HUGE *d, u32 off)
{
    return (u16)d[off] | ((u16)d[off + 1] << 8);
}

void write_u16(u8 HUGE *d, u32 off, u16 v)
{
    d[off]     = (u8)(v & 0xFF);
    d[off + 1] = (u8)((v >> 8) & 0xFF);
}

void write_u32(u8 HUGE *d, u32 off, u32 v)
{
    d[off]     = (u8)(v & 0xFF);
    d[off + 1] = (u8)((v >> 8) & 0xFF);
    d[off + 2] = (u8)((v >> 16) & 0xFF);
    d[off + 3] = (u8)((v >> 24) & 0xFF);
}

void write_f32(u8 HUGE *d, u32 off, float v)
{
    const u8 *p = (const u8 *)&v;
    d[off] = p[0]; d[off + 1] = p[1]; d[off + 2] = p[2]; d[off + 3] = p[3];
}

int my_stricmp(const char *a, const char *b)
{
    int ca, cb;
    while (*a && *b) {
        ca = tolower((unsigned char)*a);
        cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

void trim_str(char *s)
{
    size_t len = strlen(s), start = 0;
    while (start < len && isspace((unsigned char)s[start])) start++;
    while (len > start && isspace((unsigned char)s[len - 1])) len--;
    if (start > 0) memmove(s, s + start, len - start);
    s[len - start] = '\0';
}

static void str_tolower(char *s)
{
    while (*s) { *s = (char)tolower((unsigned char)*s); s++; }
}

long round_nearest(double x)
{
    double f = floor(x), diff = x - f;
    if (diff > 0.5) return (long)(f + 1.0);
    if (diff < 0.5) return (long)f;
    return (((long)f) & 1L) ? (long)(f + 1.0) : (long)f;
}

u32 gcd_u32(u32 a, u32 b)
{
    u32 t;
    while (b != 0) { t = a % b; a = b; b = t; }
    return a;
}

double data_to_pitch(u8 b)
{
    return pow(2.0, (((double)b - 128.0) / 128.0) / 12.0);
}

void HUGE *xmalloc(u32 sz)
{
    void HUGE *p = FAR_ALLOC(sz ? sz : 1UL);
    if (!p) { fprintf(stderr, "Error: out of memory (%lu bytes)\n", (unsigned long)sz); exit(2); }
    return p;
}

void HUGE *xrealloc(void HUGE *ptr, u32 sz)
{
    void HUGE *p = ptr ? FAR_REALLOC(ptr, sz ? sz : 1UL) : FAR_ALLOC(sz ? sz : 1UL);
    if (!p) { fprintf(stderr, "Error: out of memory (%lu bytes)\n", (unsigned long)sz); exit(2); }
    return p;
}

void huge_zero(u8 HUGE *dst, u32 sz)
{
    u32 i;
    for (i = 0; i < sz; i++) dst[i] = 0;
}

void huge_copy_near(u8 HUGE *dst, u32 off, const void *src, size_t len)
{
    const u8 *s = (const u8 *)src;
    size_t i;
    for (i = 0; i < len; i++) dst[off + i] = s[i];
}

void inst_bank_name(const RixInst HUGE *inst, u16 fallback, char *out, size_t out_sz)
{
    if (inst && inst->name[0] != '\0') {
        size_t i;
        for (i = 0; i < out_sz - 1 && inst->name[i] != '\0'; i++) out[i] = inst->name[i];
        out[i] = '\0';
        trim_str(out); str_tolower(out);
        if (out[0] != '\0') return;
    }
    sprintf(out, "ins%u", (unsigned)fallback);
}

void inst_to_ins_blob(const u8 HUGE *data, const RixInst HUGE *inst, u8 *blob80)
{
    u16 i;
    memset(blob80, 0, 80);
    for (i = 0; i < 62; i++) blob80[2 + i] = data[inst->pos + i];
}

int rix_load(RixFile *rix, const char *path)
{
    FILE *fp;
    long flen;
    u32 pos, i, t, rem, cap_ops;

    memset(rix, 0, sizeof(*rix));
    fp = fopen(path, "rb");
    if (!fp) { fprintf(stderr, "Read error: cannot open '%s'\n", path); return 0; }
    fseek(fp, 0, SEEK_END); flen = ftell(fp); fseek(fp, 0, SEEK_SET);
    if (flen < 0x14L) { fprintf(stderr, "Read error: not a RIX file\n"); fclose(fp); return 0; }
    rix->size = (u32)flen;
    rix->data = (u8 HUGE *)xmalloc(rix->size);

    pos = 0; rem = rix->size;
    while (rem > 0) {
        size_t want = (rem > IO_CHUNK) ? IO_CHUNK : (size_t)rem;
        size_t got = fread(io_chunk, 1, want, fp);
        if (got != want) {
            fprintf(stderr, "Read error: short read\n"); fclose(fp);
            FAR_FREE(rix->data); rix->data = NULL; return 0;
        }
        huge_copy_near(rix->data, pos, io_chunk, got);
        pos += (u32)got; rem -= (u32)got;
    }
    fclose(fp);

    if (read_u16(rix->data, 0) != 0x55AA) {
        fprintf(stderr, "Read error: missing 55 AA magic\n");
        FAR_FREE(rix->data); rix->data = NULL; return 0;
    }
    rix->rhythm = rix->data[2];
    rix->ins_block = read_u16(rix->data, 0x08);
    rix->mus_block = read_u16(rix->data, 0x0C);
    if ((u32)rix->mus_block >= rix->size) {
        fprintf(stderr, "Read error: invalid mus_block\n");
        FAR_FREE(rix->data); rix->data = NULL; return 0;
    }

    {
        u16 max_insts = (rix->mus_block > rix->ins_block) ?
            (u16)((rix->mus_block - rix->ins_block) / 64 + 1) : 1;
        rix->insts = (RixInst HUGE *)xmalloc((u32)max_insts * (u32)sizeof(RixInst));
        pos = rix->ins_block;
        while (pos + 62 <= rix->mus_block && pos + 62 <= rix->size) {
            RixInst HUGE *ins = &rix->insts[rix->n_insts];
            char nm[8]; u16 k;
            ins->index = rix->n_insts; ins->pos = pos;
            for (k = 0; k < 6; k++) nm[k] = (char)rix->data[pos + 56 + k];
            nm[6] = '\0'; trim_str(nm); strcpy(ins->name, nm);
            rix->n_insts++; pos += 64;
        }
    }

    cap_ops = (rix->size - rix->mus_block) / 2 + 16;
    rix->ops = (RixOp HUGE *)xmalloc(cap_ops * (u32)sizeof(RixOp));
    i = (u32)rix->mus_block + 1; t = 0;
    while (i < rix->size - 1 && rix->data[i] != 0x80) {
        u8 low = rix->data[i - 1], ctrl = rix->data[i];
        u8 kind = (u8)(ctrl & 0xF0), ch = (u8)(ctrl & 0x0F);
        RixOp op;
        op.ch = ch;
        if      (kind == 0x90) { op.kind = OP_INS;   op.val = low; }
        else if (kind == 0xA0) { op.kind = OP_PITCH; op.val = low; }
        else if (kind == 0xB0) { op.kind = OP_VOL;   op.val = low; }
        else if (kind == 0xC0) { op.kind = OP_NOTE;  op.val = low; }
        else {
            op.kind = OP_DELAY;
            op.val = (u16)(((u16)ctrl << 8) + low);
            t += op.val; rix->total_ms += op.val;
        }
        op.t_ms = t;
        if (rix->n_ops >= cap_ops) {
            cap_ops *= 2;
            rix->ops = (RixOp HUGE *)xrealloc(rix->ops, cap_ops * (u32)sizeof(RixOp));
        }
        rix->ops[rix->n_ops++] = op;
        i += 2;
    }
    return 1;
}

void rix_free(RixFile *rix)
{
    if (rix->data) FAR_FREE(rix->data);
    if (rix->insts) FAR_FREE(rix->insts);
    if (rix->ops) FAR_FREE(rix->ops);
    memset(rix, 0, sizeof(*rix));
}

void split_path(const char *path, char *dir, char *stem)
{
    const char *p = path, *last_sep = NULL, *dot; size_t dlen, slen;
    while (*p) { if (*p == '/' || *p == '\\' || *p == ':') last_sep = p; p++; }
    if (last_sep) {
        dlen = (size_t)(last_sep - path + 1); if (dlen > 127) dlen = 127;
        memcpy(dir, path, dlen); dir[dlen] = '\0'; p = last_sep + 1;
    } else { dir[0] = '\0'; p = path; }
    dot = strrchr(p, '.');
    slen = dot ? (size_t)(dot - p) : strlen(p); if (slen > 63) slen = 63;
    memcpy(stem, p, slen); stem[slen] = '\0';
}

void join_path(char *out, const char *dir, const char *file)
{
    size_t dlen = strlen(dir);
    if (dlen == 0 || strcmp(dir, ".") == 0) strcpy(out, file);
    else {
        char last = dir[dlen - 1];
        if (last == '/' || last == '\\' || last == ':') sprintf(out, "%s%s", dir, file);
        else sprintf(out, "%s%c%s", dir, PATH_SEP, file);
    }
}

int ensure_dir(const char *dir)
{
    size_t len = strlen(dir);
    if (len == 0 || strcmp(dir, ".") == 0) return 1;
    if (len == 3 && dir[1] == ':' && (dir[2] == '\\' || dir[2] == '/')) return 1;
    return (make_dir(dir) == 0 || errno == EEXIST) ? 1 : 0;
}

int write_bin_file(const char *path, const u8 HUGE *data, u32 len)
{
    FILE *fp = fopen(path, "wb"); u32 pos = 0, rem = len;
    if (!fp) return 0;
    while (rem > 0) {
        size_t want = (rem > IO_CHUNK) ? IO_CHUNK : (size_t)rem, k;
        for (k = 0; k < want; k++) io_chunk[k] = data[pos + k];
        if (fwrite(io_chunk, 1, want, fp) != want) { fclose(fp); return 0; }
        pos += (u32)want; rem -= (u32)want;
    }
    fclose(fp); return 1;
}

/* end of file */