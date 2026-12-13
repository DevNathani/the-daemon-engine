
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>

#include "db.h"

/* =========================================================
   THE DAEMON - LIVE PLAYER MONITOR
   Dynamic memory allocation
   ========================================================= */

#define CELL_W 16
#define USER_W 14

#define REFRESH_INTERVAL 2

/* Defensive sanity limit, not an allocation capacity. */
#define MAX_LEVEL_INDEX 100000

static volatile sig_atomic_t running = 1;

/* =========================================================
   DATA STRUCTURES
   ========================================================= */

typedef struct {
    char cell[32];
    int gaveup;
    time_t level_time;
} LevelData;

typedef struct {
    char username[64];

    LevelData *levels;
    size_t level_capacity;

    int score;

} Player;

/* Dynamic player array. */

static Player *players = NULL;

static size_t player_count = 0;
static size_t player_capacity = 0;

static int max_level = 0;

/* =========================================================
   SIGNAL HANDLING
   ========================================================= */

static void handle_signal(int signal_number)
{
    (void)signal_number;
    running = 0;
}

/* =========================================================
   MEMORY MANAGEMENT
   ========================================================= */

static void free_players(void)
{
    for (size_t i = 0; i < player_count; i++) {
        free(players[i].levels);
    }

    free(players);

    players = NULL;
    player_count = 0;
    player_capacity = 0;
    max_level = 0;
}

/* ---------------------------------------------------------
   Grow player array
   --------------------------------------------------------- */

static bool reserve_players(size_t required)
{
    if (required <= player_capacity)
        return true;

    size_t new_capacity = player_capacity ? player_capacity * 2 : 16;

    while (new_capacity < required) {

        if (new_capacity > SIZE_MAX / 2) {
            new_capacity = required;
            break;
        }

        new_capacity *= 2;
    }

    if (new_capacity > SIZE_MAX / sizeof(Player))
        return false;

    Player *new_players = realloc(
        players,
        new_capacity * sizeof(Player)
    );

    if (!new_players)
        return false;

    players = new_players;
    player_capacity = new_capacity;

    return true;
}

/* ---------------------------------------------------------
   Grow individual player's level array
   --------------------------------------------------------- */

static bool reserve_levels(Player *player, size_t required)
{
    if (required <= player->level_capacity)
        return true;

    size_t new_capacity =
        player->level_capacity ? player->level_capacity * 2 : 8;

    while (new_capacity < required) {

        if (new_capacity > SIZE_MAX / 2) {
            new_capacity = required;
            break;
        }

        new_capacity *= 2;
    }

    if (new_capacity > SIZE_MAX / sizeof(LevelData))
        return false;

    LevelData *new_levels = realloc(
        player->levels,
        new_capacity * sizeof(LevelData)
    );

    if (!new_levels)
        return false;

    /* Initialize newly allocated entries. */

    for (size_t i = player->level_capacity;
         i < new_capacity;
         i++) {

        memset(&new_levels[i], 0, sizeof(LevelData));

        snprintf(
            new_levels[i].cell,
            sizeof(new_levels[i].cell),
            "-"
        );
    }

    player->levels = new_levels;
    player->level_capacity = new_capacity;

    return true;
}

/* =========================================================
   GET OR CREATE PLAYER
   ========================================================= */

static Player *get_player(const char *name)
{
    if (!name || name[0] == '\0')
        return NULL;

    /* Search existing players. */

    for (size_t i = 0; i < player_count; i++) {

        if (strcmp(players[i].username, name) == 0)
            return &players[i];
    }

    /* Create new player. */

    if (!reserve_players(player_count + 1))
        return NULL;

    Player *player = &players[player_count];

    memset(player, 0, sizeof(Player));

    snprintf(
        player->username,
        sizeof(player->username),
        "%s",
        name
    );

    player->levels = NULL;
    player->level_capacity = 0;
    player->score = 0;

    player_count++;

    return player;
}

/* =========================================================
   FORMAT TIMESTAMP
   ========================================================= */

static void format_level_time(
    time_t timestamp,
    char *buffer,
    size_t buffer_size
)
{
    struct tm time_info;

    if (!localtime_r(&timestamp, &time_info)) {

        snprintf(buffer, buffer_size, "INVALID");
        return;
    }

    if (strftime(
            buffer,
            buffer_size,
            "%H:%M",
            &time_info
        ) == 0) {

        snprintf(buffer, buffer_size, "INVALID");
    }
}

/* =========================================================
   LOAD DATABASE DATA
   ========================================================= */

static int load_data(sqlite3 *db)
{
    const char *query =
        "SELECT s.username, s.level, s.time, s.gaveup, p.score "
        "FROM submissions s "
        "JOIN progress p ON s.username = p.username "
        "ORDER BY s.username, s.level";

    sqlite3_stmt *stmt = db_prepare(db, query);

    if (!stmt) {

        fprintf(
            stderr,
            "[ERROR] Cannot prepare player monitor query.\n"
        );

        return -1;
    }

    int rc;

    while ((rc = db_step(stmt)) == SQLITE_ROW) {

        const unsigned char *username =
            sqlite3_column_text(stmt, 0);

        int level = sqlite3_column_int(stmt, 1);

        sqlite3_int64 raw_timestamp =
            sqlite3_column_int64(stmt, 2);

        int gaveup = sqlite3_column_int(stmt, 3);

        int score = sqlite3_column_int(stmt, 4);

        /* Validate username. */

        if (!username || username[0] == '\0')
            continue;

        /* Validate level. */

        if (level < 0 || level > MAX_LEVEL_INDEX) {

            fprintf(
                stderr,
                "[WARN] Invalid level %d. Skipping record.\n",
                level
            );

            continue;
        }

        /* Get or create player. */

        Player *player = get_player(
            (const char *)username
        );

        if (!player) {

            fprintf(
                stderr,
                "[ERROR] Memory allocation failed for player %s.\n",
                (const char *)username
            );

            sqlite3_finalize(stmt);
            return -1;
        }

        /* Allocate enough level entries. */

        size_t required = (size_t)level + 1;

        if (!reserve_levels(player, required)) {

            fprintf(
                stderr,
                "[ERROR] Cannot allocate level data for %s.\n",
                player->username
            );

            sqlite3_finalize(stmt);
            return -1;
        }

        /* Validate timestamp conversion. */

        time_t timestamp = (time_t)raw_timestamp;

        if ((sqlite3_int64)timestamp != raw_timestamp) {

            fprintf(
                stderr,
                "[WARN] Invalid timestamp for %s level %d.\n",
                player->username,
                level
            );

            continue;
        }

        /* Store level information. */

        LevelData *current = &player->levels[level];

        current->level_time = timestamp;
        current->gaveup = gaveup;

        player->score = score;

        if (level > max_level)
            max_level = level;

        /* Format timestamp. */

        char time_buffer[16];

        format_level_time(
            timestamp,
            time_buffer,
            sizeof(time_buffer)
        );

        /* Calculate time since previous level. */

        if (level == 0) {

            snprintf(
                current->cell,
                sizeof(current->cell),
                "%s",
                time_buffer
            );

        } else {

            long long minutes = 0;

            if (player->levels[level - 1].level_time != 0) {

                double elapsed = difftime(
                    timestamp,
                    player->levels[level - 1].level_time
                );

                minutes = (long long)(elapsed / 60.0);
            }

            snprintf(
                current->cell,
                sizeof(current->cell),
                "%s(%lldm)",
                time_buffer,
                minutes
            );
        }
    }

    if (rc != SQLITE_DONE) {

        fprintf(
            stderr,
            "[ERROR] Database read failed: %s\n",
            sqlite3_errmsg(db)
        );

        sqlite3_finalize(stmt);
        return -1;
    }

    sqlite3_finalize(stmt);

    return 0;
}

/* =========================================================
   SORT PLAYERS BY SCORE
   ========================================================= */

static int compare_score(const void *a, const void *b)
{
    const Player *p1 = a;
    const Player *p2 = b;

    if (p1->score < p2->score)
        return 1;

    if (p1->score > p2->score)
        return -1;

    return strcmp(p1->username, p2->username);
}

/* =========================================================
   PRINT PLAYER MONITOR
   ========================================================= */

static void print_table(void)
{
    printf("\033[H\033[J");

    printf("====== PLAYER MONITOR (LIVE) ======\n\n");

    /* Header. */

    printf("%-*s ", USER_W, "USER");

    for (int i = 0; i <= max_level; i++) {
        printf("L%-*d ", CELL_W - 1, i);
    }

    printf(" SCORE\n");

    /* Separator. */

    int total_width =
        USER_W + (max_level + 1) * (CELL_W + 1) + 10;

    for (int i = 0; i < total_width; i++)
        printf("-");

    printf("\n");

    if (player_count == 0) {
        printf("\nNo player records available.\n");
    }

    /* Player rows. */

    for (size_t i = 0; i < player_count; i++) {

        Player *player = &players[i];

        printf(
            "%-*.*s ",
            USER_W,
            USER_W,
            player->username
        );

        for (int j = 0; j <= max_level; j++) {

            const char *cell = "-";
            int gaveup = 0;

            if ((size_t)j < player->level_capacity) {

                cell = player->levels[j].cell;
                gaveup = player->levels[j].gaveup;
            }

            if (gaveup) {

                printf(
                    "\033[31m%-*.*s\033[0m ",
                    CELL_W,
                    CELL_W,
                    cell
                );

            } else {

                printf(
                    "%-*.*s ",
                    CELL_W,
                    CELL_W,
                    cell
                );
            }
        }

        printf(" %-6d\n", player->score);
    }

    printf("\nTotal Players: %zu\n", player_count);

    printf("\nRefreshing every 2 seconds... Ctrl+C to exit\n");

    fflush(stdout);
}

/* =========================================================
   MAIN
   ========================================================= */

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    printf("\033[2J\033[H");

    sqlite3 *db = db_open();

    if (!db) {

        fprintf(
            stderr,
            "[ERROR] Database connection failed.\n"
        );

        return EXIT_FAILURE;
    }

    sqlite3_busy_timeout(db, 3000);

    printf("[INFO] Starting dynamic player monitor...\n");

    while (running) {

        /* Release previous refresh's memory. */

        free_players();

        if (load_data(db) == 0) {

            qsort(
                players,
                player_count,
                sizeof(Player),
                compare_score
            );

            print_table();

        } else {

            fprintf(
                stderr,
                "[ERROR] Failed to refresh player monitor.\n"
            );
        }

        /* Responsive shutdown. */

        for (int i = 0;
             i < REFRESH_INTERVAL * 10 && running;
             i++) {

            struct timespec delay = {
                .tv_sec = 0,
                .tv_nsec = 100000000
            };

            nanosleep(&delay, NULL);
        }
    }

    printf("\n[INFO] Shutting down player monitor...\n");

    free_players();

    db_close(db);

    return EXIT_SUCCESS;
}
