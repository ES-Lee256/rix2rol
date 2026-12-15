/* rix_conv.c -- Timing, voice conversion, ROL & BNK builders, validator */
#include "rix2rol.h"

void fit_bpm(double tick_ms, double *out_mspt, double *out_bpm, u16 *out_tb)
{
    double base = 60000.0 / tick_ms, best_b = base / 4.0;
    int tb, best_tb = 4, has_best = 0, bs0 = 99, bs1 = 99, bs2 = 9999;

    for (tb = 1; tb <= 1024; tb++) {
        double b = base / (double)tb;
        int s0, s1, s2;
        if (b < 20.0 || b > 400.0) continue;
        s0 = (fabs(b - floor(b + 0.5)) < 1e-9) ? 0 : 1;
        s1 = (b >= 70.0 && b <= 180.0) ? 0 : 1;
        s2 = abs(tb - 4);
        if (!has_best || s0 < bs0 || (s0 == bs0 && s1 < bs1) ||
            (s0 == bs0 && s1 == bs1 && s2 < bs2)) {
            has_best = 1; bs0 = s0; bs1 = s1; bs2 = s2; best_tb = tb; best_b = b;
        }
    }
    *out_tb = (u16)best_tb;
    *out_bpm = best_b;
    *out_mspt = 60000.0 / (best_b * (double)best_tb);
}

void choose_timing(const u32 HUGE *times, u32 n_times, u32 total_ms,
                   double user_bpm, int user_tb, long max_ticks,
                   double *out_mspt, double *out_bpm, u16 *out_tb, int *out_exact)
{
    u32 g = 0, i;
    double tick_ms;
    int exact = 1;
    if (user_bpm > 0.0 && user_tb > 0) {
        *out_mspt = 60000.0 / (user_bpm * (double)user_tb);
        *out_bpm = user_bpm; *out_tb = (u16)user_tb; *out_exact = 0; return;
    }
    for (i = 0; i < n_times; i++) g = gcd_u32(g, times[i]);
    tick_ms = (g > 0) ? (double)g : 1.0;
    if ((double)total_ms / tick_ms > (double)max_ticks || tick_ms < 1.0) {
        tick_ms = ceil((double)total_ms / (double)max_ticks);
        if (tick_ms < 1.0) tick_ms = 1.0;
        exact = 0;
    }
    fit_bpm(tick_ms, out_mspt, out_bpm, out_tb);
    *out_exact = exact;
}

static void voice_init(Voice *v, u16 idx)
{
    memset(v, 0, sizeof(*v)); v->idx = idx;
    sprintf(v->name, "Voix %2u", (unsigned)idx);
    sprintf(v->timbre_name, "Timbre %2u", (unsigned)idx);
    sprintf(v->volume_name, "Volume %2u", (unsigned)idx);
    sprintf(v->pitch_name, "Pitch %2u", (unsigned)idx);
}

void voice_free(Voice *v)
{
    if (v->notes) FAR_FREE(v->notes);
    if (v->timbre) FAR_FREE(v->timbre);
    if (v->volume) FAR_FREE(v->volume);
    if (v->pitch) FAR_FREE(v->pitch);
    memset(v, 0, sizeof(*v));
}

static void voice_add_note(Voice *v, u16 note, u16 dur)
{
    if (v->n_notes >= v->cap_notes) {
        v->cap_notes = v->cap_notes ? (u16)(v->cap_notes * 2) : 32;
        v->notes = (NoteSeg HUGE *)xrealloc(v->notes, (u32)v->cap_notes * (u32)sizeof(NoteSeg));
    }
    v->notes[v->n_notes].note = note; v->notes[v->n_notes].dur = dur; v->n_notes++;
}

static void voice_add_timbre(Voice *v, u16 at, const char *name, u16 idx)
{
    u16 k;
    if (v->n_timbre >= v->cap_timbre) {
        v->cap_timbre = v->cap_timbre ? (u16)(v->cap_timbre * 2) : 8;
        v->timbre = (TimbreEv HUGE *)xrealloc(v->timbre, (u32)v->cap_timbre * (u32)sizeof(TimbreEv));
    }
    v->timbre[v->n_timbre].at = at;
    for (k = 0; k < 15 && name[k] != '\0'; k++) v->timbre[v->n_timbre].name[k] = name[k];
    v->timbre[v->n_timbre].name[k] = '\0';
    v->timbre[v->n_timbre].index = idx;
    v->n_timbre++;
}

static void voice_add_float(FloatEv HUGE **arr, u16 *n, u16 *cap, u16 at, float val)
{
    if (*n >= *cap) {
        *cap = *cap ? (u16)(*cap * 2) : 16;
        *arr = (FloatEv HUGE *)xrealloc(*arr, (u32)(*cap) * (u32)sizeof(FloatEv));
    }
    (*arr)[*n].at = at; (*arr)[*n].val = val; (*n)++;
}

static void sort_u32(u32 HUGE *arr, u32 n)
{
    u32 i;
    if (n < 2) return;
    for (i = n / 2; i > 0; i--) {
        u32 p = i - 1, v = arr[p], c;
        while ((c = p * 2 + 1) < n) {
            if (c + 1 < n && arr[c + 1] > arr[c]) c++;
            if (arr[c] <= v) break;
            arr[p] = arr[c]; p = c;
        }
        arr[p] = v;
    }
    for (i = n - 1; i > 0; i--) {
        u32 v = arr[i], p = 0, c; arr[i] = arr[0];
        while ((c = p * 2 + 1) < i) {
            if (c + 1 < i && arr[c + 1] > arr[c]) c++;
            if (arr[c] <= v) break;
            arr[p] = arr[c]; p = c;
        }
        arr[p] = v;
    }
}

static void sort_floatev(FloatEv HUGE *arr, u16 n)
{
    u16 i;
    if (n < 2) return;
    for (i = n / 2; i > 0; i--) {
        u16 p = (u16)(i - 1), c; FloatEv v = arr[p];
        while ((c = (u16)(p * 2 + 1)) < n) {
            if (c + 1 < n && arr[c + 1].at > arr[c].at) c++;
            if (arr[c].at <= v.at) break;
            arr[p] = arr[c]; p = c;
        }
        arr[p] = v;
    }
    for (i = (u16)(n - 1); i > 0; i--) {
        FloatEv v = arr[i]; u16 p = 0, c; arr[i] = arr[0];
        while ((c = (u16)(p * 2 + 1)) < i) {
            if (c + 1 < i && arr[c + 1].at > arr[c].at) c++;
            if (arr[c].at <= v.at) break;
            arr[p] = arr[c]; p = c;
        }
        arr[p] = v;
    }
}

void convert_rix(const RixFile *rix, RolConv *conv,
                 double user_bpm, int user_tb, u16 beat_measure, u16 sx, u16 sy)
{
    u32 HUGE *times; u32 n_times = 0, i, song, mx = 0;
    double mspt; u16 c;

    memset(conv, 0, sizeof(*conv));
    for (c = 0; c < NUM_VOICES; c++) voice_init(&conv->voices[c], c);

    times = (u32 HUGE *)xmalloc((rix->n_ops + 2UL) * (u32)sizeof(u32));
    for (i = 0; i < rix->n_ops; i++) {
        if (rix->ops[i].kind != OP_DELAY) times[n_times++] = rix->ops[i].t_ms;
    }
    times[n_times++] = rix->total_ms;
    sort_u32(times, n_times);
    choose_timing(times, n_times, rix->total_ms, user_bpm, user_tb, MAX_U16_TICKS,
                  &mspt, &conv->bpm, &conv->tick_beat, &conv->exact);
    FAR_FREE(times);

    conv->tick_ms = mspt; conv->beat_measure = beat_measure;
    conv->total_ms = rix->total_ms; conv->scale_x = sx; conv->scale_y = sy;
    conv->is_melodic = (u8)(1 - rix->rhythm);

    for (c = 0; c < NUM_VOICES; c++) {
        Voice *v = &conv->voices[c];
        u32 n_cn = 0, cap_cn = 0, t_end = 0;
        u32 HUGE *nt = NULL; u16 HUGE *nv = NULL;

        for (i = 0; i < rix->n_ops; i++) {
            RixOp op = rix->ops[i];
            if (op.kind == OP_DELAY || op.ch != c) continue;
            if (op.kind == OP_NOTE) {
                if (n_cn >= cap_cn) {
                    cap_cn = cap_cn ? cap_cn * 2 : 32;
                    nt = (u32 HUGE *)xrealloc(nt, cap_cn * (u32)sizeof(u32));
                    nv = (u16 HUGE *)xrealloc(nv, cap_cn * (u32)sizeof(u16));
                }
                nt[n_cn] = op.t_ms; nv[n_cn] = op.val; n_cn++;
            } else if (op.kind == OP_INS) {
                char nm[16];
                const RixInst HUGE *inst = (op.val < rix->n_insts) ? &rix->insts[op.val] : NULL;
                inst_bank_name(inst, op.val, nm, sizeof(nm));
                voice_add_timbre(v, (u16)round_nearest((double)op.t_ms / mspt), nm, op.val);
            } else if (op.kind == OP_VOL) {
                voice_add_float(&v->volume, &v->n_volume, &v->cap_volume,
                                (u16)round_nearest((double)op.t_ms / mspt), (float)((double)op.val / 128.0));
            } else if (op.kind == OP_PITCH) {
                voice_add_float(&v->pitch, &v->n_pitch, &v->cap_pitch,
                                (u16)round_nearest((double)op.t_ms / mspt), (float)data_to_pitch((u8)op.val));
            }
        }
        if (n_cn > 0) {
            t_end = (nv[n_cn - 1] == 0) ? nt[n_cn - 1] : rix->total_ms;
            for (i = 0; i < n_cn; i++) {
                u32 t_next = (i + 1 < n_cn) ? nt[i + 1] : t_end;
                long d = round_nearest((double)t_next / mspt) - round_nearest((double)nt[i] / mspt);
                if (d <= 0) { if (i == n_cn - 1) break; d = 1; }
                voice_add_note(v, nv[i], (u16)d);
                v->nticks = (u16)(v->nticks + (u16)d);
            }
        }
        if (nt) FAR_FREE(nt);
        if (nv) FAR_FREE(nv);
    }

    song = (u32)round_nearest((double)rix->total_ms / mspt);
    for (c = 0; c < NUM_VOICES; c++) if (conv->voices[c].nticks > mx) mx = conv->voices[c].nticks;
    if (mx > 0 && mx < song) {
        for (c = 0; c < NUM_VOICES; c++) {
            if (conv->voices[c].nticks == mx) {
                voice_add_note(&conv->voices[c], 0, (u16)(song - mx));
                conv->voices[c].nticks = (u16)song; break;
            }
        }
    }
}

u32 HUGE *collect_times(const Voice *voices, double mspt, u32 *out_n)
{
    u32 cap = 64, n = 0;
    u32 HUGE *times = (u32 HUGE *)xmalloc(cap * (u32)sizeof(u32));
    u16 c, i;
    times[n++] = 0;
    for (c = 0; c < NUM_VOICES; c++) {
        const Voice *v = &voices[c];
        double t = 0.0;
        u32 need = (u32)v->n_notes + 1 + v->n_timbre + v->n_volume + v->n_pitch + 2;
        if (n + need > cap) {
            while (n + need > cap) cap *= 2;
            times = (u32 HUGE *)xrealloc(times, cap * (u32)sizeof(u32));
        }
        for (i = 0; i < v->n_notes; i++) { times[n++] = (u32)round_nearest(t); t += (double)v->notes[i].dur * mspt; }
        times[n++] = (u32)round_nearest(t);
        for (i = 0; i < v->n_timbre; i++) times[n++] = (u32)round_nearest((double)v->timbre[i].at * mspt);
        for (i = 0; i < v->n_volume; i++) times[n++] = (u32)round_nearest((double)v->volume[i].at * mspt);
        for (i = 0; i < v->n_pitch;  i++) times[n++] = (u32)round_nearest((double)v->pitch[i].at  * mspt);
    }
    sort_u32(times, n); *out_n = n;
    return times;
}

static void dedup_float_evs(FloatEv HUGE **arr, u16 *n, u16 *cap,
                            double src_mspt, double dst_mspt, u16 max_n)
{
    u16 i, out_n = 0;
    FloatEv HUGE *tmp;
    if (*n == 0) return;
    tmp = (FloatEv HUGE *)xmalloc((u32)(*n) * (u32)sizeof(FloatEv));
    for (i = 0; i < *n; i++) {
        long a = max_n ? round_nearest(((double)(*arr)[i].at * src_mspt) / dst_mspt) : 0;
        if (a < 0) a = 0;
        if (a > (long)max_n) a = (long)max_n;
        tmp[i].at = (u16)a; tmp[i].val = (*arr)[i].val;
    }
    for (i = 0; i < *n; i++) {
        u16 j; int found = -1;
        for (j = 0; j < out_n; j++) if (tmp[j].at == tmp[i].at) { found = (int)j; break; }
        if (found >= 0) tmp[found].val = tmp[i].val;
        else tmp[out_n++] = tmp[i];
    }
    sort_floatev(tmp, out_n);
    FAR_FREE(*arr); *arr = tmp; *n = out_n; *cap = out_n;
}

void rescale_voice(Voice *v, double src_mspt, double dst_mspt)
{
    Voice out; double t_ms = 0.0; u16 i, n;
    voice_init(&out, v->idx);
    strcpy(out.name, v->name); strcpy(out.timbre_name, v->timbre_name);
    strcpy(out.volume_name, v->volume_name); strcpy(out.pitch_name, v->pitch_name);

    for (i = 0; i < v->n_notes; i++) {
        long t0 = round_nearest(t_ms / dst_mspt);
        long t1 = round_nearest((t_ms + (double)v->notes[i].dur * src_mspt) / dst_mspt);
        long d  = t1 - t0;
        if (d <= 0) {
            if (out.n_notes > 0 && out.notes[out.n_notes - 1].note == v->notes[i].note) {
                t_ms += (double)v->notes[i].dur * src_mspt; continue;
            }
            d = 1;
        }
        voice_add_note(&out, v->notes[i].note, (u16)d);
        out.nticks = (u16)(out.nticks + (u16)d);
        t_ms += (double)v->notes[i].dur * src_mspt;
    }
    n = out.nticks;

    for (i = 0; i < v->n_timbre; i++) {
        long at = n ? round_nearest(((double)v->timbre[i].at * src_mspt) / dst_mspt) : 0;
        u16 j, k; int seen = 0; char nm[16];
        if (at < 0) at = 0;
        if (at > (long)n) at = (long)n;
        for (j = 0; j < out.n_timbre; j++) if (out.timbre[j].at == (u16)at) { seen = 1; break; }
        if (!seen) {
            for (k = 0; k < 15 && v->timbre[i].name[k] != '\0'; k++) nm[k] = v->timbre[i].name[k];
            nm[k] = '\0'; voice_add_timbre(&out, (u16)at, nm, v->timbre[i].index);
        }
    }
    if (v->n_volume > 0) {
        out.volume = (FloatEv HUGE *)xmalloc((u32)v->n_volume * (u32)sizeof(FloatEv));
        for (i = 0; i < v->n_volume; i++) out.volume[i] = v->volume[i];
        out.n_volume = out.cap_volume = v->n_volume;
        dedup_float_evs(&out.volume, &out.n_volume, &out.cap_volume, src_mspt, dst_mspt, n);
    }
    if (v->n_pitch > 0) {
        out.pitch = (FloatEv HUGE *)xmalloc((u32)v->n_pitch * (u32)sizeof(FloatEv));
        for (i = 0; i < v->n_pitch; i++) out.pitch[i] = v->pitch[i];
        out.n_pitch = out.cap_pitch = v->n_pitch;
        dedup_float_evs(&out.pitch, &out.n_pitch, &out.cap_pitch, src_mspt, dst_mspt, n);
    }
    voice_free(v); *v = out;
}

int fit_event_bounds(Voice *voices)
{
    u16 song = 0, c, i; int fixed = 0;
    for (c = 0; c < NUM_VOICES; c++) if (voices[c].nticks > song) song = voices[c].nticks;
    for (c = 0; c < NUM_VOICES; c++) {
        Voice *v = &voices[c]; u16 last = 0;
        for (i = 0; i < v->n_timbre; i++) if (v->timbre[i].at > last) last = v->timbre[i].at;
        for (i = 0; i < v->n_volume; i++) if (v->volume[i].at > last) last = v->volume[i].at;
        for (i = 0; i < v->n_pitch;  i++) if (v->pitch[i].at  > last) last = v->pitch[i].at;
        if (last > v->nticks) {
            u16 target = (last > song) ? last : song;
            voice_add_note(v, 0, (u16)(target - v->nticks));
            v->nticks = target; fixed++;
        }
    }
    return fixed;
}

static void write_name15(u8 HUGE *dst, u32 *off, const char *text)
{
    size_t len = strlen(text);
    if (len > 14) len = 14;
    huge_zero(dst + *off, 15);
    huge_copy_near(dst, *off, text, len);
    *off += 15;
}

u8 HUGE *build_rol(const RolConv *conv, u32 *out_size)
{
    u32 sz = ROL_HEADER_SIZE + 27, o = 0;
    u16 c, i; u8 HUGE *buf;

    for (c = 0; c < NUM_VOICES; c++) {
        const Voice *v = &conv->voices[c];
        sz += 68 + (u32)v->n_notes * 4 + (u32)v->n_timbre * 14
                 + (u32)v->n_volume * 6 + (u32)v->n_pitch * 6;
    }
    buf = (u8 HUGE *)xmalloc(sz);
    huge_zero(buf, sz);

    write_u16(buf, 0x00, 0); write_u16(buf, 0x02, 4);
    huge_copy_near(buf, 0x04, "\\roll\\default", 13);
    write_u16(buf, 0x2C, conv->tick_beat); write_u16(buf, 0x2E, conv->beat_measure);
    write_u16(buf, 0x30, conv->scale_y);   write_u16(buf, 0x32, conv->scale_x);
    buf[0x35] = (u8)(conv->is_melodic & 1);
    for (c = 0; c < NUM_VOICES; c++) {
        write_u16(buf, 0x36 + 2 * c, conv->voices[c].nticks);
        write_u16(buf, 0x4C + 2 * c, conv->voices[c].n_timbre);
        write_u16(buf, 0x62 + 2 * c, conv->voices[c].n_volume);
        write_u16(buf, 0x78 + 2 * c, conv->voices[c].n_pitch);
    }
    write_u16(buf, 0x8E, 1);
    o = ROL_HEADER_SIZE;

    write_name15(buf, &o, "Tempo");
    write_f32(buf, o, (float)conv->bpm); o += 4;
    write_u16(buf, o, 1); o += 2;
    write_u16(buf, o, 0); o += 2;
    write_f32(buf, o, 1.0f); o += 4;

    for (c = 0; c < NUM_VOICES; c++) {
        const Voice *v = &conv->voices[c];
        write_name15(buf, &o, v->name); write_u16(buf, o, v->nticks); o += 2;
        for (i = 0; i < v->n_notes; i++) {
            write_u16(buf, o, v->notes[i].note); write_u16(buf, o + 2, v->notes[i].dur); o += 4;
        }
        write_name15(buf, &o, v->timbre_name); write_u16(buf, o, v->n_timbre); o += 2;
        for (i = 0; i < v->n_timbre; i++) {
            u16 k; write_u16(buf, o, v->timbre[i].at);
            for (k = 0; k < 8 && v->timbre[i].name[k] != '\0'; k++) buf[o + 2 + k] = (u8)v->timbre[i].name[k];
            write_u16(buf, o + 12, v->timbre[i].index); o += 14;
        }
        write_name15(buf, &o, v->volume_name); write_u16(buf, o, v->n_volume); o += 2;
        for (i = 0; i < v->n_volume; i++) {
            write_u16(buf, o, v->volume[i].at); write_f32(buf, o + 2, v->volume[i].val); o += 6;
        }
        write_name15(buf, &o, v->pitch_name); write_u16(buf, o, v->n_pitch); o += 2;
        for (i = 0; i < v->n_pitch; i++) {
            write_u16(buf, o, v->pitch[i].at); write_f32(buf, o + 2, v->pitch[i].val); o += 6;
        }
    }
    *out_size = o;
    return buf;
}

static void report_err(int *n_errs, const char *msg, FILE *logfp)
{
    if (*n_errs == 0) {
        printf("\nValidate  : FAIL\n");
        if (logfp) fprintf(logfp, "\nValidate  : FAIL\n");
    }
    if (*n_errs < 6) {
        printf("   x %s\n", msg);
        if (logfp) fprintf(logfp, "   x %s\n", msg);
    }
    (*n_errs)++;
}

static int check_ev_track(const u8 HUGE *data, u32 len, u32 *o, u16 c,
                          u16 hdr_off, u16 rec_sz, u16 nticks,
                          const char *kind, int *n_errs, FILE *logfp)
{
    u16 n, i, prev_t = 0; char msg[80];
    if (*o + 17 > len) {
        sprintf(msg, "ch%u truncated %s", (unsigned)c, kind); report_err(n_errs, msg, logfp); return 0;
    }
    *o += 15; n = read_u16(data, *o); *o += 2;
    if (n != read_u16(data, hdr_off + 2 * c)) {
        sprintf(msg, "ch%u %s count mismatch", (unsigned)c, kind); report_err(n_errs, msg, logfp);
    }
    for (i = 0; i < n; i++) {
        u16 at;
        if (*o + rec_sz > len) break;
        at = read_u16(data, *o);
        if (i > 0 && at < prev_t) {
            sprintf(msg, "ch%u %s not sorted", (unsigned)c, kind); report_err(n_errs, msg, logfp);
        }
        if (nticks == 0 && at != 0) {
            sprintf(msg, "ch%u nticks=0 with %s at=%u", (unsigned)c, kind, (unsigned)at); report_err(n_errs, msg, logfp);
        } else if (at > nticks) {
            sprintf(msg, "ch%u %s at=%u > nticks=%u", (unsigned)c, kind, (unsigned)at, (unsigned)nticks); report_err(n_errs, msg, logfp);
        }
        prev_t = at; *o += rec_sz;
    }
    return 1;
}

int validate_rol(const u8 HUGE *data, u32 len, long max_ticks, FILE *logfp)
{
    u32 o = ROL_HEADER_SIZE; u16 n_tempo, c, top_ticks = 0; int n_errs = 0; char msg[80];

    if (len < ROL_HEADER_SIZE) { report_err(&n_errs, "File too short", logfp); return 0; }
    if (read_u16(data, 0x2C) == 0 || read_u16(data, 0x2E) == 0) report_err(&n_errs, "tickBeat/beatMeasure == 0", logfp);
    if (o + 21 > len) { report_err(&n_errs, "Truncated tempo", logfp); return 0; }
    n_tempo = read_u16(data, o + 19); o += 21 + 6UL * n_tempo;
    if (o > len || n_tempo != read_u16(data, 0x8E)) report_err(&n_errs, "cTempo mismatch", logfp);

    for (c = 0; c < NUM_VOICES; c++) {
        u16 nticks; u32 tot = 0;
        if (o + 17 > len) { sprintf(msg, "Truncated voice %u", (unsigned)c); report_err(&n_errs, msg, logfp); break; }
        o += 15; nticks = read_u16(data, o); o += 2;
        if (nticks != read_u16(data, 0x36 + 2 * c)) { sprintf(msg, "ch%u cTicks mismatch", (unsigned)c); report_err(&n_errs, msg, logfp); }
        if (nticks > top_ticks) top_ticks = nticks;
        while (tot < nticks) {
            if (o + 4 > len) { sprintf(msg, "ch%u truncated notes", (unsigned)c); report_err(&n_errs, msg, logfp); break; }
            tot += read_u16(data, o + 2); o += 4;
        }
        if (tot != nticks) { sprintf(msg, "ch%u sum != nticks", (unsigned)c); report_err(&n_errs, msg, logfp); }
        if (!check_ev_track(data, len, &o, c, 0x4C, 14, nticks, "timbre", &n_errs, logfp)) break;
        if (!check_ev_track(data, len, &o, c, 0x62,  6, nticks, "volume", &n_errs, logfp)) break;
        if (!check_ev_track(data, len, &o, c, 0x78,  6, nticks, "pitch",  &n_errs, logfp)) break;
    }
    if (o != len) { sprintf(msg, "Unclosed parse %lu/%lu", (unsigned long)o, (unsigned long)len); report_err(&n_errs, msg, logfp); }
    if (n_errs == 0) {
        printf("\nValidate  : PASS\n");
        if (logfp) fprintf(logfp, "\nValidate  : PASS\n");
    }
    if ((long)top_ticks > max_ticks) {
        printf("   ! Longest voice %u ticks exceeds limit %ld\n", (unsigned)top_ticks, max_ticks);
        if (logfp) fprintf(logfp, "   ! Longest voice %u ticks exceeds limit %ld\n", (unsigned)top_ticks, max_ticks);
    }
    return (n_errs == 0);
}

/* ---- BNK builder (from INS0BNK.py) ---- */

static void pack_rix_bnk_patch(const u8 HUGE *data, u32 pos, u8 *patch28)
{
    static const u8 masks[13] = {
        0x03, 0x0F, 0x07, 0x0F, 0x0F, 0x01, 0x0F, 0x0F, 0x3F, 0x01, 0x01, 0x01, 0x01
    };
    u16 k;
    for (k = 0; k < 13; k++) {
        patch28[k]      = (u8)(data[pos + 2 * k]        & masks[k]);
        patch28[13 + k] = (u8)(data[pos + 2 * (13 + k)] & masks[k]);
    }
    patch28[13 + 2] = patch28[2]; /* op2 reuses op1 feedback */
    patch28[26] = (u8)(data[pos + 52] & 0x03);
    patch28[27] = (u8)(data[pos + 54] & 0x03);
}

typedef struct {
    u16 index;
    char name[9];
} BnkNameRec;

u8 HUGE *build_bnk(const RixFile *rix, u32 *out_size, char *err_msg)
{
    u16 count = rix->n_insts, i, j;
    u32 off_name, off_data, sz;
    BnkNameRec HUGE *names;
    u8 HUGE *buf;

    if (count == 0) {
        strcpy(err_msg, "No instruments to pack into BNK");
        return NULL;
    }
    names = (BnkNameRec HUGE *)xmalloc((u32)count * (u32)sizeof(BnkNameRec));
    for (i = 0; i < count; i++) {
        char nm[16];
        inst_bank_name(&rix->insts[i], i, nm, sizeof(nm));
        nm[8] = '\0';
        names[i].index = i;
        strcpy(names[i].name, nm);
    }

    /* Check duplicate names (case-insensitive) and sort alphabetically */
    for (i = 0; i < count; i++) {
        for (j = (u16)(i + 1); j < count; j++) {
            if (my_stricmp(names[i].name, names[j].name) == 0) {
                sprintf(err_msg, "Duplicate BNK instrument name: %s", names[i].name);
                FAR_FREE(names);
                return NULL;
            }
        }
    }
    for (i = 0; i < count; i++) {
        for (j = (u16)(i + 1); j < count; j++) {
            int c = my_stricmp(names[i].name, names[j].name);
            if (c > 0 || (c == 0 && names[i].index > names[j].index)) {
                BnkNameRec tmp = names[i];
                names[i] = names[j];
                names[j] = tmp;
            }
        }
    }

    off_name = 28UL;
    off_data = off_name + (u32)count * 12UL;
    sz = off_data + (u32)count * 30UL;
    buf = (u8 HUGE *)xmalloc(sz);
    huge_zero(buf, sz);

    buf[0] = 1; buf[1] = 0;
    huge_copy_near(buf, 2, "ADLIB-", 6);
    write_u16(buf, 8,  count);
    write_u16(buf, 10, count);
    write_u32(buf, 12, off_name);
    write_u32(buf, 16, off_data);

    for (i = 0; i < count; i++) {
        u32 p = off_name + (u32)i * 12UL;
        write_u16(buf, p, names[i].index);
        buf[p + 2] = 1;
        huge_copy_near(buf, p + 3, names[i].name, strlen(names[i].name));
    }
    for (i = 0; i < count; i++) {
        u8 patch[28];
        u32 p = off_data + (u32)i * 30UL;
        pack_rix_bnk_patch(rix->data, rix->insts[i].pos, patch);
        huge_copy_near(buf, p + 2, patch, 28);
    }

    FAR_FREE(names);
    *out_size = sz;
    return buf;
}

/* end of file */