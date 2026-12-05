/*
 * ps4ts C API — plain C replacement for the Android JNI layer of
 * PS4 Theme Studio Mobile. All functions return a heap-allocated UTF-8 string
 * of the form "OK|..." or "ERROR|..." (same protocol as the Android app).
 * Free every returned string with ps4ts_free().
 */
#ifndef PS4TS_CAPI_H
#define PS4TS_CAPI_H

#ifdef __cplusplus
extern "C" {
#endif

void  ps4ts_free(char *s);
int   ps4ts_pkg_engine_version(void);

/* --- PKG engine (static themes) --- */
char *ps4ts_generate_param_sfo(const char *theme_root, const char *title,
                               const char *title_id, const char *content_id,
                               const char *provider);
char *ps4ts_generate_gp4(const char *theme_root, const char *gp4_output,
                         const char *content_id);
char *ps4ts_build_inner_pfs(const char *theme_root, const char *pfs_output);
char *ps4ts_build_outer_pfs(const char *theme_root, const char *pfs_output,
                            const char *content_id);
char *ps4ts_build_pkg_candidate(const char *theme_root, const char *outer_pfs_path,
                                const char *output_pkg_path, const char *content_id);

/* --- Audio --- */
/* KVAG file -> ATRAC9 (bgm_home.at9). bitrate: 72, 96, 120 or 144. */
char *ps4ts_convert_kvag_to_at9(const char *input_path, const char *output_path,
                                int bitrate_kbps, int loop);
/* Raw little-endian PCM16 file -> KVAG (IMA SSI) music profile. */
char *ps4ts_encode_kvag(const char *pcm_path, const char *output_path,
                        int input_rate, int input_channels,
                        int output_rate, int output_channels);
/* Raw little-endian PCM16 file -> VAGp/HEVAG navigation sound. */
char *ps4ts_encode_vagp(const char *pcm_path, const char *output_path,
                        int input_rate, int input_channels, const char *sound_name);

/* --- Import --- */
/* Extracts a fake/debug theme PKG into dest_dir (project folder layout).
 * passcode: NULL/"" = default 32 zeros. Returns
 * "OK|files=N|bytes=M|themexml=0/1|title=..|titleId=..|contentId=.." or "ERROR|reason". */
char *ps4ts_import_pkg(const char *pkg_path, const char *dest_dir, const char *passcode);

#ifdef __cplusplus
}
#endif
#endif
