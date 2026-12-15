/* rix2rol.h -- Shared types and declarations for Turbo C 2.0 / ANSI C89 */
#ifndef RIX2ROL_H
#define RIX2ROL_H

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __TURBOC__
#include <alloc.h>
#include <dir.h>
#if defined(__TINY__) || defined(__SMALL__) || defined(__MEDIUM__)
#error Please compile in Compact, Large, or Huge memory model (-mc, -ml, -mh)
#endif
#define PATH_SEP '\\'
#define make_dir(p) mkdir(p)
#define HUGE huge
#define FAR_ALLOC(sz)       farmalloc((unsigned long)(sz))
#define FAR_REALLOC(p, sz)  farrealloc((void far *)(p), (unsigned long)(sz))
#define FAR_FREE(p)         farfree((void far *)(p))
#else
#include <sys/stat.h>
#include <sys/types.h>
#define PATH_SEP '/'
#define make_dir(p) mkdir((p), 0755)
#define HUGE
#define FAR_ALLOC(sz)       malloc((size_t)(sz))
#define FAR_REALLOC(p, sz)  realloc((p), (size_t)(sz))
#define FAR_FREE(p)         free((p))
#endif

#define MAX_U16_TICKS     60000L
#define DEFAULT_MAX_TICKS 7500L
#define NUM_VOICES        11
#define ROL_HEADER_SIZE   0xB6
#define IO_CHUNK          2048U

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

typedef struct { u16 index; u32 pos; char name[16]; } RixInst;

#define OP_INS   1
#define OP_PITCH 2
#define OP_VOL   3
#define OP_NOTE  4
#define OP_DELAY 5

typedef struct { u8 kind; u8 ch; u16 val; u32 t_ms; } RixOp;

typedef struct {
    u8 HUGE *data; u32 size; u8 rhythm; u16 ins_block; u16 mus_block;
    RixInst HUGE *insts; u16 n_insts;
    RixOp HUGE *ops; u32 n_ops; u32 total_ms;
} RixFile;

typedef struct { u16 note; u16 dur; } NoteSeg;
typedef struct { u16 at; char name[16]; u16 index; } TimbreEv;
typedef struct { u16 at; float val; } FloatEv;

typedef struct {
    u16 idx, nticks, n_notes, cap_notes, n_timbre, cap_timbre;
    u16 n_volume, cap_volume, n_pitch, cap_pitch;
    char name[16], timbre_name[16], volume_name[16], pitch_name[16];
    NoteSeg HUGE *notes;
    TimbreEv HUGE *timbre;
    FloatEv HUGE *volume;
    FloatEv HUGE *pitch;
} Voice;

typedef struct {
    Voice voices[NUM_VOICES];
    double tick_ms, bpm;
    u16 tick_beat, beat_measure, scale_x, scale_y;
    u32 total_ms;
    u8 is_melodic;
    int exact;
} RolConv;

/* rix_io.c */
u16 read_u16(const u8 HUGE *d, u32 off);
void write_u16(u8 HUGE *d, u32 off, u16 v);
void write_u32(u8 HUGE *d, u32 off, u32 v);
void write_f32(u8 HUGE *d, u32 off, float v);
int my_stricmp(const char *a, const char *b);
void trim_str(char *s);
long round_nearest(double x);
u32 gcd_u32(u32 a, u32 b);
double data_to_pitch(u8 b);
void HUGE *xmalloc(u32 sz);
void HUGE *xrealloc(void HUGE *ptr, u32 sz);
void huge_zero(u8 HUGE *dst, u32 sz);
void huge_copy_near(u8 HUGE *dst, u32 off, const void *src, size_t len);
void inst_bank_name(const RixInst HUGE *inst, u16 fallback, char *out, size_t out_sz);
void inst_to_ins_blob(const u8 HUGE *data, const RixInst HUGE *inst, u8 *blob80);
int rix_load(RixFile *rix, const char *path);
void rix_free(RixFile *rix);
void split_path(const char *path, char *dir, char *stem);
void join_path(char *out, const char *dir, const char *file);
int ensure_dir(const char *dir);
int write_bin_file(const char *path, const u8 HUGE *data, u32 len);

/* rix_conv.c */
void fit_bpm(double tick_ms, double *out_mspt, double *out_bpm, u16 *out_tb);
void choose_timing(const u32 HUGE *times, u32 n_times, u32 total_ms,
                   double user_bpm, int user_tb, long max_ticks,
                   double *out_mspt, double *out_bpm, u16 *out_tb, int *out_exact);
void voice_free(Voice *v);
void convert_rix(const RixFile *rix, RolConv *conv,
                 double user_bpm, int user_tb, u16 beat_measure, u16 sx, u16 sy);
u32 HUGE *collect_times(const Voice *voices, double mspt, u32 *out_n);
void rescale_voice(Voice *v, double src_mspt, double dst_mspt);
int fit_event_bounds(Voice *voices);
u8 HUGE *build_rol(const RolConv *conv, u32 *out_size);
int validate_rol(const u8 HUGE *data, u32 len, long max_ticks, FILE *logfp);
u8 HUGE *build_bnk(const RixFile *rix, u32 *out_size, char *err_msg);

#endif

/* end of file */