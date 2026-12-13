
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <pwd.h>
#include <errno.h>
#include "db.h"

#define MAX 512

#define CLR_SCREEN "\033[2J\033[3J\033[H"
#define GREEN  "\033[32m"
#define WHITE  "\033[97m"
#define GRAY   "\033[90m"
#define BOLD   "\033[1m"
#define RESET  "\033[0m"
#define CYAN   "\033[36m"
#define YELLOW "\033[33m"
#define PURPLE "\033[35m"
#define MAGENTA "\033[35m"
#define RED "\033[1;31m"

#define RSYNC "/usr/bin/rsync"
#define CHOWN "/usr/bin/chown"


// GET REAL LINUX USER
const char* get_current_user() {
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name)
        return NULL;

    return pw->pw_name;
}


// PRINT INTERPRETED MESSAGE
void print_interpreted(const char *s) {
    while (*s) {
        if (*s == '\\') {
            s++;

            if (*s == '\0') {
                putchar('\\');
                break;
            }

            switch (*s) {
                case 'n': putchar('\n'); break;
                case 't': putchar('\t'); break;
                case '\\': putchar('\\'); break;

                default:
                    putchar('\\');
                    putchar(*s);
            }
        } else {
            putchar(*s);
        }

        s++;
    }
}


void print_submit(const char *hint) {
    print_interpreted(hint);
    putchar('\n');
}


// SHOW PREVIOUS LEVEL MESSAGE
void show_previous_level_message(sqlite3 *db, int level) {

    int prev = level - 1;

    if (prev < 0)
        return;

    const char *msg = db_get_level_message(db, prev);

    if (!msg)
        return;

    printf("\n----------------------------------------\n");
    printf(YELLOW);
    print_submit(msg);
    printf(RESET "\n");
    printf("----------------------------------------\n\n");
}


// EXECUTE COMMAND AND CHECK EXIT STATUS
int run_command(char *const args[]) {

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        execv(args[0], args);

        perror("execv");
        _exit(127);
    }

    int status;

    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "[ERROR] Command failed: %s\n", args[0]);
        return -1;
    }

    return 0;
}


int main(int argc, char **argv) {

    if (argc < 2 || argc > 3) {
        fprintf(stderr, "[ERROR] Invalid arguments\n");
        return 1;
    }

    const char *user = argv[1];

    // VERIFY CALLER IDENTITY
    const char *real_user = get_current_user();

    if (!real_user || strcmp(user, real_user) != 0) {
        fprintf(stderr, "[ERROR] Unauthorized access\n");
        return 1;
    }

    // VALIDATE just_solved ARGUMENT
    int just_solved = 0;

    if (argc == 3) {
        char *end;
        errno = 0;

        long value = strtol(argv[2], &end, 10);

        if (errno != 0 || *end != '\0' ||
            (value != 0 && value != 1)) {
            fprintf(stderr, "[ERROR] Invalid just_solved argument\n");
            return 1;
        }

        just_solved = (int)value;
    }

    printf(CLR_SCREEN);
    fflush(stdout);

    char src[MAX];
    char dst[MAX];
    char scene[MAX];

    // BUILD PLAYER DIRECTORY
    int dst_len = snprintf(dst, sizeof(dst), "/home/%s", user);

    if (dst_len < 0 || (size_t)dst_len >= sizeof(dst)) {
        fprintf(stderr, "[ERROR] Player path too long\n");
        return 1;
    }

    // OPEN DATABASE
    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[ERROR] Database connection failed\n");
        return 1;
    }

    // FETCH PLAYER STATE
    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT level, completed FROM progress WHERE username=?"
    );

    if (!stmt) {
        db_close(db);
        return 1;
    }

    if (sqlite3_bind_text(stmt, 1, user, -1, SQLITE_TRANSIENT) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Failed to bind username\n");
        sqlite3_finalize(stmt);
        db_close(db);
        return 1;
    }

    int rc = db_step(stmt);

    if (rc != SQLITE_ROW) {
        fprintf(stderr, "[ERROR] Player progress not found or query failed\n");
        sqlite3_finalize(stmt);
        db_close(db);
        return 1;
    }

    int level = sqlite3_column_int(stmt, 0);
    int completed = sqlite3_column_int(stmt, 1);

    sqlite3_finalize(stmt);

    // COMPLETED CHECK
    if (completed == 1) {

        db_close(db);

        execl("/opt/game/bin/player/game_complete",
              "game_complete", user, NULL);

        perror("exec game_complete");
        return 1;
    }

    // DISPLAY PREVIOUS LEVEL MESSAGE
    if (just_solved) {
        show_previous_level_message(db, level);
    }

    // GET MAXIMUM LEVEL
    int max = db_get_max_level(db);

    if (max < 0) {
        fprintf(stderr, "[ERROR] Unable to determine maximum level\n");
        db_close(db);
        return 1;
    }

    if (level > max) {

        db_close(db);

        execl("/opt/game/bin/player/game_complete",
              "game_complete", user, NULL);

        perror("exec game_complete");
        return 1;
    }

    // BUILD LEVEL SOURCE PATH
    int src_len = snprintf(src, sizeof(src),
                   "/opt/game/levels/level%d/", level);

    if (src_len < 0 || (size_t)src_len >= sizeof(src)) {
        fprintf(stderr, "[ERROR] Level path too long\n");
        db_close(db);
        return 1;
    }

    db_close(db);

    // VALIDATE SOURCE DIRECTORY BEFORE RSYNC
    struct stat st;

    if (lstat(src, &st) == -1 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "[ERROR] Level directory unavailable: %s\n", src);
        return 1;
    }

    // -------- SYNC LEVEL --------
    char *rsync_args[] = {
        RSYNC,
        "-rlptD",
        "--delete",
        "--no-links",
        "--exclude=hash",
        src,
        dst,
        NULL
    };

    if (run_command(rsync_args) != 0) {
        fprintf(stderr, "[ERROR] Level synchronization failed\n");
        return 1;
    }

    // -------- FIX OWNERSHIP --------
    char usergrp[128];
    int grp_len = snprintf(usergrp, sizeof(usergrp),
                   "%s:%s", user, user);

    if (grp_len < 0 || (size_t)grp_len >= sizeof(usergrp)) {
        fprintf(stderr, "[ERROR] Username too long\n");
        return 1;
    }

    char *chown_args[] = {
        CHOWN,
        "-R",
        "--",
        usergrp,
        dst,
        NULL
    };

    if (run_command(chown_args) != 0) {
        fprintf(stderr, "[ERROR] Ownership update failed\n");
        return 1;
    }

    // -------- FIX PERMISSIONS --------
    if (chmod(dst, 0700) == -1) {
        perror("chmod");
        return 1;
    }

    int scene_len = snprintf(scene, sizeof(scene), "%s/SCENE", dst);

    if (scene_len < 0 || (size_t)scene_len >= sizeof(scene)) {
        fprintf(stderr, "[ERROR] Scene path too long\n");
            return 1;
    }

    FILE *rf = fopen(scene, "r");

    if (rf) {
        char line[256];

        printf("\n");

        while (fgets(line, sizeof(line), rf)) {
            printf("%s", line);
        }

        printf("\n");

        fclose(rf);
    }

    return 0;
}
