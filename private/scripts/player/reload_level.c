#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define LOAD_LEVEL_BIN "/opt/game/bin/player/load_level"

static int run_command_status(char *const args[]) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        execv(args[0], args);
        perror(args[0]);
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return -1;
        }
    }

    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    return 1;
}

int main(void) {
    /* Get real user (reliable in non-TTY / non-SUID wrapper). */
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name) {
        fprintf(stderr, "reload_level: cannot determine user\n");
        return 1;
    }

    char *load_args[] = {LOAD_LEVEL_BIN, pw->pw_name, NULL};
    int rc = run_command_status(load_args);
    if (rc != 0)
        return rc < 0 ? 1 : rc;

    return 0;
}
