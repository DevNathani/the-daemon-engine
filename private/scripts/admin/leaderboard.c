
#include <stdio.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"

/* =========================================================
   THE DAEMON - LIVE LEADERBOARD
   ========================================================= */

#define REFRESH_INTERVAL 2
#define LEADERBOARD_LIMIT 10

static volatile sig_atomic_t running = 1;

/* ---------------------------------------------------------
   Signal handling
   --------------------------------------------------------- */

static void handle_signal(int signal_number)
{
    (void)signal_number;
    running = 0;
}

/* ---------------------------------------------------------
   Timestamp formatting
   --------------------------------------------------------- */

static void format_timestamp(
    sqlite3_int64 timestamp,
    char *buffer,
    size_t size
)
{
    time_t value = (time_t)timestamp;

    if ((sqlite3_int64)value != timestamp) {
        snprintf(buffer, size, "Invalid timestamp");
        return;
    }

    struct tm time_info;

    if (!localtime_r(&value, &time_info)) {
        snprintf(buffer, size, "Invalid timestamp");
        return;
    }

    if (strftime(
            buffer,
            size,
            "%Y-%m-%d %H:%M:%S",
            &time_info
        ) == 0) {

        snprintf(buffer, size, "Invalid timestamp");
    }
}

/* ---------------------------------------------------------
   Display leaderboard
   --------------------------------------------------------- */

static void display(sqlite3 *db)
{
    const char *query =
        "SELECT username, level, score, last_updated "
        "FROM progress "
        "ORDER BY score DESC, level DESC, last_updated ASC "
        "LIMIT 10";

    sqlite3_stmt *stmt = db_prepare(db, query);

    if (!stmt) {
        fprintf(stderr, "[ERROR] Leaderboard query preparation failed.\n");
        return;
    }

    /* Clear previous leaderboard output. */

    printf("\033[H\033[J");

    printf("====== LEADERBOARD (LIVE) ======\n\n");

    printf("%-5s %-15s %-8s %-10s %-20s\n",
           "Rank", "Player", "Level", "Score", "Time");

    printf("----------------------------------------------------------\n");

    int rank = 1;
    int rc;

    while ((rc = db_step(stmt)) == SQLITE_ROW) {

        const unsigned char *username =
            sqlite3_column_text(stmt, 0);

        int level = sqlite3_column_int(stmt, 1);

        int score = sqlite3_column_int(stmt, 2);

        sqlite3_int64 timestamp =
            sqlite3_column_int64(stmt, 3);

        char time_buffer[64];

        format_timestamp(
            timestamp,
            time_buffer,
            sizeof(time_buffer)
        );

        printf(
            "%-5d %-15.15s %-8d %-10d %-20s\n",
            rank++,
            username ? (const char *)username : "Unknown",
            level,
            score,
            time_buffer
        );
    }

    if (rc != SQLITE_DONE) {
        fprintf(
            stderr,
            "\n[ERROR] Leaderboard database read failed: %s\n",
            sqlite3_errmsg(db)
        );
    }

    if (rank == 1 && rc == SQLITE_DONE) {
        printf("\nNo leaderboard entries available.\n");
    }

    sqlite3_finalize(stmt);

    printf("\n(Refreshing every 2 seconds... Ctrl+C to exit)\n");

    fflush(stdout);
}

/* ---------------------------------------------------------
   Main
   --------------------------------------------------------- */

int main(void)
{
    /* Disable stdout buffering. */

    setvbuf(stdout, NULL, _IONBF, 0);

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    /* Clear terminal. */

    printf("\033[2J\033[H");

    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[ERROR] Database connection failed.\n");
        return EXIT_FAILURE;
    }

    /* Avoid immediate SQLITE_BUSY failures during writes. */

    sqlite3_busy_timeout(db, 3000);

    printf("[INFO] Starting live leaderboard...\n");

    while (running) {

        display(db);

        /* Sleep in smaller intervals for responsive shutdown. */

        for (int i = 0; i < REFRESH_INTERVAL * 10 && running; i++) {
            usleep(100000);
        }
    }

    printf("\n[INFO] Shutting down leaderboard...\n");

    db_close(db);

    return EXIT_SUCCESS;
}
