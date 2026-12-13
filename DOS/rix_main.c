/* rix_main.c -- CLI entry point for rix2rol (Turbo C 2.0 / ANSI C89) */
#include "rix2rol.h"

static void print_usage(void)
{
    printf("Usage: rix2rol <input.rix> [options]\n\n"
           "  -o, --out DIR        Output directory (default: <stem>_ROL)\n"
           "  --max-ticks N        Max timeline ticks (default: %ld)\n"
           "  --tick-ms MS         Force milliseconds per tick\n"
           "  --bpm BPM            Specify BPM\n"
           "  --tick-beat N        Specify ticks per beat\n"
           "  --beat-measure N     Beats per measure (default: 4)\n"
           "  --scale-x N          ROL editor X scale (default: 56)\n"
           "  --scale-y N          ROL editor Y scale (default: 48)\n"
           "  -h, --help           Show this help\n", DEFAULT_MAX_TICKS);
}

static RixFile g_rix;
static RolConv g_conv;
static char g_dir_part[128], g_stem[64], g_outdir[160], g_rol_path[180], g_rol_name[80];

int main(int argc, char **argv)
{
    const char *src = NULL, *out_arg = NULL;
    long max_ticks = DEFAULT_MAX_TICKS;
    double user_tick_ms = 0.0, user_bpm = 0.0, src_mspt;
    int user_tick_beat = 0, i, scaled = 0, padded = 0, ok;
    u16 beat_measure = 4, scale_x = 56, scale_y = 48, max_nticks = 0, c, total_ticks = 0;
    u8 HUGE *rol_data = NULL; u32 rol_size = 0;

    for (i = 1; i < argc; i++) {
        if      (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) { print_usage(); return 0; }
        else if ((!strcmp(argv[i], "-o") || !strcmp(argv[i], "--out")) && i + 1 < argc) out_arg = argv[++i];
        else if (!strcmp(argv[i], "--max-ticks")    && i + 1 < argc) max_ticks = atol(argv[++i]);
        else if (!strcmp(argv[i], "--tick-ms")      && i + 1 < argc) user_tick_ms = atof(argv[++i]);
        else if (!strcmp(argv[i], "--bpm")          && i + 1 < argc) user_bpm = atof(argv[++i]);
        else if (!strcmp(argv[i], "--tick-beat")    && i + 1 < argc) user_tick_beat = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--beat-measure") && i + 1 < argc) beat_measure = (u16)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scale-x")      && i + 1 < argc) scale_x = (u16)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scale-y")      && i + 1 < argc) scale_y = (u16)atoi(argv[++i]);
        else if (argv[i][0] == '-') { fprintf(stderr, "Unknown/incomplete option: %s\n", argv[i]); return 2; }
        else if (!src) src = argv[i];
        else { fprintf(stderr, "Unexpected argument: %s\n", argv[i]); return 2; }
    }

    if (!src) { print_usage(); return 2; }
    if (max_ticks <= 0 || beat_measure == 0) { fprintf(stderr, "Invalid --max-ticks or --beat-measure\n"); return 2; }
    if (strlen(src) < 4 || my_stricmp(src + strlen(src) - 4, ".rix") != 0) {
        fprintf(stderr, "Input must be a .rix file\n"); return 2;
    }
    if (!rix_load(&g_rix, src)) return 2;

    convert_rix(&g_rix, &g_conv, user_bpm, user_tick_beat, beat_measure, scale_x, scale_y);
    src_mspt = g_conv.tick_ms;
    for (c = 0; c < NUM_VOICES; c++) if (g_conv.voices[c].nticks > max_nticks) max_nticks = g_conv.voices[c].nticks;

    if ((long)max_nticks > max_ticks || user_tick_ms > 0.0) {
        double mspt, bpm; u16 tb; int exact;
        if (user_tick_ms > 0.0) {
            double dummy; mspt = user_tick_ms; fit_bpm(mspt, &dummy, &bpm, &tb);
            g_conv.exact = ((double)g_conv.total_ms / mspt <= (double)max_ticks) ? 1 : 0;
        } else {
            u32 n_times = 0;
            u32 HUGE *times = collect_times(g_conv.voices, src_mspt, &n_times);
            choose_timing(times, n_times, g_conv.total_ms, user_bpm, user_tick_beat,
                          max_ticks, &mspt, &bpm, &tb, &exact);
            FAR_FREE(times); g_conv.exact = exact;
        }
        if (fabs(mspt - src_mspt) > 1e-9) {
            for (c = 0; c < NUM_VOICES; c++) rescale_voice(&g_conv.voices[c], src_mspt, mspt);
            g_conv.tick_ms = mspt; g_conv.bpm = bpm; g_conv.tick_beat = tb; scaled = 1;
        }
    }

    padded = fit_event_bounds(g_conv.voices);
    rol_data = build_rol(&g_conv, &rol_size);

    split_path(src, g_dir_part, g_stem);
    if (out_arg) { strncpy(g_outdir, out_arg, sizeof(g_outdir) - 1); g_outdir[sizeof(g_outdir) - 1] = '\0'; }
    else { char def_dir[80]; sprintf(def_dir, "%s_ROL", g_stem); join_path(g_outdir, g_dir_part, def_dir); }
    if (!ensure_dir(g_outdir)) {
        if (!out_arg && strlen(g_stem) > 4) {
            char short_dir[16], s4[5]; strncpy(s4, g_stem, 4); s4[4] = '\0';
            sprintf(short_dir, "%s_ROL", s4); join_path(g_outdir, g_dir_part, short_dir);
        }
        if (!ensure_dir(g_outdir)) {
            fprintf(stderr, "Error: cannot create dir '%s'\n", g_outdir);
            FAR_FREE(rol_data); for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]); rix_free(&g_rix); return 2;
        }
    }

    sprintf(g_rol_name, "%s.ROL", g_stem);
    join_path(g_rol_path, g_outdir, g_rol_name);
    if (!write_bin_file(g_rol_path, rol_data, rol_size)) {
        fprintf(stderr, "Error: failed to write '%s'\n", g_rol_path);
        FAR_FREE(rol_data); for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]); rix_free(&g_rix); return 2;
    }

    for (i = 0; i < (int)g_rix.n_insts; i++) {
        char nm[16], fn[24], ins_path[180]; u8 blob[80];
        inst_bank_name(&g_rix.insts[i], (u16)i, nm, sizeof(nm));
        sprintf(fn, "%s.ins", nm); join_path(ins_path, g_outdir, fn);
        inst_to_ins_blob(g_rix.data, &g_rix.insts[i], blob);
        write_bin_file(ins_path, blob, 80);
    }

    for (c = 0; c < NUM_VOICES; c++) if (g_conv.voices[c].nticks > total_ticks) total_ticks = g_conv.voices[c].nticks;
    printf("Input RIX : %s  (%lu bytes, %u instruments)\n", src, (unsigned long)g_rix.size, (unsigned)g_rix.n_insts);
    printf("Output ROL: %s  (%lu bytes)\n", g_rol_path, (unsigned long)rol_size);
    printf("Output INS: %u files -> %s\n", (unsigned)g_rix.n_insts, g_outdir);
    printf("\nTiming    : %g ms/tick = %g BPM x %u tick/beat, %u beats/measure",
           g_conv.tick_ms, g_conv.bpm, (unsigned)g_conv.tick_beat, (unsigned)beat_measure);
    if (scaled) printf(" (rescaled from %g ms/tick)", src_mspt);
    printf("\nTotal tick: %u = %lu ms = %.2f measures (limit %ld)\n",
           (unsigned)total_ticks, (unsigned long)g_conv.total_ms,
           (double)total_ticks / (double)g_conv.tick_beat / (double)beat_measure, max_ticks);
    printf("Quant err : %s", (g_conv.exact && !scaled) ? "None\n" : "Rescaled\n");
    if (padded) printf("Padding   : %d voice(s) padded with rests\n", padded);
    printf("Mode      : %s   isMelodic=%u  rhythm=%u\n",
           (g_conv.is_melodic == 0) ? "Percussion (11 ch)" : "Melodic (9 ch)",
           (unsigned)g_conv.is_melodic, (unsigned)g_rix.rhythm);
    printf("\n ch  nticks   notes  timbre  vol  pit   instruments\n");
    for (c = 0; c < NUM_VOICES; c++) {
        const Voice *v = &g_conv.voices[c]; u16 k;
        printf(" %2u  %6u %7u %7u %4u %4u   ", (unsigned)v->idx, (unsigned)v->nticks,
               (unsigned)v->n_notes, (unsigned)v->n_timbre, (unsigned)v->n_volume, (unsigned)v->n_pitch);
        if (v->n_timbre == 0) printf("-");
        else for (k = 0; k < v->n_timbre; k++) {
            if (k > 0) printf(" -> ");
            printf("%s#%u", v->timbre[k].name, (unsigned)v->timbre[k].index);
        }
        printf("\n");
    }
    ok = validate_rol(rol_data, rol_size, max_ticks);
    printf("\nFor ROLRIX.EXE:\n  Input .ROL Filename: %s\n  Input .INS Path    : %s\n", g_rol_name, g_outdir);

    FAR_FREE(rol_data);
    for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]);
    rix_free(&g_rix);
    return ok ? 0 : 3;
}

/* end of file */