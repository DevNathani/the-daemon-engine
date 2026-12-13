
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <pwd.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>

#include "l13_cleanup.h"

#define GAME_UID_MIN 1000

/* ---------------------------------------------------------
   Validate username
   --------------------------------------------------------- */

int valid_username(const char *user) {

    if (!user || !*user || strlen(user) > 32)
        return 0;

    if (!isalpha((unsigned char)user[0]) &&
        user[0] != '_')
        return 0;

    for (const char *p = user; *p; p++) {

        if (!isalnum((unsigned char)*p) &&
            *p != '_' && *p != '-')
            return 0;
    }

    return 1;
}

/* ---------------------------------------------------------
   Execute command without shell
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
   Delete Linux system account
   --------------------------------------------------------- */

int delete_system_user(const char *user) {

    struct passwd *pw = getpwnam(user);

    if (!pw) {
        printf("[=] System user not found: %s\n", user);
        return 0;
    }

    /* Protect system accounts. */

    if (pw->pw_uid < GAME_UID_MIN) {

        fprintf(stderr,
            "[!] Refusing to delete system account: %s (UID %u)\n",
            user, (unsigned int)pw->pw_uid);

        return -1;
    }

    /* Verify expected player home directory. */

    char expected_home[256];

    int n = snprintf(
        expected_home,
        sizeof(expected_home),
        "/home/%s",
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

    printf("[+] Deleting Linux account: %s\n", user);

    cleanup_player_level13(user);

    char *args[] = {
        "userdel",
        "-r",
        (char *)user,
        NULL
    };

    if (run_command(args) != 0) {

        fprintf(stderr,
            "[!] Failed to delete Linux account: %s\n",
            user);

        return -1;
    }

    printf("[✓] Linux account and home directory deleted.\n");

    return 0;
}

/* ---------------------------------------------------------
   Main
   --------------------------------------------------------- */

int main(int argc, char **argv) {

    if (geteuid() != 0) {

        fprintf(stderr,
            "[!] This script must run as root.\n");

        return 1;
    }

    if (argc != 2) {

        printf("Usage: %s <username>\n", argv[0]);
        return 1;
    }

    const char *user = argv[1];

    if (!valid_username(user)) {

        printf("[!] Invalid username\n");
        return 1;
    }

    printf("\n[!] Removing Linux account: %s\n", user);

    printf("[+] SQLite player records will be preserved.\n\n");

    if (delete_system_user(user) != 0)
        return 1;

    printf("\n====================================\n");
    printf("       PLAYER REMOVAL SUMMARY\n");
    printf("====================================\n");

    printf("Username          : %s\n", user);
    printf("Linux Account     : Removed\n");
    printf("Home Directory    : Removed (if userdel -r succeeds)\n");
    printf("Database Records  : Preserved\n");

    printf("====================================\n");

    return 0;
}
