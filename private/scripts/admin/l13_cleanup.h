#ifndef L13_CLEANUP_H
#define L13_CLEANUP_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int l13_run_quiet(char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0)
        return -1;

    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                close(devnull);
        }
        execv(argv[0], argv);
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR)
            return -1;
    }

    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int l13_is_cron_line(const char *line) {
    static const char *const markers[] = {
        "harbour_keeper",
        "tide_ledger.txt",
        "headland_beacon_check",
        "dock_ship_count",
        "ROYAL HARBOUR OF ITHACA",
        "Signed by Antinous & Eurymachus",
        "Station: Watch Post",
        "Never leave the post unguarded",
        "replace it immediately so the harbour seal",
        "Dawn duty",
        "Hourly duty",
        "Night watch"
    };

    if (strncmp(line, "# ===", 5) == 0)
        return 1;

    for (size_t i = 0; i < sizeof(markers) / sizeof(markers[0]); i++) {
        if (strstr(line, markers[i]) != NULL)
            return 1;
    }
    return 0;
}

static int l13_has_cron_marker(const char *line) {
    return strstr(line, "harbour_keeper") != NULL ||
           strstr(line, "tide_ledger.txt") != NULL ||
           strstr(line, "headland_beacon_check") != NULL ||
           strstr(line, "dock_ship_count") != NULL;
}

static void l13_cleanup_crontab(const char *username) {
    char spool_path[PATH_MAX];
    int n = snprintf(spool_path, sizeof(spool_path), "/var/spool/cron/%s", username);
    if (n <= 0 || (size_t)n >= sizeof(spool_path))
        return;

    struct stat st;
    if (lstat(spool_path, &st) != 0)
        return;

    int pipefd[2];
    if (pipe(pipefd) == -1)
        return;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return;
    }

    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                close(devnull);
        }
        close(pipefd[1]);
        execl("/usr/bin/crontab", "crontab", "-u", username, "-l", (char *)NULL);
        _exit(127);
    }

    close(pipefd[1]);
    size_t cap = 4096;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        close(pipefd[0]);
        waitpid(pid, NULL, 0);
        return;
    }

    for (;;) {
        if (len + 1024 >= cap) {
            if (cap >= 1024 * 1024)
                break;
            cap *= 2;
            char *nbuf = realloc(buf, cap);
            if (!nbuf)
                break;
            buf = nbuf;
        }
        ssize_t r = read(pipefd[0], buf + len, cap - len - 1);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0)
            break;
        len += (size_t)r;
    }
    close(pipefd[0]);
    buf[len] = '\0';

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            free(buf);
            return;
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        free(buf);
        return;
    }

    char *filtered = malloc(len + 2);
    if (!filtered) {
        free(buf);
        return;
    }
    size_t flen = 0;
    int found_l13 = 0;

    char *cursor = buf;
    while (*cursor != '\0') {
        char *nl = strchr(cursor, '\n');
        size_t line_len = nl ? (size_t)(nl - cursor) : strlen(cursor);
        char saved = cursor[line_len];
        cursor[line_len] = '\0';

        if (l13_has_cron_marker(cursor))
            found_l13 = 1;

        if (!l13_is_cron_line(cursor)) {
            memcpy(filtered + flen, cursor, line_len);
            flen += line_len;
            filtered[flen++] = '\n';
        }

        cursor[line_len] = saved;
        if (!nl)
            break;
        cursor = nl + 1;
    }
    filtered[flen] = '\0';
    free(buf);

    if (!found_l13) {
        free(filtered);
        return;
    }

    if (flen == 0) {
        char *rm_args[] = {"/usr/bin/crontab", "-u", (char *)username, "-r", NULL};
        l13_run_quiet(rm_args);
        free(filtered);
        return;
    }

    int wpipe[2];
    if (pipe(wpipe) == -1) {
        free(filtered);
        return;
    }

    pid_t wpid = fork();
    if (wpid < 0) {
        close(wpipe[0]);
        close(wpipe[1]);
        free(filtered);
        return;
    }

    if (wpid == 0) {
        close(wpipe[1]);
        dup2(wpipe[0], STDIN_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                close(devnull);
        }
        close(wpipe[0]);
        execl("/usr/bin/crontab", "crontab", "-u", username, "-", (char *)NULL);
        _exit(127);
    }

    close(wpipe[0]);
    size_t sent = 0;
    while (sent < flen) {
        ssize_t w = write(wpipe[1], filtered + sent, flen - sent);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (w == 0)
            break;
        sent += (size_t)w;
    }
    close(wpipe[1]);
    free(filtered);

    while (waitpid(wpid, &status, 0) == -1) {
        if (errno != EINTR)
            break;
    }
}

static void l13_unlink_prefixed(const char *dir_path, const char *p1, const char *p2) {
    DIR *d = opendir(dir_path);
    if (!d)
        return;

    size_t l1 = p1 ? strlen(p1) : 0;
    size_t l2 = p2 ? strlen(p2) : 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if ((p1 && strncmp(ent->d_name, p1, l1) == 0) ||
            (p2 && strncmp(ent->d_name, p2, l2) == 0)) {
            char full[PATH_MAX];
            int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
            if (n > 0 && (size_t)n < sizeof(full))
                unlink(full);
        }
    }
    closedir(d);
}

static void cleanup_player_level13(const char *username) {
    if (!username || !*username)
        return;

    struct passwd *pw = getpwnam(username);
    if (!pw || pw->pw_uid < 1000)
        return;

    char uid_str[32];
    snprintf(uid_str, sizeof(uid_str), "%lu", (unsigned long)pw->pw_uid);

    char *term_args[] = {
        "/usr/bin/pkill", "-TERM", "-u", uid_str, "-x", "ithaca_watch", NULL
    };
    l13_run_quiet(term_args);

    char *pgrep_args[] = {
        "/usr/bin/pgrep", "-r", "R,S,D,T", "-u", uid_str, "-x", "ithaca_watch", NULL
    };
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 50000000L };
    for (int i = 0; i < 10; i++) {
        if (l13_run_quiet(pgrep_args) != 0)
            break;
        nanosleep(&ts, NULL);
    }
    if (l13_run_quiet(pgrep_args) == 0) {
        char *kill_args[] = {
            "/usr/bin/pkill", "-KILL", "-u", uid_str, "-x", "ithaca_watch", NULL
        };
        l13_run_quiet(kill_args);
    }

    l13_cleanup_crontab(username);

    char p1[64], p2[64];
    snprintf(p1, sizeof(p1), "ithaca_seal_%s_", uid_str);
    snprintf(p2, sizeof(p2), "ithaca_lost_%s_", uid_str);
    l13_unlink_prefixed("/tmp", p1, p2);

    if (pw->pw_dir && pw->pw_dir[0] != '\0') {
        char state_dir[PATH_MAX];
        int n = snprintf(state_dir, sizeof(state_dir), "%s/.local/state", pw->pw_dir);
        if (n > 0 && (size_t)n < sizeof(state_dir))
            l13_unlink_prefixed(state_dir, "ithaca_", NULL);
    }
}

#endif

