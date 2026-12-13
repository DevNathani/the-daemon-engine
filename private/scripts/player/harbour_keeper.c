#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

static const char *INIT_LEDGER_TEXT =
    "Night Watch Record \xe2\x80\x94 Ithacan Harbour:\n"
    "Berth 4 cleared for the black ship bound west at moonrise.\n"
    "Tide steady; lantern lit; keeper on duty.\n";

static const char *RESPAWN_LEDGER_TEXT =
    "Night Watch Record \xe2\x80\x94 Ithacan Harbour:\n"
    "Berth 4 cleared for the black ship bound west at moonrise.\n"
    "Nice try tossing this page into the sea\xe2\x80\x94"
    "did you really think one sweep of your hand would keep the post empty, beggar?\n"
    "Tide steady; lantern lit; keeper still on duty.\n";

static const char *get_home_dir(void) {
    const char *home = getenv("HOME");
    if (home && home[0] != '\0')
        return home;

    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_dir && pw->pw_dir[0] != '\0')
        return pw->pw_dir;

    return NULL;
}

static int is_dir(const char *path) {
    struct stat st;
    return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

static int read_state_file(const char *state_file, char *out, size_t out_sz) {
    int fd = open(state_file, O_RDONLY | O_NOFOLLOW);
    if (fd < 0)
        return 0;

    ssize_t n = read(fd, out, out_sz - 1);
    close(fd);
    if (n <= 0)
        return 0;

    out[n] = '\0';
    size_t len = (size_t)n;
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' ||
                       isspace((unsigned char)out[len - 1]))) {
        out[--len] = '\0';
    }
    return len > 0;
}

static int resolve_level_dir(const char *arg_dir, char *out, size_t out_sz) {
    if (arg_dir && arg_dir[0] != '\0') {
        int n = snprintf(out, out_sz, "%s", arg_dir);
        return (n > 0 && (size_t)n < out_sz);
    }

    const char *home = get_home_dir();
    const char *xdg = getenv("XDG_STATE_HOME");
    char state_file[PATH_MAX];
    int has_state_path = 0;

    if (xdg && xdg[0] != '\0') {
        int n = snprintf(state_file, sizeof(state_file), "%s/ithaca_watch_dir", xdg);
        has_state_path = (n > 0 && (size_t)n < sizeof(state_file));
    } else if (home) {
        int n = snprintf(state_file, sizeof(state_file),
                         "%s/.local/state/ithaca_watch_dir", home);
        has_state_path = (n > 0 && (size_t)n < sizeof(state_file));
    }

    if (has_state_path && read_state_file(state_file, out, out_sz)) {
        char post_dir[PATH_MAX];
        int n = snprintf(post_dir, sizeof(post_dir),
                         "%s/royal_harbour/watch_post", out);
        if (n > 0 && (size_t)n < sizeof(post_dir) && is_dir(post_dir))
            return 1;
    }

    if (!home)
        return 0;

    /* Container layout: level 13 files live directly in $HOME. */
    char candidate[PATH_MAX];
    int n = snprintf(candidate, sizeof(candidate),
                     "%s/royal_harbour/watch_post", home);
    if (n > 0 && (size_t)n < sizeof(candidate) && is_dir(candidate)) {
        n = snprintf(out, out_sz, "%s", home);
        return (n > 0 && (size_t)n < out_sz);
    }

    /* Dev layout fallback: $HOME/level-13-ithaca. */
    n = snprintf(candidate, sizeof(candidate),
                 "%s/level-13-ithaca/royal_harbour/watch_post", home);
    if (n > 0 && (size_t)n < sizeof(candidate) && is_dir(candidate)) {
        n = snprintf(out, out_sz, "%s/level-13-ithaca", home);
        return (n > 0 && (size_t)n < out_sz);
    }

    return 0;
}

static int write_all(int fd, const char *buf, size_t len) {
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, buf + written, len - written);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        written += (size_t)n;
    }
    return 0;
}

int main(int argc, char **argv) {
    int init_mode = 0;
    const char *dir_arg = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--init") == 0) {
            init_mode = 1;
        } else if (argv[i][0] == '-') {
            return 0;
        } else if (!dir_arg) {
            dir_arg = argv[i];
        }
    }

    char level_dir[PATH_MAX];
    if (!resolve_level_dir(dir_arg, level_dir, sizeof(level_dir)))
        return 0;

    char post_dir[PATH_MAX];
    int n = snprintf(post_dir, sizeof(post_dir),
                     "%s/royal_harbour/watch_post", level_dir);
    if (n <= 0 || (size_t)n >= sizeof(post_dir) || !is_dir(post_dir))
        return 0;

    char ledger[PATH_MAX];
    n = snprintf(ledger, sizeof(ledger), "%s/tide_ledger.txt", post_dir);
    if (n <= 0 || (size_t)n >= sizeof(ledger))
        return 0;

    struct stat st;
    if (lstat(ledger, &st) == 0 || errno != ENOENT)
        return 0;

    int fd = open(ledger, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd < 0)
        return 0;

    const char *content = init_mode ? INIT_LEDGER_TEXT : RESPAWN_LEDGER_TEXT;
    size_t len = strlen(content);
    if (write_all(fd, content, len) == 0)
        fchmod(fd, 0644);

    close(fd);
    return 0;
}

