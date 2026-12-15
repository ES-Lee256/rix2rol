/* rix_main.c -- CLI & interactive entry point for rix2rol (Turbo C 2.0 / C89) */
#include "rix2rol.h"

static void print_usage(void)
{
    printf("Usage: rix2rol <input.rix> [options]\n"
           "       rix2rol -h\n"
           "       rix2rol -intop\n\n"
           "  -o, --out DIR        Output directory (default: <stem>_ROL)\n"
           "  --max-ticks N        Max timeline ticks (default: %ld)\n"
           "  --tick-ms MS         Force milliseconds per tick\n"
           "  --bpm BPM            Specify BPM\n"
           "  --tick-beat N        Specify ticks per beat\n", DEFAULT_MAX_TICKS);
    printf("  --beat-measure N     Beats per measure (default: 4)\n"
           "  --scale-x N          ROL editor X scale (default: 56)\n"
           "  --scale-y N          ROL editor Y scale (default: 48)\n"
           "  -ins                 Export .ins files instead of .bnk\n"
           "  -notxt               Do not export .txt log file\n"
           "  -intop               Enter interactive operation\n"
           "  -h, --help           Show this help\n");
}

static void log_printf(FILE *logfp, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    if (logfp) {
        va_start(ap, fmt);
        vfprintf(logfp, fmt, ap);
        va_end(ap);
    }
}

static void read_line(char *buf, size_t sz)
{
    if (!fgets(buf, (int)sz, stdin)) {
        buf[0] = '\0';
        return;
    }
    trim_str(buf);
}

static int has_extension(const char *path)
{
    const char *p = path, *last_sep = NULL, *dot;
    while (*p) {
        if (*p == '/' || *p == '\\' || *p == ':') last_sep = p;
        p++;
    }
    p = last_sep ? (last_sep + 1) : path;
    dot = strrchr(p, '.');
    return (dot != NULL && dot[1] != '\0');
}

typedef struct {
    const char *src;
    const char *out_arg;
    long max_ticks;
    double user_tick_ms;
    double user_bpm;
    int user_tick_beat;
    u16 beat_measure;
    u16 scale_x;
    u16 scale_y;
    int export_ins;
    int export_txt;
} RunOpts;

static void init_opts(RunOpts *o)
{
    o->src = NULL;
    o->out_arg = NULL;
    o->max_ticks = DEFAULT_MAX_TICKS;
    o->user_tick_ms = 0.0;
    o->user_bpm = 0.0;
    o->user_tick_beat = 0;
    o->beat_measure = 4;
    o->scale_x = 56;
    o->scale_y = 48;
    o->export_ins = 0;
    o->export_txt = 1;
}

static int parse_opts(int argc, char **argv, RunOpts *o, int allow_file)
{
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0 ||
            strcmp(argv[i], "-intop") == 0) {
            fprintf(stderr, "Error: %s can only be used alone with no other arguments\n", argv[i]);
            return 0;
        } else if ((!strcmp(argv[i], "-o") || !strcmp(argv[i], "--out")) && i + 1 < argc) {
            o->out_arg = argv[++i];
        } else if (!strcmp(argv[i], "--max-ticks")    && i + 1 < argc) o->max_ticks = atol(argv[++i]);
        else if (!strcmp(argv[i], "--tick-ms")      && i + 1 < argc) o->user_tick_ms = atof(argv[++i]);
        else if (!strcmp(argv[i], "--bpm")          && i + 1 < argc) o->user_bpm = atof(argv[++i]);
        else if (!strcmp(argv[i], "--tick-beat")    && i + 1 < argc) o->user_tick_beat = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--beat-measure") && i + 1 < argc) o->beat_measure = (u16)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scale-x")      && i + 1 < argc) o->scale_x = (u16)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scale-y")      && i + 1 < argc) o->scale_y = (u16)atoi(argv[++i]);
        else if (allow_file && !strcmp(argv[i], "-ins"))   o->export_ins = 1;
        else if (allow_file && !strcmp(argv[i], "-notxt")) o->export_txt = 0;
        else if (argv[i][0] == '-') {
            fprintf(stderr, "Unknown/incomplete option: %s\n", argv[i]);
            return 0;
        } else if (allow_file && !o->src) {
            o->src = argv[i];
        } else {
            fprintf(stderr, "Unexpected argument: %s\n", argv[i]);
            return 0;
        }
    }
    return 1;
}

static RixFile g_rix;
static RolConv g_conv;
static char g_dir_part[128], g_stem[64], g_outdir[160], g_rol_path[180], g_rol_name[80];
static char g_bnk_path[180], g_bnk_name[80], g_txt_path[180], g_txt_name[80];
static char g_in_file[160], g_in_dir[160], g_in_cmd[256];

static int run_conversion(const RunOpts *o)
{
    double src_mspt;
    u16 max_nticks = 0, c, total_ticks = 0;
    int i, scaled = 0, padded = 0, ok;
    u8 HUGE *rol_data = NULL;
    u8 HUGE *bnk_data = NULL;
    u32 rol_size = 0, bnk_size = 0;
    FILE *logfp = NULL;
    char bnk_err[128];

    if (o->max_ticks <= 0 || o->beat_measure == 0) {
        fprintf(stderr, "Invalid --max-ticks or --beat-measure\n");
        return 2;
    }
    if (strlen(o->src) < 4 || my_stricmp(o->src + strlen(o->src) - 4, ".rix") != 0) {
        fprintf(stderr, "Input must be a .rix file\n");
        return 2;
    }
    if (!rix_load(&g_rix, o->src)) return 2;

    convert_rix(&g_rix, &g_conv, o->user_bpm, o->user_tick_beat,
                o->beat_measure, o->scale_x, o->scale_y);
    src_mspt = g_conv.tick_ms;
    for (c = 0; c < NUM_VOICES; c++) {
        if (g_conv.voices[c].nticks > max_nticks) max_nticks = g_conv.voices[c].nticks;
    }

    if ((long)max_nticks > o->max_ticks || o->user_tick_ms > 0.0) {
        double mspt, bpm; u16 tb; int exact;
        if (o->user_tick_ms > 0.0) {
            double dummy; mspt = o->user_tick_ms; fit_bpm(mspt, &dummy, &bpm, &tb);
            g_conv.exact = ((double)g_conv.total_ms / mspt <= (double)o->max_ticks) ? 1 : 0;
        } else {
            u32 n_times = 0;
            u32 HUGE *times = collect_times(g_conv.voices, src_mspt, &n_times);
            choose_timing(times, n_times, g_conv.total_ms, o->user_bpm, o->user_tick_beat,
                          o->max_ticks, &mspt, &bpm, &tb, &exact);
            FAR_FREE(times); g_conv.exact = exact;
        }
        if (fabs(mspt - src_mspt) > 1e-9) {
            for (c = 0; c < NUM_VOICES; c++) rescale_voice(&g_conv.voices[c], src_mspt, mspt);
            g_conv.tick_ms = mspt; g_conv.bpm = bpm; g_conv.tick_beat = tb; scaled = 1;
        }
    }

    padded = fit_event_bounds(g_conv.voices);
    rol_data = build_rol(&g_conv, &rol_size);

    split_path(o->src, g_dir_part, g_stem);
    if (o->out_arg) {
        strncpy(g_outdir, o->out_arg, sizeof(g_outdir) - 1);
        g_outdir[sizeof(g_outdir) - 1] = '\0';
    } else {
        char def_dir[80];
        sprintf(def_dir, "%s_ROL", g_stem);
        join_path(g_outdir, g_dir_part, def_dir);
    }
    if (!ensure_dir(g_outdir)) {
        if (!o->out_arg && strlen(g_stem) > 4) {
            char short_dir[16], s4[5]; strncpy(s4, g_stem, 4); s4[4] = '\0';
            sprintf(short_dir, "%s_ROL", s4); join_path(g_outdir, g_dir_part, short_dir);
        }
        if (!ensure_dir(g_outdir)) {
            fprintf(stderr, "Error: cannot create dir '%s'\n", g_outdir);
            FAR_FREE(rol_data); for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]);
            rix_free(&g_rix); return 2;
        }
    }

    sprintf(g_rol_name, "%s.ROL", g_stem);
    join_path(g_rol_path, g_outdir, g_rol_name);
    if (!write_bin_file(g_rol_path, rol_data, rol_size)) {
        fprintf(stderr, "Error: failed to write '%s'\n", g_rol_path);
        FAR_FREE(rol_data); for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]);
        rix_free(&g_rix); return 2;
    }

    if (o->export_ins) {
        for (i = 0; i < (int)g_rix.n_insts; i++) {
            char nm[16], fn[24], ins_path[180]; u8 blob[80];
            inst_bank_name(&g_rix.insts[i], (u16)i, nm, sizeof(nm));
            sprintf(fn, "%s.ins", nm); join_path(ins_path, g_outdir, fn);
            inst_to_ins_blob(g_rix.data, &g_rix.insts[i], blob);
            write_bin_file(ins_path, blob, 80);
        }
    } else {
        sprintf(g_bnk_name, "%s.BNK", g_stem);
        join_path(g_bnk_path, g_outdir, g_bnk_name);
        bnk_data = build_bnk(&g_rix, &bnk_size, bnk_err);
        if (!bnk_data) {
            fprintf(stderr, "Error: %s\n", bnk_err);
            FAR_FREE(rol_data); for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]);
            rix_free(&g_rix); return 2;
        }
        if (!write_bin_file(g_bnk_path, bnk_data, bnk_size)) {
            fprintf(stderr, "Error: failed to write '%s'\n", g_bnk_path);
            FAR_FREE(bnk_data); FAR_FREE(rol_data);
            for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]);
            rix_free(&g_rix); return 2;
        }
    }

    if (o->export_txt) {
        sprintf(g_txt_name, "%s.txt", g_stem);
        join_path(g_txt_path, g_outdir, g_txt_name);
        logfp = fopen(g_txt_path, "w");
        if (!logfp) fprintf(stderr, "Warning: cannot write log '%s'\n", g_txt_path);
    }

    for (c = 0; c < NUM_VOICES; c++) {
        if (g_conv.voices[c].nticks > total_ticks) total_ticks = g_conv.voices[c].nticks;
    }

    log_printf(logfp, "Input RIX : %s  (%lu bytes, %u instruments)\n",
               o->src, (unsigned long)g_rix.size, (unsigned)g_rix.n_insts);
    log_printf(logfp, "Output ROL: %s  (%lu bytes)\n", g_rol_path, (unsigned long)rol_size);
    if (o->export_ins) {
        log_printf(logfp, "Output INS: %u files -> %s\n", (unsigned)g_rix.n_insts, g_outdir);
    } else {
        log_printf(logfp, "Output BNK: %s  (%lu bytes)\n", g_bnk_path, (unsigned long)bnk_size);
    }
    if (logfp) {
        log_printf(logfp, "Output LOG: %s\n", g_txt_path);
    }

    log_printf(logfp, "\nTiming    : %g ms/tick = %g BPM x %u tick/beat, %u beats/measure",
               g_conv.tick_ms, g_conv.bpm, (unsigned)g_conv.tick_beat, (unsigned)o->beat_measure);
    if (scaled) log_printf(logfp, " (rescaled from %g ms/tick)", src_mspt);
    log_printf(logfp, "\nTotal tick: %u = %lu ms = %.2f measures (limit %ld)\n",
               (unsigned)total_ticks, (unsigned long)g_conv.total_ms,
               (double)total_ticks / (double)g_conv.tick_beat / (double)o->beat_measure, o->max_ticks);
    log_printf(logfp, "Quant err : %s", (g_conv.exact && !scaled) ? "None\n" : "Rescaled\n");
    if (padded) log_printf(logfp, "Padding   : %d voice(s) padded with rests\n", padded);
    log_printf(logfp, "Mode      : %s   isMelodic=%u  rhythm=%u\n",
               (g_conv.is_melodic == 0) ? "Percussion (11 ch)" : "Melodic (9 ch)",
               (unsigned)g_conv.is_melodic, (unsigned)g_rix.rhythm);
    log_printf(logfp, "\n ch  nticks   notes  timbre  vol  pit   instruments\n");
    for (c = 0; c < NUM_VOICES; c++) {
        const Voice *v = &g_conv.voices[c]; u16 k;
        log_printf(logfp, " %2u  %6u %7u %7u %4u %4u   ", (unsigned)v->idx, (unsigned)v->nticks,
                   (unsigned)v->n_notes, (unsigned)v->n_timbre, (unsigned)v->n_volume, (unsigned)v->n_pitch);
        if (v->n_timbre == 0) log_printf(logfp, "-");
        else for (k = 0; k < v->n_timbre; k++) {
            if (k > 0) log_printf(logfp, " -> ");
            log_printf(logfp, "%s#%u", v->timbre[k].name, (unsigned)v->timbre[k].index);
        }
        log_printf(logfp, "\n");
    }

    ok = validate_rol(rol_data, rol_size, o->max_ticks, logfp);
    if (o->export_ins) {
        log_printf(logfp, "\nFor ROLRIX.EXE:\n  Input .ROL Filename: %s\n  Input .INS Path    : %s\n",
                   g_rol_name, g_outdir);
    } else {
        log_printf(logfp, "\nFor AdLib Visual Composer:\n  ROL File: %s\n  BNK File: %s\n",
                   g_rol_name, g_bnk_name);
    }

    if (logfp) fclose(logfp);
    if (bnk_data) FAR_FREE(bnk_data);
    FAR_FREE(rol_data);
    for (c = 0; c < NUM_VOICES; c++) voice_free(&g_conv.voices[c]);
    rix_free(&g_rix);
    return ok ? 0 : 3;
}

static int run_interactive(void)
{
    RunOpts o;
    char ans[32];

    init_opts(&o);
    printf("RIX_ROL.EXE       Convert .RIX File to .ROL File.\n\n");
    printf("--------------------------------------------------------\n\n");

    printf("Input .RIX Filename:");
    read_line(g_in_file, sizeof(g_in_file));
    if (g_in_file[0] == '\0') {
        fprintf(stderr, "Error: input filename cannot be empty\n");
        return 2;
    }
    if (!has_extension(g_in_file) && strlen(g_in_file) + 4 < sizeof(g_in_file)) {
        strcat(g_in_file, ".rix");
    }
    o.src = g_in_file;

    printf("The default config(Y/N):");
    read_line(ans, sizeof(ans));
    if (ans[0] == 'Y' || ans[0] == 'y') {
        return run_conversion(&o);
    }

    printf("Output Bank/Instrument Type(B=.BNK,I=.INS):");
    read_line(ans, sizeof(ans));
    o.export_ins = (ans[0] == 'I' || ans[0] == 'i') ? 1 : 0;

    printf("Output directory name:");
    read_line(g_in_dir, sizeof(g_in_dir));
    o.out_arg = (g_in_dir[0] == '\0') ? "." : g_in_dir;

    printf("Console output to file(Y/N):");
    read_line(ans, sizeof(ans));
    o.export_txt = (ans[0] == 'N' || ans[0] == 'n') ? 0 : 1;

    printf("Else commands(use commands in help information)\n");
    printf("--max-ticks N      Max timeline ticks (default: %ld)\n", DEFAULT_MAX_TICKS);
    printf("--tick-ms MS       Force milliseconds per tick\n");
    printf("--bpm BPM          Specify BPM\n");
    printf("--tick-beat N      Specify ticks per beat\n");
    printf("--beat-measure N   Beats per measure (default: 4)\n");
    printf("--scale-x N        ROL editor X scale (default: 56)\n");
    printf("--scale-y N        ROL editor Y scale (default: 48)\n");
    printf("Input here:");
    read_line(g_in_cmd, sizeof(g_in_cmd));

    if (g_in_cmd[0] != '\0') {
        char *fake_argv[32];
        int fake_argc = 1;
        char *p = g_in_cmd;
        while (*p && fake_argc < 31) {
            while (*p && isspace((unsigned char)*p)) p++;
            if (!*p) break;
            fake_argv[fake_argc++] = p;
            while (*p && !isspace((unsigned char)*p)) p++;
            if (*p) *p++ = '\0';
        }
        if (!parse_opts(fake_argc, fake_argv, &o, 0)) {
            return 2;
        }
    }

    return run_conversion(&o);
}

int main(int argc, char **argv)
{
    RunOpts o;
    int rc;

    if (argc == 1) {
        print_usage();
        printf("\nWritten By Esric Lee\n");
        return 0;
    }
    if (argc == 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        print_usage();
        printf("\nWritten By Esric Lee\n");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "-intop") == 0) {
        rc = run_interactive();
        printf("\nWritten By Esric Lee\n");
        return rc;
    }

    init_opts(&o);
    if (!parse_opts(argc, argv, &o, 1) || !o.src) {
        if (!o.src) print_usage();
        printf("\nWritten By Esric Lee\n");
        return 2;
    }

    rc = run_conversion(&o);
    printf("\nWritten By Esric Lee\n");
    return rc;
}

/* end of file */