
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <pwd.h>
#include <grp.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "db.h"

#define HOME_BASE "/home"
#define GAME_GROUP "game"

typedef struct {
    int created;
    int existing;
    int failed;
    int initialized;
    int progress_failed;
} SyncStats;

/* ---------------------------------------------------------
   Validate Linux username
   --------------------------------------------------------- */

int valid_username(const char *user) {

    if (!user || !*user || strlen(user) > 32)
        return 0;

    if (!isalpha((unsigned char)user[0]) && user[0] != '_')
        return 0;

    for (const char *p = user; *p; p++) {
        if (!isalnum((unsigned char)*p) &&
            *p != '_' && *p != '-')
            return 0;
    }

    return 1;
}

/* ---------------------------------------------------------
   Validate password
   Plain-text storage is intentional.
   --------------------------------------------------------- */

int valid_password(const char *pass) {

    if (!pass || !*pass)
        return 0;

    if (strchr(pass, '\n') ||
        strchr(pass, '\r') ||
        strchr(pass, ':'))
        return 0;

    return 1;
}

/* ---------------------------------------------------------
   Execute command without shell interpretation
   --------------------------------------------------------- */

int run_command(char *const argv[]) {

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        execvp(argv[0], argv);
        perror(argv[0]);
        _exit(127);
    }

    int status;

    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }

    return WIFEXITED(status) && WEXITSTATUS(status) == 0
        ? 0 : -1;
}

/* ---------------------------------------------------------
   Set password using pipe + chpasswd
   No shell interpolation.
   --------------------------------------------------------- */

int set_password(const char *user, const char *pass) {

    int pipefd[2];

    if (pipe(pipefd) == -1) {
        perror("pipe");
        return -1;
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {

        close(pipefd[1]);

        if (dup2(pipefd[0], STDIN_FILENO) == -1)
            _exit(126);

        close(pipefd[0]);

        execlp("chpasswd", "chpasswd", (char *)NULL);

        perror("chpasswd");
        _exit(127);
    }

    close(pipefd[0]);

    size_t user_len = strlen(user);
    size_t pass_len = strlen(pass);

    size_t len = user_len + pass_len + 3;

    char *input = malloc(len);

    if (!input) {
        close(pipefd[1]);
        waitpid(pid, NULL, 0);
        return -1;
    }

    snprintf(input, len, "%s:%s\n", user, pass);

    size_t written = 0;
    int write_error = 0;

    while (written < len - 1) {

        ssize_t n = write(
            pipefd[1],
            input + written,
            len - 1 - written
        );

        if (n < 0) {

            if (errno == EINTR)
                continue;

            write_error = 1;
            break;
        }

        if (n == 0) {
            write_error = 1;
            break;
        }

        written += (size_t)n;
    }

    free(input);
    close(pipefd[1]);

    int status;

    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }

    if (write_error ||
        !WIFEXITED(status) ||
        WEXITSTATUS(status) != 0)
        return -1;

    return 0;
}

/* ---------------------------------------------------------
   Reconcile player home directory
   --------------------------------------------------------- */

int reconcile_home(const char *user, const struct passwd *pw) {

    char expected_home[256];

    int n = snprintf(
        expected_home,
        sizeof(expected_home),
        HOME_BASE "/%s",
        user
    );

    if (n < 0 || (size_t)n >= sizeof(expected_home))
        return -1;

    if (strcmp(pw->pw_dir, expected_home) != 0) {

        fprintf(stderr,
            "[!] Unexpected home directory for %s: %s\n",
            user, pw->pw_dir);

        return -1;
    }

    struct stat st;

    if (lstat(expected_home, &st) == -1) {

        if (errno != ENOENT) {
            perror("lstat");
            return -1;
        }

        if (mkdir(expected_home, 0700) == -1) {
            perror("mkdir");
            return -1;
        }

    } else if (!S_ISDIR(st.st_mode)) {

        fprintf(stderr,
            "[!] Home path is not a real directory: %s\n",
            expected_home);

        return -1;
    }

    if (chown(expected_home, pw->pw_uid, pw->pw_gid) == -1) {
        perror("chown");
        return -1;
    }

    if (chmod(expected_home, 0700) == -1) {
        perror("chmod");
        return -1;
    }

    return 0;
}

/* ---------------------------------------------------------
   Reconcile Linux system account
   --------------------------------------------------------- */

int reconcile_player(const char *user, const char *pass) {

    if (!valid_username(user)) {
        fprintf(stderr, "[!] Invalid username\n");
        return -1;
    }

    if (!valid_password(pass)) {
        fprintf(stderr,
            "[!] Invalid password format for %s\n",
            user);
        return -1;
    }

    struct passwd *pw = getpwnam(user);

    int newly_created = 0;

    /* Create account if missing. */

    if (!pw) {

        printf("[+] Creating system user: %s\n", user);

        char *args[] = {
            "useradd",
            "-m",
            user,
            NULL
        };

        if (run_command(args) != 0) {
            fprintf(stderr, "[!] useradd failed: %s\n", user);
            return -1;
        }

        newly_created = 1;

    } else {

        printf("[=] Existing user found: %s\n", user);
    }

    /* Refresh account information. */

    pw = getpwnam(user);

    if (!pw) {
        fprintf(stderr,
            "[!] Cannot retrieve account: %s\n",
            user);
        return -1;
    }

    /* Never modify privileged/system accounts. */

    if (pw->pw_uid < 1000) {

        fprintf(stderr,
            "[!] Refusing to modify system account: %s (UID %u)\n",
            user, (unsigned int)pw->pw_uid);

        return -1;
    }

    /* Synchronize password. */

    printf("[+] Synchronizing password: %s\n", user);

    if (set_password(user, pass) != 0) {

        fprintf(stderr,
            "[!] Password update failed: %s\n",
            user);

        return -1;
    }

    /* Ensure membership in game group. */

    char *group_args[] = {
        "usermod",
        "-aG",
        GAME_GROUP,
        (char *)user,
        NULL
    };

    if (run_command(group_args) != 0) {

        fprintf(stderr,
            "[!] Group assignment failed: %s\n",
            user);

        return -1;
    }

    /* Refresh account information. */

    pw = getpwnam(user);

    if (!pw || reconcile_home(user, pw) != 0) {

        fprintf(stderr,
            "[!] Home reconciliation failed: %s\n",
            user);

        return -1;
    }

    if (newly_created)
        printf("[✓] Created and reconciled: %s\n\n", user);
    else
        printf("[✓] Existing account reconciled: %s\n\n", user);

    return newly_created ? 1 : 0;
}

/* ---------------------------------------------------------
   Initialize progress if missing
   --------------------------------------------------------- */

int ensure_progress(sqlite3 *db, const char *user) {

    sqlite3_stmt *stmt = db_prepare(
        db,
        "INSERT OR IGNORE INTO progress "
        "(username, level, score, completed, gaveup, last_updated) "
        "VALUES (?, 0, 0, 0, 0, strftime('%s','now'))"
    );

    if (!stmt)
        return -1;

    if (sqlite3_bind_text(
            stmt, 1, user, -1, SQLITE_TRANSIENT
        ) != SQLITE_OK) {

        sqlite3_finalize(stmt);
        return -1;
    }

    int rc = db_step(stmt);
    int changes = sqlite3_changes(db);

    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE)
        return -1;

    return changes;
}

/* ---------------------------------------------------------
   Main
   --------------------------------------------------------- */

int main(void) {

    if (geteuid() != 0) {

        fprintf(stderr,
            "[!] This script must run as root.\n");

        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    if (!getgrnam(GAME_GROUP)) {

        fprintf(stderr,
            "[!] Required group '%s' does not exist.\n",
            GAME_GROUP);

        return 1;
    }

    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[!] Database open failed.\n");
        return 1;
    }

    sqlite3_stmt *stmt = db_prepare(
        db,
        "SELECT username, password FROM players"
    );

    if (!stmt) {
        db_close(db);
        return 1;
    }

    SyncStats stats = {0};

    printf("\n[+] Starting player synchronization\n\n");

    int rc;

    while ((rc = db_step(stmt)) == SQLITE_ROW) {

        const unsigned char *username =
            sqlite3_column_text(stmt, 0);

        const unsigned char *password =
            sqlite3_column_text(stmt, 1);

        if (!username || !password) {

            printf("[!] Skipping invalid DB record.\n");
            stats.failed++;
            continue;
        }

        const char *user = (const char *)username;
        const char *pass = (const char *)password;

        /* Validate before either account or progress operations. */

        if (!valid_username(user) || !valid_password(pass)) {

            fprintf(stderr,
                "[!] Invalid player record: %s\n",
                user);

            stats.failed++;
            continue;
        }

        /* System account reconciliation. */

        int result = reconcile_player(user, pass);

        if (result == 1)
            stats.created++;
        else if (result == 0)
            stats.existing++;
        else
            stats.failed++;

        /* Progress initialization is independent. */

        int progress_result = ensure_progress(db, user);

        if (progress_result == 1) {

            printf("[+] Initialized progress: %s\n", user);
            stats.initialized++;

        } else if (progress_result < 0) {

            fprintf(stderr,
                "[!] Progress initialization failed: %s\n",
                user);

            stats.progress_failed++;
        }
    }

    if (rc != SQLITE_DONE) {

        fprintf(stderr,
            "[!] Player query failed: %s\n",
            sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    db_close(db);

    /* -----------------------------------------------------
       Summary
       ----------------------------------------------------- */

    printf("\n");
    printf("========================================\n");
    printf("       PLAYER SYNC SUMMARY\n");
    printf("========================================\n");

    printf("Created Users        : %d\n", stats.created);
    printf("Reconciled Users     : %d\n", stats.existing);
    printf("Failed Accounts      : %d\n", stats.failed);
    printf("Progress Initialized : %d\n", stats.initialized);
    printf("Progress Failures    : %d\n", stats.progress_failed);

    printf("========================================\n");

    return (stats.failed || stats.progress_failed ||
            rc != SQLITE_DONE) ? 1 : 0;
}
