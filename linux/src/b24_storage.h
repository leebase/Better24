#ifndef B24_STORAGE_H
#define B24_STORAGE_H

#include "b24_engine.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define B24_STORAGE_SCHEMA_VERSION 1
#define B24_STORAGE_MAX_RECORDS 500u

typedef enum {
    B24_FELT_TEAL_95 = 0,     /* #008080 (default) */
    B24_FELT_GREEN_BAIZE = 1, /* #164A37 */
    B24_FELT_NAVY_DECO = 2,   /* #0B1120 */
    B24_FELT_SLATE_90S = 3    /* #2C3E50 */
} B24FeltTheme;

const char *b24_felt_theme_id(B24FeltTheme felt);
bool b24_felt_theme_from_id(const char *id, B24FeltTheme *out);

typedef enum {
    B24_STORAGE_OK = 0,
    B24_STORAGE_ERR_INVALID_ARG,
    B24_STORAGE_ERR_NO_HOME,
    B24_STORAGE_ERR_DIR_CREATE,
    B24_STORAGE_ERR_LOCK,
    B24_STORAGE_ERR_TEMP_CREATE,
    B24_STORAGE_ERR_WRITE,
    B24_STORAGE_ERR_FSYNC,
    B24_STORAGE_ERR_CLOSE,
    B24_STORAGE_ERR_RENAME,
    B24_STORAGE_ERR_DURABILITY_UNCERTAIN,
    B24_STORAGE_ERR_INVALID_RECORD,
    B24_STORAGE_ERR_OOM
} B24StorageError;

const char *b24_storage_error_str(B24StorageError err);

typedef struct {
    int32_t schema_version;
    char deck_theme[32];
    B24FeltTheme felt_theme;
    B24DeckType deck_type;
    int32_t difficulty_filter;
    bool guaranteed_solvable;
    B24SkillLevel bot_skill;
    int32_t player_count;
    bool sound_enabled;

    int32_t games_played;
    int32_t games_solved;
    int32_t best_blitz_score;

    B24SolveRecord records[B24_STORAGE_MAX_RECORDS];
    size_t record_count;
} B24StorageState;

void b24_storage_defaults(B24StorageState *state);
B24StorageError b24_storage_add_record(B24StorageState *state, const B24SolveRecord *rec);

/* Resolves ${XDG_CONFIG_HOME:-$HOME/.config}/better24/Better24.ini (absolute XDG only). */
B24StorageError b24_storage_resolve_path(
    char *out_dir,
    size_t out_dir_size,
    char *out_file,
    size_t out_file_size
);

B24StorageError b24_storage_load_at(
    const char *ini_path,
    B24StorageState *state,
    bool *out_recovered_corrupt
);
B24StorageError b24_storage_save_at(
    const char *dir_path,
    const char *ini_path,
    const B24StorageState *state
);

B24StorageError b24_storage_load_xdg(B24StorageState *state, bool *out_recovered_corrupt);
B24StorageError b24_storage_save_xdg(const B24StorageState *state);

/* Test failure injection */
typedef enum {
    B24_STORAGE_FAIL_NONE = 0,
    B24_STORAGE_FAIL_WRITE = 1,
    B24_STORAGE_FAIL_FSYNC = 2,
    B24_STORAGE_FAIL_CLOSE = 3,
    B24_STORAGE_FAIL_RENAME = 4,
    B24_STORAGE_FAIL_DIR_FSYNC = 5
} B24StorageFailPoint;

void b24_storage_test_set_fail_point(B24StorageFailPoint fp);

#ifdef __cplusplus
}
#endif

#endif /* B24_STORAGE_H */
