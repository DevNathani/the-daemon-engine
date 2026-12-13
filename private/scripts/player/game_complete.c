#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <sys/types.h>
#include <pwd.h>

#include "db.h"

#define RESET   "\033[0m"
#define RED     "\033[1;31m"
#define GREEN   "\033[1;32m"
#define YELLOW  "\033[1;33m"
#define BLUE    "\033[1;34m"
#define CYAN    "\033[1;36m"
#define MAGENTA "\033[1;35m"
#define WHITE   "\033[1;37m"
#define BOLD    "\033[1m"

void delay_ms(long milliseconds) {
    struct timespec req;

    req.tv_sec = milliseconds / 1000;
    req.tv_nsec = (milliseconds % 1000) * 1000000L;

    while (nanosleep(&req, &req) == -1 && errno == EINTR);
}

// Typewriter Effect
void typewriter(const char *text, unsigned int delay_us) {
    struct timespec req;
    req.tv_sec = delay_us / 1000000U;
    req.tv_nsec = (long)(delay_us % 1000000U) * 1000L;

    while (*text) {
        putchar(*text++);
        fflush(stdout);
        struct timespec rem = req;
        while (nanosleep(&rem, &rem) == -1 && errno == EINTR);
    }
}

void print_interpreted(const char *text) {
    if (!text) return;

    typewriter(text, 30000);
    printf("\n");
}

void print_message(const char *message) {
    if (!message) return;

    printf("\n");
    typewriter(message, 30000);
    printf("\n");
}


//   Get current user using real UID
const char *get_current_user(void) {
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name) {
        fprintf(stderr, RED "[ERROR] Unable to identify player.\n" RESET);
        return NULL;
    }

    return pw->pw_name;
}

// Fetch player score and completion status
int db_get_player_state(
    sqlite3 *db,
    const char *user,
    int *score,
    int *completed
) {
    sqlite3_stmt *stmt = db_prepare(
        db,
        "SELECT score, completed FROM progress WHERE username=?"
    );

    if (!stmt) {
        fprintf(stderr, RED "[ERROR] Failed to prepare player state query.\n" RESET);
        return -1;
    }

    if (sqlite3_bind_text(stmt, 1, user, -1, SQLITE_TRANSIENT) != SQLITE_OK) {
        fprintf(stderr, RED "[ERROR] Failed to bind username.\n" RESET);
        sqlite3_finalize(stmt);
        return -1;
    }

    int rc = db_step(stmt);

    if (rc != SQLITE_ROW) {
        fprintf(
            stderr,
            RED "[ERROR] Player state lookup failed: %s\n" RESET,
            sqlite3_errmsg(db)
        );

        sqlite3_finalize(stmt);
        return -1;
    }

    *score = sqlite3_column_int(stmt, 0);
    *completed = sqlite3_column_int(stmt, 1);

    sqlite3_finalize(stmt);
    return 0;
}

int main(int argc, char *argv[]) {

    if (argc != 2) {
        fprintf(stderr, RED "[ERROR] Invalid arguments.\n" RESET);
        return 1;
    }

    const char *user = get_current_user();

    if (!user) {
        return 1;
    }

    /* Prevent one player from accessing another player's
       completion screen. */
 
    if (strcmp(user, argv[1]) != 0) {
        fprintf(stderr, RED "[ERROR] Permission denied.\n" RESET);
        return 1;
    }

    const char *event = "The Daemon";

    setvbuf(stdout, NULL, _IONBF, 0);

    time_t now = time(NULL);
    struct tm *local = localtime(&now);

    if (!local) {
        fprintf(stderr, RED "[ERROR] Unable to get system time.\n" RESET);
        return 1;
    }

    char time_str[64];
    char date_str[64];

    if (strftime(time_str, sizeof(time_str), "%I:%M:%S %p", local) == 0 ||
        strftime(date_str, sizeof(date_str), "%d-%m-%Y", local) == 0) {
        fprintf(stderr, RED "[ERROR] Unable to format date/time.\n" RESET);
        return 1;
    }

    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, RED "[ERROR] Database connection failed.\n" RESET);
        return 1;
    }

    int score = 0;
    int completed = 0;

    if (db_get_player_state(db, user, &score, &completed) != 0) {
        db_close(db);
        return 1;
    }

    db_close(db);

    /* Only completed players should see this screen. */

    if (completed != 1) {
        fprintf(stderr, RED "[ERROR] Game has not been completed.\n" RESET);
        return 1;
    }

    printf("\033[2J\033[H\n");

    delay_ms(200);

    printf(CYAN BOLD);
    typewriter("========================================================\n", 12000);
    typewriter("              THE DAEMON : CHALLENGE COMPLETE           \n", 18000);
    typewriter("========================================================\n", 12000);
    printf(RESET);

    delay_ms(300);

    printf("\n");

    printf(GREEN);
    typewriter("Congratulations, ", 20000);
    typewriter(user, 35000);
    typewriter("!\n", 20000);
    printf(RESET);

    delay_ms(300);

    printf("\n");

    printf(WHITE);
    typewriter(
        "You have navigated every level, uncovered every hidden key,\n"
        "and mastered the challenges inside The Daemon.\n",
        18000
    );
    printf(RESET);

    delay_ms(400);

    printf("\n\n");

    printf(MAGENTA BOLD);
    typewriter("========================================================\n", 12000);
    typewriter("                     FINAL REPORT                       \n", 18000);
    typewriter("========================================================\n", 12000);
    printf(RESET);

    delay_ms(300);

    printf("\n");

    printf(CYAN);
    typewriter("Player       : ", 18000);
    printf(WHITE);
    typewriter(user, 35000);
    printf("\n" RESET);

    printf(CYAN);
    typewriter("Event        : ", 18000);
    printf(WHITE);
    typewriter(event, 30000);
    printf("\n" RESET);

    printf(CYAN);
    typewriter("Status       : ", 18000);
    printf(GREEN "ALL LEVELS COMPLETE\n" RESET);

    printf(CYAN);
    typewriter("Date         : ", 18000);
    printf(WHITE);
    typewriter(date_str, 30000);
    printf("\n" RESET);

    printf(CYAN);
    typewriter("Time         : ", 18000);
    printf(WHITE);
    typewriter(time_str, 30000);
    printf("\n" RESET);

    printf(CYAN);
    typewriter("Final Score  : ", 18000);
    printf(YELLOW "%d\n" RESET, score);

    delay_ms(500);

    printf("\n");

    printf(GREEN BOLD);
    typewriter("========================================================\n", 12000);
    typewriter("                 THANK YOU FOR PLAYING!                 \n", 18000);
    typewriter("========================================================\n", 12000);
    printf(RESET);

    return 0;
}