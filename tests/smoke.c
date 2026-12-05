#include "ps4ts_capi.h"
#include <stdio.h>
#include <string.h>
static int run(const char *label, char *r) {
    printf("[%s] %s\n", label, r ? r : "(null)");
    int ok = r && strncmp(r, "OK|", 3) == 0; ps4ts_free(r); return ok;
}
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    const char *root = argv[1], *out = argv[2];
    char outer[1024], pkg[1024], gp4[1024];
    snprintf(outer, sizeof outer, "%s/t_outer.pfs", out);
    snprintf(pkg, sizeof pkg, "%s/t.pkg", out);
    snprintf(gp4, sizeof gp4, "%s/t.gp4", out);
    const char *cid = "UP0000-CUSA00000_00-0000000000000000";
    printf("engine v%d\n", ps4ts_pkg_engine_version());
    if (!run("sfo", ps4ts_generate_param_sfo(root, "Smoke", "CUSA00000", cid, "Tester"))) return 1;
    if (!run("gp4", ps4ts_generate_gp4(root, gp4, cid))) return 1;
    if (!run("outer", ps4ts_build_outer_pfs(root, outer, cid))) return 1;
    if (!run("pkg", ps4ts_build_pkg_candidate(root, outer, pkg, cid))) return 1;
    {   /* import the PKG we just built and let the shell script diff the result */
        char imp[1024];
        snprintf(imp, sizeof imp, "%s/imported", out);
        if (!run("import", ps4ts_import_pkg(pkg, imp, NULL))) return 1;
    }
    if (argc > 3) { /* audio: argv[3] = raw PCM16LE stereo 44.1 kHz */
        char kvag[1024], at9[1024], vagp[1024];
        snprintf(kvag, sizeof kvag, "%s/m.kvag", out);
        snprintf(at9, sizeof at9, "%s/bgm_home.at9", out);
        snprintf(vagp, sizeof vagp, "%s/se_cursor.vag", out);
        if (!run("kvag", ps4ts_encode_kvag(argv[3], kvag, 44100, 2, 44100, 2))) return 1;
        if (!run("at9", ps4ts_convert_kvag_to_at9(kvag, at9, 144, 1))) return 1;
        if (!run("vagp", ps4ts_encode_vagp(argv[3], vagp, 44100, 2, "se_cursor"))) return 1;
    }
    return 0;
}
