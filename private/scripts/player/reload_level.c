#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define LOAD_LEVEL_BIN "/opt/game/bin/player/load_level"
#define GET_LEVEL_BIN  "/opt/game/bin/utils/get_level"
#define L13_SESSION_SH "/etc/game/level13_session.sh"
#define BASH_BIN       "/usr/bin/bash"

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

static int query_player_level(void) {
    int pipefd[2];
    if (pipe(pipefd) == -1)
        return -1;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) == -1)
            _exit(127);
        close(pipefd[1]);
        execl(GET_LEVEL_BIN, "get_level", (char *)NULL);
        _exit(127);
    }

    close(pipefd[1]);
    char buf[64];
    size_t pos = 0;
    while (pos < sizeof(buf) - 1) {
        ssize_t n = read(pipefd[0], buf + pos, sizeof(buf) - 1 - pos);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            break;
        pos += (size_t)n;
    }
    close(pipefd[0]);
    buf[pos] = '\0';

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR)
            return -1;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return -1;

    char *end = NULL;
    errno = 0;
    long lvl = strtol(buf, &end, 10);
    if (errno != 0 || end == buf || (*end != '\0' && *end != '\n'))
        return -1;

    return (int)lvl;
}

int main(void) {
    /* Get real user (reliable in non-TTY / non-SUID wrapper). */
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name) {
        fprintf(stderr, "reload_level: cannot determine user\n");
        return 1;
    }

    const char *user = pw->pw_name;
    char home_dir[PATH_MAX];
    int has_home = 0;
    if (pw->pw_dir && pw->pw_dir[0] != '\0') {
        int n = snprintf(home_dir, sizeof(home_dir), "%s", pw->pw_dir);
        has_home = (n > 0 && (size_t)n < sizeof(home_dir));
    }

    int level = query_player_level();
    int has_l13_script = (level == 13 && access(L13_SESSION_SH, R_OK | X_OK) == 0);

    if (has_l13_script) {
        char *cleanup_args[] = {BASH_BIN, L13_SESSION_SH, "--cleanup", NULL};
        run_command_status(cleanup_args);
    }

    char *load_args[] = {LOAD_LEVEL_BIN, (char *)user, NULL};
    int rc = run_command_status(load_args);
    if (rc != 0)
        return rc < 0 ? 1 : rc;

    if (has_l13_script && has_home) {
        /* Switch out of any directory deleted by load_level rsync --delete. */
        if (chdir(home_dir) != 0) {
            if (chdir("/") != 0) {
                /* Best-effort directory recovery before session setup. */
            }
        }
        char *start_args[] = {BASH_BIN, L13_SESSION_SH, home_dir, NULL};
        run_command_status(start_args);
    }

    return 0;
}
