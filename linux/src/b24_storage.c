#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "b24_storage.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static B24StorageFailPoint g_fail_point = B24_STORAGE_FAIL_NONE;
static atomic_uint_fast64_t g_tmp_seq = 0;

void b24_storage_test_set_fail_point(B24StorageFailPoint fp) {
    g_fail_point = fp;
}

const char *b24_felt_theme_id(B24FeltTheme felt) {
    switch (felt) {
        case B24_FELT_TEAL_95: return "retro-90s-teal";
        case B24_FELT_GREEN_BAIZE: return "baize-green";
        case B24_FELT_NAVY_DECO: return "midnight-navy";
        case B24_FELT_SLATE_90S: return "classic-slate";
    }
    return "retro-90s-teal";
}

bool b24_felt_theme_from_id(const char *id, B24FeltTheme *out) {
    if (!id || !out) return false;
    if (strcmp(id, "retro-90s-teal") == 0) { *out = B24_FELT_TEAL_95; return true; }
    if (strcmp(id, "baize-green") == 0) { *out = B24_FELT_GREEN_BAIZE; return true; }
    if (strcmp(id, "midnight-navy") == 0) { *out = B24_FELT_NAVY_DECO; return true; }
    if (strcmp(id, "classic-slate") == 0) { *out = B24_FELT_SLATE_90S; return true; }
    return false;
}

const char *b24_storage_error_str(B24StorageError err) {
    switch (err) {
        case B24_STORAGE_OK: return "OK";
        case B24_STORAGE_ERR_INVALID_ARG: return "INVALID_ARG";
        case B24_STORAGE_ERR_NO_HOME: return "NO_HOME";
        case B24_STORAGE_ERR_DIR_CREATE: return "DIR_CREATE";
        case B24_STORAGE_ERR_LOCK: return "LOCK_ERROR";
        case B24_STORAGE_ERR_TEMP_CREATE: return "TEMP_CREATE";
        case B24_STORAGE_ERR_WRITE: return "WRITE_ERROR";
        case B24_STORAGE_ERR_FSYNC: return "FSYNC_ERROR";
        case B24_STORAGE_ERR_CLOSE: return "CLOSE_ERROR";
        case B24_STORAGE_ERR_RENAME: return "RENAME_ERROR";
        case B24_STORAGE_ERR_DURABILITY_UNCERTAIN: return "DURABILITY_UNCERTAIN";
        case B24_STORAGE_ERR_INVALID_RECORD: return "INVALID_RECORD";
        case B24_STORAGE_ERR_OOM: return "OUT_OF_MEMORY";
    }
    return "UNKNOWN";
}

static bool is_valid_deck_theme_id(const char *id) {
    return id && (
        strcmp(id, "linen-classic") == 0 ||
        strcmp(id, "midnight-deco") == 0 ||
        strcmp(id, "retro-90s") == 0 ||
        strcmp(id, "botanical-salon") == 0
    );
}

void b24_storage_defaults(B24StorageState *state) {
    if (!state) return;
    memset(state, 0, sizeof(*state));
    state->schema_version = B24_STORAGE_SCHEMA_VERSION;
    snprintf(state->deck_theme, sizeof(state->deck_theme), "%s", "linen-classic");
    state->felt_theme = B24_FELT_TEAL_95;
    state->deck_type = B24_DECK_CLASSIC_1_9;
    state->difficulty_filter = 0;
    state->guaranteed_solvable = true;
    state->bot_skill = B24_SKILL_MEDIUM;
    state->player_count = 4;
    state->sound_enabled = true;
}

B24StorageError b24_storage_add_record(B24StorageState *state, const B24SolveRecord *rec) {
    if (!state || !rec) return B24_STORAGE_ERR_INVALID_ARG;
    if (b24_validate_solve_record(rec) != B24_OK) {
        return B24_STORAGE_ERR_INVALID_RECORD;
    }
    if (state->record_count >= B24_STORAGE_MAX_RECORDS) {
        memmove(
            &state->records[0],
            &state->records[1],
            (B24_STORAGE_MAX_RECORDS - 1u) * sizeof(B24SolveRecord)
        );
        state->record_count = B24_STORAGE_MAX_RECORDS - 1u;
    }
    state->records[state->record_count++] = *rec;
    return B24_STORAGE_OK;
}

B24StorageError b24_storage_resolve_path(
    char *out_dir,
    size_t out_dir_size,
    char *out_file,
    size_t out_file_size
) {
    if (!out_dir || out_dir_size == 0 || !out_file || out_file_size == 0) {
        return B24_STORAGE_ERR_INVALID_ARG;
    }

    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char base[1024];

    /* Only accept absolute $XDG_CONFIG_HOME; reject relative XDG paths cleanly. */
    if (xdg && xdg[0] == '/') {
        snprintf(base, sizeof(base), "%s", xdg);
    } else if (home && home[0] == '/') {
        snprintf(base, sizeof(base), "%s/.config", home);
    } else {
        return B24_STORAGE_ERR_NO_HOME;
    }

    size_t blen = strlen(base);
    while (blen > 1 && base[blen - 1] == '/') {
        base[--blen] = '\0';
    }

    int dn = snprintf(out_dir, out_dir_size, "%s/better24", base);
    if (dn < 0 || (size_t)dn >= out_dir_size) return B24_STORAGE_ERR_OOM;

    int fn = snprintf(out_file, out_file_size, "%s/Better24.ini", out_dir);
    if (fn < 0 || (size_t)fn >= out_file_size) return B24_STORAGE_ERR_OOM;

    return B24_STORAGE_OK;
}

static bool mkdir_p_0700(const char *path) {
    if (!path || path[0] != '/') return false;
    char tmp[1024];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) return false;
    memcpy(tmp, path, len + 1);

    for (size_t i = 1; i <= len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\0') {
            char saved = tmp[i];
            tmp[i] = '\0';
            if (mkdir(tmp, 0700) != 0 && errno != EEXIST) {
                return false;
            }
            tmp[i] = saved;
        }
    }
    return chmod(path, 0700) == 0 || errno == EPERM;
}

static bool parse_i32_exact(const char *s, int32_t *out) {
    if (!s || s[0] == '\0') return false;
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || !end || *end != '\0' || v < INT32_MIN || v > INT32_MAX) {
        return false;
    }
    *out = (int32_t)v;
    return true;
}

static bool parse_i64_exact(const char *s, int64_t *out) {
    if (!s || s[0] == '\0') return false;
    char *end = NULL;
    errno = 0;
    long long v = strtoll(s, &end, 10);
    if (errno != 0 || !end || *end != '\0') {
        return false;
    }
    *out = (int64_t)v;
    return true;
}

static bool parse_telemetry_line(const char *val, B24SolveRecord *out) {
    /* Format: hand_key|deck_type|math_dots|solve_ms|hints_used|solved */
    char copy[128];
    if (!val || strlen(val) >= sizeof(copy)) return false;
    snprintf(copy, sizeof(copy), "%s", val);

    char *parts[6] = {NULL, NULL, NULL, NULL, NULL, NULL};
    char *p = copy;
    for (int i = 0; i < 6; i++) {
        parts[i] = p;
        if (i < 5) {
            char *bar = strchr(p, '|');
            if (!bar) return false;
            *bar = '\0';
            p = bar + 1;
        } else {
            if (strchr(p, '|') != NULL) return false;
        }
    }

    if (strlen(parts[0]) >= sizeof(out->hand_key)) return false;
    snprintf(out->hand_key, sizeof(out->hand_key), "%s", parts[0]);
    if (!b24_deck_type_from_str(parts[1], &out->deck_type)) return false;

    int32_t md = 0, hu = 0, sv = 0;
    int64_t sm = 0;
    if (!parse_i32_exact(parts[2], &md) ||
        !parse_i64_exact(parts[3], &sm) ||
        !parse_i32_exact(parts[4], &hu) ||
        !parse_i32_exact(parts[5], &sv)) {
        return false;
    }
    if (sv != 0 && sv != 1) return false;

    out->math_dots = md;
    out->solve_ms = sm;
    out->hints_used = hu;
    out->solved = (sv == 1);
    return b24_validate_solve_record(out) == B24_OK;
}

B24StorageError b24_storage_load_at(
    const char *ini_path,
    B24StorageState *state,
    bool *out_recovered_corrupt
) {
    if (!ini_path || !state) return B24_STORAGE_ERR_INVALID_ARG;
    b24_storage_defaults(state);
    if (out_recovered_corrupt) *out_recovered_corrupt = false;

    FILE *fp = fopen(ini_path, "rb");
    if (!fp) {
        return B24_STORAGE_OK; /* First run: clean defaults */
    }

    char section[32] = "";
    char line[512];
    bool saw_schema = false;
    bool schema_valid = false;
    bool had_corrupt = false;
    size_t line_count = 0;

    while (fgets(line, sizeof(line), fp) != NULL) {
        line_count++;
        size_t len = strlen(line);
        /* Reject truncated overly long lines cleanly */
        if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
            int ch;
            while ((ch = fgetc(fp)) != EOF && ch != '\n') {}
            had_corrupt = true;
            continue;
        }
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0 || line[0] == '#' || line[0] == ';') continue;

        if (line[0] == '[') {
            if (line[len - 1] != ']' || len - 2 >= sizeof(section)) {
                had_corrupt = true;
                continue;
            }
            memcpy(section, line + 1, len - 2);
            section[len - 2] = '\0';
            continue;
        }

        char *eq = strchr(line, '=');
        if (!eq) {
            had_corrupt = true;
            continue;
        }
        *eq = '\0';
        const char *k = line;
        const char *v = eq + 1;

        if (strcmp(section, "meta") == 0 && strcmp(k, "schema_version") == 0) {
            int32_t ver = 0;
            saw_schema = true;
            if (parse_i32_exact(v, &ver) && ver == B24_STORAGE_SCHEMA_VERSION) {
                schema_valid = true;
            } else {
                had_corrupt = true;
                break;
            }
        } else if (strcmp(section, "settings") == 0) {
            if (strcmp(k, "deck_theme") == 0) {
                if (is_valid_deck_theme_id(v)) {
                    snprintf(state->deck_theme, sizeof(state->deck_theme), "%s", v);
                } else {
                    had_corrupt = true;
                }
            } else if (strcmp(k, "felt_theme") == 0) {
                B24FeltTheme ft;
                if (b24_felt_theme_from_id(v, &ft)) state->felt_theme = ft;
                else had_corrupt = true;
            } else if (strcmp(k, "deck_type") == 0) {
                B24DeckType dt;
                if (b24_deck_type_from_str(v, &dt)) state->deck_type = dt;
                else had_corrupt = true;
            } else if (strcmp(k, "difficulty_filter") == 0) {
                int32_t df = 0;
                if (parse_i32_exact(v, &df) && df >= 0 && df <= 3) state->difficulty_filter = df;
                else had_corrupt = true;
            } else if (strcmp(k, "guaranteed_solvable") == 0) {
                int32_t gs = 0;
                if (parse_i32_exact(v, &gs) && (gs == 0 || gs == 1)) state->guaranteed_solvable = (gs == 1);
                else had_corrupt = true;
            } else if (strcmp(k, "bot_skill") == 0) {
                B24SkillLevel sk;
                if (b24_skill_from_str(v, &sk)) state->bot_skill = sk;
                else had_corrupt = true;
            } else if (strcmp(k, "player_count") == 0) {
                int32_t pc = 0;
                if (parse_i32_exact(v, &pc) && pc >= 2 && pc <= 4) state->player_count = pc;
                else had_corrupt = true;
            } else if (strcmp(k, "sound_enabled") == 0) {
                int32_t se = 0;
                if (parse_i32_exact(v, &se) && (se == 0 || se == 1)) state->sound_enabled = (se == 1);
                else had_corrupt = true;
            }
        } else if (strcmp(section, "stats") == 0) {
            int32_t iv = 0;
            if (!parse_i32_exact(v, &iv) || iv < 0) {
                had_corrupt = true;
                continue;
            }
            if (strcmp(k, "games_played") == 0) state->games_played = iv;
            else if (strcmp(k, "games_solved") == 0) state->games_solved = iv;
            else if (strcmp(k, "best_blitz_score") == 0) state->best_blitz_score = iv;
        } else if (strcmp(section, "telemetry") == 0) {
            if (k[0] == 'r' && k[1] >= '0' && k[1] <= '9') {
                B24SolveRecord rec;
                if (parse_telemetry_line(v, &rec)) {
                    b24_storage_add_record(state, &rec);
                } else {
                    had_corrupt = true;
                }
            }
        }
    }
    fclose(fp);

    if (line_count == 0 || !saw_schema || !schema_valid) {
        b24_storage_defaults(state);
        if (out_recovered_corrupt) *out_recovered_corrupt = true;
        return B24_STORAGE_OK;
    }

    if (had_corrupt && out_recovered_corrupt) {
        *out_recovered_corrupt = true;
    }
    return B24_STORAGE_OK;
}

static bool write_all_eintr(int fd, const uint8_t *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        if (g_fail_point == B24_STORAGE_FAIL_WRITE && off > 0) {
            errno = EIO;
            return false;
        }
        size_t chunk = len - off;
        if (g_fail_point == B24_STORAGE_FAIL_WRITE && chunk > 16) {
            chunk = chunk / 2; /* Force partial write, then fail on next iteration */
        }
        ssize_t n = write(fd, buf + off, chunk);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) {
            errno = EIO;
            return false;
        }
        off += (size_t)n;
    }
    return true;
}

B24StorageError b24_storage_save_at(
    const char *dir_path,
    const char *ini_path,
    const B24StorageState *state
) {
    if (!dir_path || !ini_path || !state) return B24_STORAGE_ERR_INVALID_ARG;
    if (state->record_count > B24_STORAGE_MAX_RECORDS) {
        return B24_STORAGE_ERR_INVALID_RECORD;
    }
    for (size_t i = 0; i < state->record_count; i++) {
        if (b24_validate_solve_record(&state->records[i]) != B24_OK) {
            return B24_STORAGE_ERR_INVALID_RECORD;
        }
    }

    if (!mkdir_p_0700(dir_path)) {
        return B24_STORAGE_ERR_DIR_CREATE;
    }

    /* Serialize full INI buffer in memory before opening temp file */
    size_t cap = 4096 + state->record_count * 96;
    char *buf = (char *)malloc(cap);
    if (!buf) return B24_STORAGE_ERR_OOM;

    const char *deck_id = is_valid_deck_theme_id(state->deck_theme)
                              ? state->deck_theme
                              : "linen-classic";
    int pos = snprintf(
        buf, cap,
        "[meta]\n"
        "schema_version=%d\n\n"
        "[settings]\n"
        "deck_theme=%s\n"
        "felt_theme=%s\n"
        "deck_type=%s\n"
        "difficulty_filter=%d\n"
        "guaranteed_solvable=%d\n"
        "bot_skill=%s\n"
        "player_count=%d\n"
        "sound_enabled=%d\n\n"
        "[stats]\n"
        "games_played=%d\n"
        "games_solved=%d\n"
        "best_blitz_score=%d\n\n"
        "[telemetry]\n"
        "count=%zu\n",
        B24_STORAGE_SCHEMA_VERSION,
        deck_id,
        b24_felt_theme_id(state->felt_theme),
        b24_deck_type_str(state->deck_type),
        state->difficulty_filter,
        state->guaranteed_solvable ? 1 : 0,
        b24_skill_str(state->bot_skill),
        state->player_count,
        state->sound_enabled ? 1 : 0,
        state->games_played,
        state->games_solved,
        state->best_blitz_score,
        state->record_count
    );
    if (pos < 0 || (size_t)pos >= cap) {
        free(buf);
        return B24_STORAGE_ERR_OOM;
    }

    for (size_t i = 0; i < state->record_count; i++) {
        const B24SolveRecord *r = &state->records[i];
        int n = snprintf(
            buf + pos, cap - (size_t)pos,
            "r%zu=%s|%s|%d|%" PRId64 "|%d|%d\n",
            i,
            r->hand_key,
            b24_deck_type_str(r->deck_type),
            r->math_dots,
            r->solve_ms,
            r->hints_used,
            r->solved ? 1 : 0
        );
        if (n < 0 || (size_t)(pos + n) >= cap) {
            free(buf);
            return B24_STORAGE_ERR_OOM;
        }
        pos += n;
    }

    /* Advisory flock lock file to serialize concurrent writers cleanly */
    char lock_path[1100];
    snprintf(lock_path, sizeof(lock_path), "%s/Better24.ini.lock", dir_path);
    int lock_fd = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (lock_fd < 0) {
        free(buf);
        return B24_STORAGE_ERR_LOCK;
    }
    while (flock(lock_fd, LOCK_EX) != 0) {
        if (errno == EINTR) continue;
        close(lock_fd);
        free(buf);
        return B24_STORAGE_ERR_LOCK;
    }

    /* Create unique temp file using O_CREAT | O_EXCL | O_WRONLY mode 0600 */
    char tmp_path[1150];
    int fd = -1;
    for (int attempt = 0; attempt < 16; attempt++) {
        uint64_t seq = atomic_fetch_add(&g_tmp_seq, 1);
        snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%ld.%" PRIu64,
                 ini_path, (long)getpid(), seq);
        fd = open(tmp_path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST) break;
    }
    if (fd < 0) {
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        free(buf);
        return B24_STORAGE_ERR_TEMP_CREATE;
    }

    bool write_ok = write_all_eintr(fd, (const uint8_t *)buf, (size_t)pos);
    free(buf);
    if (!write_ok) {
        close(fd);
        unlink(tmp_path);
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        return B24_STORAGE_ERR_WRITE;
    }

    if (g_fail_point == B24_STORAGE_FAIL_FSYNC || fsync(fd) != 0) {
        close(fd);
        unlink(tmp_path);
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        return B24_STORAGE_ERR_FSYNC;
    }

    if (g_fail_point == B24_STORAGE_FAIL_CLOSE) {
        close(fd);
        unlink(tmp_path);
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        return B24_STORAGE_ERR_CLOSE;
    }
    if (close(fd) != 0) {
        unlink(tmp_path);
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        return B24_STORAGE_ERR_CLOSE;
    }

    if (g_fail_point == B24_STORAGE_FAIL_RENAME || rename(tmp_path, ini_path) != 0) {
        unlink(tmp_path);
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        return B24_STORAGE_ERR_RENAME;
    }

    /* Post-rename directory fsync */
    int dfd = open(dir_path, O_RDONLY);
    bool dir_sync_ok = false;
    if (dfd >= 0) {
        if (g_fail_point != B24_STORAGE_FAIL_DIR_FSYNC && fsync(dfd) == 0) {
            dir_sync_ok = true;
        }
        close(dfd);
    }

    flock(lock_fd, LOCK_UN);
    close(lock_fd);

    if (!dir_sync_ok) {
        return B24_STORAGE_ERR_DURABILITY_UNCERTAIN;
    }
    return B24_STORAGE_OK;
}

B24StorageError b24_storage_load_xdg(B24StorageState *state, bool *out_recovered_corrupt) {
    char dir_path[1024], ini_path[1088];
    B24StorageError err = b24_storage_resolve_path(dir_path, sizeof(dir_path), ini_path, sizeof(ini_path));
    if (err != B24_STORAGE_OK) {
        b24_storage_defaults(state);
        return err;
    }
    return b24_storage_load_at(ini_path, state, out_recovered_corrupt);
}

B24StorageError b24_storage_save_xdg(const B24StorageState *state) {
    char dir_path[1024], ini_path[1088];
    B24StorageError err = b24_storage_resolve_path(dir_path, sizeof(dir_path), ini_path, sizeof(ini_path));
    if (err != B24_STORAGE_OK) return err;
    return b24_storage_save_at(dir_path, ini_path, state);
}
