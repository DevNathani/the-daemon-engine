#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <pwd.h>

#include "db.h"

#define CUTSCENE_BIN "/opt/game/bin/player/odyssey_tty_cutscene"

#define RESET   "\033[0m"
#define RED     "\033[1;31m"
#define GREEN   "\033[1;32m"
#define YELLOW  "\033[1;33m"
#define BLUE    "\033[1;34m"
#define CYAN    "\033[1;36m"
#define MAGENTA "\033[1;35m"
#define WHITE   "\033[1;37m"
#define BOLD    "\033[1m"

/* ---------------------------------------------------------
   Delay helper
   --------------------------------------------------------- */

void delay_ms(long milliseconds) {
    struct timespec req;

    req.tv_sec = milliseconds / 1000;
    req.tv_nsec = (milliseconds % 1000) * 1000000L;

    while (nanosleep(&req, &req) == -1 && errno == EINTR);
}

/* ---------------------------------------------------------
   Typewriter effect
   --------------------------------------------------------- */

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

/* ---------------------------------------------------------
   Interpreted text
   --------------------------------------------------------- */

void print_interpreted(const char *text) {
    if (!text) return;

    typewriter(text, 30000);
    printf("\n");
}

/* ---------------------------------------------------------
   Print message
   --------------------------------------------------------- */

void print_message(const char *message) {
    if (!message) return;

    printf("\n");
    typewriter(message, 30000);
    printf("\n");
}

/* ---------------------------------------------------------
   Get current user using real UID
   --------------------------------------------------------- */

const char *get_current_user(void) {
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name) {
        fprintf(stderr, RED "[ERROR] Unable to identify player.\n" RESET);
        return NULL;
    }

    return pw->pw_name;
}

/* ---------------------------------------------------------
   Fetch player score and completion status
   --------------------------------------------------------- */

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

/* ---------------------------------------------------------
   Play finale cutscene cleanly with dropped privileges
   --------------------------------------------------------- */

void play_cutscene(const char *bin_path) {
    if (!bin_path || !isatty(STDOUT_FILENO) || access(bin_path, X_OK) != 0) {
        return;
    }

    struct sigaction sa_ign, sa_old;
    memset(&sa_ign, 0, sizeof(sa_ign));
    sa_ign.sa_handler = SIG_IGN;
    sigemptyset(&sa_ign.sa_mask);

    int sig_saved = (sigaction(SIGINT, &sa_ign, &sa_old) == 0);

    pid_t pid = fork();

    if (pid == 0) {
        if (sig_saved) {
            sigaction(SIGINT, &sa_old, NULL);
        }

        gid_t rgid = getgid();
        uid_t ruid = getuid();

        if (setgid(rgid) != 0 || setuid(ruid) != 0 ||
            getegid() != rgid || geteuid() != ruid) {
            _exit(126);
        }

        execl(bin_path, "odyssey_cutscene", (char *)NULL);
        _exit(127);
    }

    if (pid > 0) {
        int status;
        while (waitpid(pid, &status, 0) == -1) {
            if (errno != EINTR) {
                break;
            }
        }
        /* Restore cursor visibility and clean screen after ASCII animation. */
        printf("\033[?25h" RESET "\033[2J\033[H");
        fflush(stdout);
    }

    if (sig_saved) {
        sigaction(SIGINT, &sa_old, NULL);
    }
}

/* ---------------------------------------------------------
   Main
   --------------------------------------------------------- */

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
    const char *cutscene_path = CUTSCENE_BIN;

    setvbuf(stdout, NULL, _IONBF, 0);

    /* -----------------------------------------------------
       Fetch current date and time
       ----------------------------------------------------- */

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

    /* -----------------------------------------------------
       Database connection and player validation
       ----------------------------------------------------- */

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

    /* -----------------------------------------------------
       Cutscene & Odyssey completion presentation
       ----------------------------------------------------- */

    play_cutscene(cutscene_path);

    printf("\n");

    delay_ms(300);

    printf(CYAN BOLD);
    typewriter("========================================================\n", 12000);
    typewriter("            THE DAEMON : RETURN TO ITHACA               \n", 18000);
    typewriter("========================================================\n", 12000);
    printf(RESET);

    delay_ms(400);

    printf("\n");

    printf(GREEN);
    typewriter("Congratulations, ", 20000);
    typewriter(user, 35000);
    typewriter("!\n", 20000);
    printf(RESET);

    delay_ms(400);

    printf("\n");

    printf(WHITE);
    typewriter(
        "From the fallen walls of Troy across treacherous seas,\n"
        "you have guided Odysseus safely home to Ithaca.\n",
        18000
    );
    printf(RESET);

    delay_ms(400);

    printf("\n");

    printf(YELLOW);
    typewriter("Every island trial conquered.\n", 18000);
    typewriter("Every cipher unlocked. Every suitor defeated.\n", 18000);
    typewriter(
        "Beneath a waking harbour sky, Queen Penelope and Telemachus\n"
        "wait beside the olive-wood hearth—the long voyage is over.\n",
        18000
    );
    printf(RESET);

    delay_ms(600);

    /* -----------------------------------------------------
       Final score presentation
       ----------------------------------------------------- */

    printf("\n\n");

    printf(MAGENTA BOLD);
    typewriter("========================================================\n", 12000);
    typewriter("                     FINAL REPORT                       \n", 18000);
    typewriter("========================================================\n", 12000);
    printf(RESET);

    delay_ms(400);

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
    typewriter("Voyage       : ", 18000);
    printf(WHITE);
    typewriter("Troy -> Ithaca (All Levels Complete)", 18000);
    printf("\n" RESET);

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
    typewriter("Completion   : ", 18000);
    printf(GREEN "HOMECOMING ACHIEVED\n" RESET);

    printf(CYAN);
    typewriter("Final Score  : ", 18000);
    printf(YELLOW "%d\n" RESET, score);

    delay_ms(600);

    printf("\n");

    printf(GREEN BOLD);
    typewriter("========================================================\n", 12000);
    typewriter("       WELCOME HOME TO ITHACA! THANK YOU FOR PLAYING!   \n", 18000);
    typewriter("========================================================\n", 12000);
    printf(RESET);

    return 0;
}