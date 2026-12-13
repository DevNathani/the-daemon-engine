
#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"

/* =========================================================
   THE DAEMON - LIVE LEVEL MONITOR
   ========================================================= */

#define REFRESH_INTERVAL 2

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
   Display level monitor
   --------------------------------------------------------- */

static void display(sqlite3 *db)
{
    const char *query =
        "SELECT username, level, score, completed "
        "FROM progress "
        "ORDER BY level DESC, score DESC";

    sqlite3_stmt *stmt = db_prepare(db, query);

    if (!stmt) {
        fprintf(stderr,
                "[ERROR] Level monitor query preparation failed.\n");
        return;
    }

    /* Clear previous output. */

    printf("\033[H\033[J");

    printf("====== LEVEL MONITOR (LIVE) ======\n\n");

    printf("%-5s %-15s %-8s %-10s %-12s\n",
           "Rank", "Player", "Level", "Score", "Status");

    printf("------------------------------------------------------\n");

    int rank = 1;
    int rc;

    while ((rc = db_step(stmt)) == SQLITE_ROW) {

        const unsigned char *username =
            sqlite3_column_text(stmt, 0);

        int level = sqlite3_column_int(stmt, 1);
        int score = sqlite3_column_int(stmt, 2);
        int completed = sqlite3_column_int(stmt, 3);

        const char *status = completed ? "DONE" : "PLAYING";

        printf(
            "%-5d %-15.15s %-8d %-10d %-12s\n",
            rank++,
            username ? (const char *)username : "Unknown",
            level,
            score,
            status
        );
    }

    if (rc != SQLITE_DONE) {

        fprintf(
            stderr,
            "\n[ERROR] SQLite query failed: %s\n",
            sqlite3_errmsg(db)
        );
    }

    if (rank == 1 && rc == SQLITE_DONE) {
        printf("\nNo player records available.\n");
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
    setvbuf(stdout, NULL, _IONBF, 0);

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    printf("\033[2J\033[H");

    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr,
                "[ERROR] Database connection failed.\n");
        return EXIT_FAILURE;
    }

    /* Handle temporary database write contention. */

    sqlite3_busy_timeout(db, 3000);

    printf("[INFO] Starting live level monitor...\n");

    while (running) {

        display(db);

        /* Responsive shutdown instead of blocking sleep(2). */

        for (int i = 0; i < REFRESH_INTERVAL * 10 && running; i++) {
            usleep(100000);
        }
    }

    printf("\n[INFO] Shutting down level monitor...\n");

    db_close(db);

    return EXIT_SUCCESS;
}
