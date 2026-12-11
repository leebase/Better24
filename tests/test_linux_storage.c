#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "b24_storage.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void rm_rf_dir(const char *dir) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
    assert(system(cmd) == 0);
}

static void test_xdg_paths(const char *root) {
    char home_dir[512], abs_xdg[512], dir[1024], file[1088];
    snprintf(home_dir, sizeof(home_dir), "%s/home", root);
    snprintf(abs_xdg, sizeof(abs_xdg), "%s/xdg_abs", root);

    setenv("HOME", home_dir, 1);

    /* Relative XDG_CONFIG_HOME MUST be rejected and fall back to $HOME/.config */
    setenv("XDG_CONFIG_HOME", "relative/xdg/path", 1);
    assert(b24_storage_resolve_path(dir, sizeof(dir), file, sizeof(file)) == B24_STORAGE_OK);
    char expected_fallback[1024];
    snprintf(expected_fallback, sizeof(expected_fallback), "%s/.config/better24/Better24.ini", home_dir);
    assert(strcmp(file, expected_fallback) == 0);

    /* Absolute XDG_CONFIG_HOME MUST be honored */
    setenv("XDG_CONFIG_HOME", abs_xdg, 1);
    assert(b24_storage_resolve_path(dir, sizeof(dir), file, sizeof(file)) == B24_STORAGE_OK);
    char expected_abs[1024];
    snprintf(expected_abs, sizeof(expected_abs), "%s/better24/Better24.ini", abs_xdg);
    assert(strcmp(file, expected_abs) == 0);
}

static void test_malformed_and_old_schema_recovery(const char *root) {
    char ini_path[512];
    snprintf(ini_path, sizeof(ini_path), "%s/recover.ini", root);

    /* 1. Old/unsupported schema version */
    FILE *fp = fopen(ini_path, "wb");
    assert(fp != NULL);
    fputs("[meta]\nschema_version=99\n[settings]\ndeck_theme=midnight-deco\n", fp);
    fclose(fp);

    B24StorageState st;
    bool recov = false;
    assert(b24_storage_load_at(ini_path, &st, &recov) == B24_STORAGE_OK);
    assert(recov);
    assert(st.schema_version == 1);
    assert(strcmp(st.deck_theme, "linen-classic") == 0);

    /* 2. Empty file */
    fp = fopen(ini_path, "wb");
    assert(fp != NULL);
    fclose(fp);
    recov = false;
    assert(b24_storage_load_at(ini_path, &st, &recov) == B24_STORAGE_OK);
    assert(recov);
    assert(strcmp(st.deck_theme, "linen-classic") == 0);

    /* 3. Unknown deck theme + invalid telemetry record dropped cleanly */
    fp = fopen(ini_path, "wb");
    assert(fp != NULL);
    fputs("[meta]\nschema_version=1\n[settings]\ndeck_theme=nonexistent-deck\nfelt_theme=midnight-navy\n"
          "[telemetry]\nr0=8,3,3,8|classic_1_9|1|500|0|1\n"
          "r1=1,2,3,4|classic_1_9|1|500|0|1\n", fp);
    fclose(fp);
    recov = false;
    assert(b24_storage_load_at(ini_path, &st, &recov) == B24_STORAGE_OK);
    assert(recov);
    assert(strcmp(st.deck_theme, "linen-classic") == 0);
    assert(st.felt_theme == B24_FELT_NAVY_DECO);
    assert(st.record_count == 1);
    assert(strcmp(st.records[0].hand_key, "1,2,3,4") == 0);
}

static void test_500_record_cap_and_validation(const char *root) {
    char dir[512], ini[600];
    snprintf(dir, sizeof(dir), "%s/cap_test/better24", root);
    snprintf(ini, sizeof(ini), "%s/Better24.ini", dir);

    B24StorageState st;
    b24_storage_defaults(&st);
    snprintf(st.deck_theme, sizeof(st.deck_theme), "%s", "botanical-salon");

    /* Invalid record rejected on add */
    B24SolveRecord bad = {"1,2,3,4", B24_DECK_CLASSIC_1_9, 1, 0, 0, true};
    assert(b24_storage_add_record(&st, &bad) == B24_STORAGE_ERR_INVALID_RECORD);

    /* Invalid record directly inside state rejected on save */
    st.records[0] = bad;
    st.record_count = 1;
    assert(b24_storage_save_at(dir, ini, &st) == B24_STORAGE_ERR_INVALID_RECORD);

    /* Add 515 valid records -> keeps newest 500 (solve_ms 16..515) */
    b24_storage_defaults(&st);
    snprintf(st.deck_theme, sizeof(st.deck_theme), "%s", "botanical-salon");
    for (int i = 1; i <= 515; i++) {
        B24SolveRecord r = {"1,2,3,4", B24_DECK_CLASSIC_1_9, 1, (int64_t)i, i % 4, (i % 2) == 0};
        assert(b24_storage_add_record(&st, &r) == B24_STORAGE_OK);
    }
    assert(st.record_count == B24_STORAGE_MAX_RECORDS);
    assert(st.records[0].solve_ms == 16);
    assert(st.records[499].solve_ms == 515);

    assert(b24_storage_save_at(dir, ini, &st) == B24_STORAGE_OK);

    struct stat sb;
    assert(stat(dir, &sb) == 0 && (sb.st_mode & 0777) == 0700);
    assert(stat(ini, &sb) == 0 && (sb.st_mode & 0777) == 0600);

    B24StorageState loaded;
    bool recov = false;
    assert(b24_storage_load_at(ini, &loaded, &recov) == B24_STORAGE_OK);
    assert(!recov);
    assert(strcmp(loaded.deck_theme, "botanical-salon") == 0);
    assert(loaded.record_count == 500);
    assert(loaded.records[0].solve_ms == 16);
    assert(loaded.records[499].solve_ms == 515);
}

static void test_injected_failures(const char *root) {
    char dir[512], ini[600];
    snprintf(dir, sizeof(dir), "%s/fail_test/better24", root);
    snprintf(ini, sizeof(ini), "%s/Better24.ini", dir);

    B24StorageState prev;
    b24_storage_defaults(&prev);
    snprintf(prev.deck_theme, sizeof(prev.deck_theme), "%s", "midnight-deco");
    prev.best_blitz_score = 12;
    assert(b24_storage_save_at(dir, ini, &prev) == B24_STORAGE_OK);

    B24StorageState next;
    b24_storage_defaults(&next);
    snprintf(next.deck_theme, sizeof(next.deck_theme), "%s", "retro-90s");
    next.best_blitz_score = 99;

    /* Pre-rename failures MUST preserve prior file completely intact */
    B24StorageFailPoint pre_fails[4] = {
        B24_STORAGE_FAIL_WRITE,
        B24_STORAGE_FAIL_FSYNC,
        B24_STORAGE_FAIL_CLOSE,
        B24_STORAGE_FAIL_RENAME,
    };
    for (int i = 0; i < 4; i++) {
        b24_storage_test_set_fail_point(pre_fails[i]);
        B24StorageError err = b24_storage_save_at(dir, ini, &next);
        assert(err != B24_STORAGE_OK && err != B24_STORAGE_ERR_DURABILITY_UNCERTAIN);
        b24_storage_test_set_fail_point(B24_STORAGE_FAIL_NONE);

        B24StorageState check;
        bool recov = false;
        assert(b24_storage_load_at(ini, &check, &recov) == B24_STORAGE_OK);
        assert(!recov);
        assert(strcmp(check.deck_theme, "midnight-deco") == 0);
        assert(check.best_blitz_score == 12);
    }

    /* Post-rename dir_fsync failure MUST report uncertain durability explicitly */
    b24_storage_test_set_fail_point(B24_STORAGE_FAIL_DIR_FSYNC);
    assert(b24_storage_save_at(dir, ini, &next) == B24_STORAGE_ERR_DURABILITY_UNCERTAIN);
    b24_storage_test_set_fail_point(B24_STORAGE_FAIL_NONE);

    B24StorageState check2;
    bool recov2 = false;
    assert(b24_storage_load_at(ini, &check2, &recov2) == B24_STORAGE_OK);
    assert(!recov2);
    assert(strcmp(check2.deck_theme, "retro-90s") == 0);
    assert(check2.best_blitz_score == 99);
}

static void test_concurrent_writers(const char *root) {
    char dir[512], ini[600];
    snprintf(dir, sizeof(dir), "%s/conc_test/better24", root);
    snprintf(ini, sizeof(ini), "%s/Better24.ini", dir);

    pid_t pids[4];
    for (int p = 0; p < 4; p++) {
        pids[p] = fork();
        assert(pids[p] >= 0);
        if (pids[p] == 0) {
            B24StorageState st;
            b24_storage_defaults(&st);
            st.best_blitz_score = 100 + p;
            for (int iter = 0; iter < 15; iter++) {
                B24SolveRecord r = {"1,2,3,4", B24_DECK_CLASSIC_1_9, 1, 50 + iter, 0, true};
                b24_storage_add_record(&st, &r);
                if (b24_storage_save_at(dir, ini, &st) != B24_STORAGE_OK) {
                    _exit(2);
                }
            }
            _exit(0);
        }
    }
    for (int p = 0; p < 4; p++) {
        int status = 0;
        assert(waitpid(pids[p], &status, 0) == pids[p]);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }

    B24StorageState loaded;
    bool recov = false;
    assert(b24_storage_load_at(ini, &loaded, &recov) == B24_STORAGE_OK);
    assert(!recov);
    assert(loaded.best_blitz_score >= 100 && loaded.best_blitz_score <= 103);
    assert(loaded.record_count == 15);
}

int main(void) {
    char tmpl[] = "/tmp/b24_storage_test_XXXXXX";
    char *root = mkdtemp(tmpl);
    assert(root != NULL);

    test_xdg_paths(root);
    test_malformed_and_old_schema_recovery(root);
    test_500_record_cap_and_validation(root);
    test_injected_failures(root);
    test_concurrent_writers(root);

    rm_rf_dir(root);
    printf("test_linux_storage PASS (XDG abs/rel, corrupt recovery, 500-cap, injected failures, flock concurrent)\n");
    return 0;
}
