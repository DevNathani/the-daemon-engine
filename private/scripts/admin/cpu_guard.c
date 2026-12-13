
#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <inttypes.h>
#include <limits.h>
#include <pwd.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* =========================================================
   THE DAEMON - CPU WATCHDOG
   C implementation using Linux /proc and pidfd
   No cgroups, no external monitoring commands
   ========================================================= */

#define CPU_THRESHOLD       15.0
#define MONITOR_INTERVAL    2
#define TERM_GRACE          3

#define GAME_GROUP          "game"
#define LOG_DIR             "/var/game/logs"
#define LOG_FILE            "/var/game/logs/cpu_guard.log"

#define MAX_COMMAND         256
#define MAX_USERNAME        64

#ifndef SYS_pidfd_open
#error "pidfd_open is not available for this architecture"
#endif

#ifndef SYS_pidfd_send_signal
#error "pidfd_send_signal is not available for this architecture"
#endif

static volatile sig_atomic_t running = 1;

static gid_t game_gid;
static long clock_ticks;

/* =========================================================
   PROCESS TRACKING
   ========================================================= */

typedef struct Process {
    pid_t pid;

    uint64_t start_time;
    uint64_t cpu_ticks;

    double last_sample;
    double term_time;

    bool term_sent;
    bool killed;
    bool seen;

    char username[MAX_USERNAME];
    char command[MAX_COMMAND];

    struct Process *next;

} Process;

typedef struct {
    uint64_t cpu_ticks;
    uint64_t start_time;

    char state;
    char command[MAX_COMMAND];

} ProcStat;

static Process *process_list = NULL;

/* =========================================================
   TIME UTILITIES
   ========================================================= */

static double monotonic_time(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0.0;

    return (double)ts.tv_sec +
           (double)ts.tv_nsec / 1000000000.0;
}

static void sleep_seconds(int seconds)
{
    struct timespec req = {
        .tv_sec = seconds,
        .tv_nsec = 0
    };

    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
        if (!running)
            break;
    }
}

/* =========================================================
   LOGGING
   ========================================================= */

static bool prepare_log(void)
{
    struct stat st;

    if (lstat(LOG_DIR, &st) == -1) {

        if (errno != ENOENT || mkdir(LOG_DIR, 0700) == -1) {
            perror("[ERROR] Cannot create log directory");
            return false;
        }

        if (lstat(LOG_DIR, &st) == -1)
            return false;
    }

    if (!S_ISDIR(st.st_mode) || st.st_uid != 0) {
        fprintf(stderr, "[ERROR] Unsafe log directory.\n");
        return false;
    }

    if (chmod(LOG_DIR, 0700) == -1) {
        perror("[ERROR] Cannot secure log directory");
        return false;
    }

    int fd = open(
        LOG_FILE,
        O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW,
        0600
    );

    if (fd == -1) {
        perror("[ERROR] Cannot open log file");
        return false;
    }

    bool valid = false;

    if (fstat(fd, &st) == 0 &&
        S_ISREG(st.st_mode) &&
        st.st_uid == 0) {

        if (fchmod(fd, 0600) == 0)
            valid = true;
    }

    close(fd);

    if (!valid)
        fprintf(stderr, "[ERROR] Unsafe log file.\n");

    return valid;
}

static void log_event(const char *message)
{
    char timestamp[32];
    char buffer[1024];

    time_t now = time(NULL);
    struct tm tm_now;

    if (!localtime_r(&now, &tm_now))
        return;

    strftime(
        timestamp,
        sizeof(timestamp),
        "%Y-%m-%d %H:%M:%S",
        &tm_now
    );

    int length = snprintf(
        buffer,
        sizeof(buffer),
        "[%s] %s\n",
        timestamp,
        message
    );

    if (length <= 0 || (size_t)length >= sizeof(buffer))
        return;

    int fd = open(
        LOG_FILE,
        O_WRONLY | O_APPEND | O_CLOEXEC | O_NOFOLLOW
    );

    if (fd == -1) {
        fprintf(stderr, "[ERROR] Log open failed: %s\n",
                strerror(errno));
        return;
    }

    struct stat st;

    if (fstat(fd, &st) == -1 ||
        !S_ISREG(st.st_mode) ||
        st.st_uid != 0) {

        fprintf(stderr, "[ERROR] Unsafe log file.\n");
        close(fd);
        return;
    }

    ssize_t written = 0;

    while (written < length) {

        ssize_t n = write(
            fd,
            buffer + written,
            (size_t)(length - written)
        );

        if (n < 0) {
            if (errno == EINTR)
                continue;

            break;
        }

        if (n == 0)
            break;

        written += n;
    }

    close(fd);

    if (written != length) {
        fprintf(stderr, "[ERROR] Log write incomplete.\n");
        return;
    }

    printf("%s", buffer);
    fflush(stdout);
}

/* =========================================================
   USER VALIDATION
   ========================================================= */

static bool is_excluded_user(const char *username)
{
    return strcmp(username, "root") == 0 ||
           strcmp(username, "admin") == 0 ||
           strcmp(username, "netadmin") == 0;
}

/* =========================================================
   READ /proc/[PID]/stat
   ========================================================= */

static bool read_process_stat(pid_t pid, ProcStat *result)
{
    char path[128];

    snprintf(path, sizeof(path), "/proc/%d/stat", pid);

    FILE *fp = fopen(path, "r");

    if (!fp)
        return false;

    char *line = NULL;
    size_t capacity = 0;

    ssize_t length = getline(&line, &capacity, fp);

    fclose(fp);

    if (length <= 0) {
        free(line);
        return false;
    }

    char *left = strchr(line, '(');
    char *right = strrchr(line, ')');

    if (!left || !right || right <= left) {
        free(line);
        return false;
    }

    size_t command_length = (size_t)(right - left - 1);

    if (command_length >= sizeof(result->command))
        command_length = sizeof(result->command) - 1;

    memcpy(result->command, left + 1, command_length);
    result->command[command_length] = '\0';

    char *saveptr = NULL;

    char *token = strtok_r(
        right + 1,
        " \t\n",
        &saveptr
    );

    unsigned int field = 3;

    uint64_t utime = 0;
    uint64_t stime = 0;

    bool got_utime = false;
    bool got_stime = false;
    bool got_start = false;

    while (token) {

        if (field == 3) {
            result->state = token[0];
        }

        else if (field == 14) {
            utime = strtoull(token, NULL, 10);
            got_utime = true;
        }

        else if (field == 15) {
            stime = strtoull(token, NULL, 10);
            got_stime = true;
        }

        else if (field == 22) {
            result->start_time = strtoull(token, NULL, 10);
            got_start = true;
            break;
        }

        field++;

        token = strtok_r(NULL, " \t\n", &saveptr);
    }

    free(line);

    if (!got_utime || !got_stime || !got_start)
        return false;

    result->cpu_ticks = utime + stime;

    return true;
}

/* =========================================================
   CHECK GAME GROUP MEMBERSHIP

   Uses actual process credentials from /proc/[PID]/status.
   ========================================================= */

static bool process_belongs_to_game(
    pid_t pid,
    char *username,
    size_t username_size
)
{
    char path[128];

    snprintf(path, sizeof(path), "/proc/%d/status", pid);

    FILE *fp = fopen(path, "r");

    if (!fp)
        return false;

    uid_t effective_uid = (uid_t)-1;
    gid_t effective_gid = (gid_t)-1;

    bool found_uid = false;
    bool found_gid = false;
    bool found_game_group = false;

    char *line = NULL;
    size_t capacity = 0;

    while (getline(&line, &capacity, fp) != -1) {

        if (strncmp(line, "Uid:", 4) == 0) {

            unsigned long real_uid;
            unsigned long effective;

            if (sscanf(line + 4, "%lu %lu",
                       &real_uid, &effective) == 2) {

                effective_uid = (uid_t)effective;
                found_uid = true;
            }
        }

        else if (strncmp(line, "Gid:", 4) == 0) {

            unsigned long real_gid;
            unsigned long effective;

            if (sscanf(line + 4, "%lu %lu",
                       &real_gid, &effective) == 2) {

                effective_gid = (gid_t)effective;
                found_gid = true;
            }
        }

        else if (strncmp(line, "Groups:", 7) == 0) {

            char *ptr = line + 7;

            while (*ptr) {

                char *end;

                unsigned long group = strtoul(ptr, &end, 10);

                if (end == ptr)
                    break;

                if ((gid_t)group == game_gid)
                    found_game_group = true;

                ptr = end;
            }
        }
    }

    free(line);
    fclose(fp);

    if (!found_uid || !found_gid)
        return false;

    struct passwd *pw = getpwuid(effective_uid);

    if (!pw)
        return false;

    snprintf(username, username_size, "%s", pw->pw_name);

    if (is_excluded_user(username))
        return false;

    if (effective_gid == game_gid)
        found_game_group = true;

    return found_game_group;
}

/* =========================================================
   PROCESS IDENTITY VALIDATION
   ========================================================= */

static bool process_identity_matches(const Process *process)
{
    ProcStat current;

    if (!read_process_stat(process->pid, &current))
        return false;

    if (current.start_time != process->start_time)
        return false;

    if (current.state == 'Z' || current.state == 'X')
        return false;

    char username[MAX_USERNAME];

    if (!process_belongs_to_game(
            process->pid,
            username,
            sizeof(username))) {
        return false;
    }

    return strcmp(username, process->username) == 0;
}

/* =========================================================
   PIDFD SIGNALING

   pidfd identifies a specific process instance.
   This reduces PID reuse races during signaling.
   ========================================================= */

static int signal_verified_process(
    const Process *process,
    int signal_number
)
{
    int pidfd = (int)syscall(
        SYS_pidfd_open,
        process->pid,
        0
    );

    if (pidfd == -1)
        return -1;

    if (!process_identity_matches(process)) {
        close(pidfd);
        errno = ESRCH;
        return -1;
    }

    int result = (int)syscall(
        SYS_pidfd_send_signal,
        pidfd,
        signal_number,
        NULL,
        0
    );

    int saved_errno = errno;

    close(pidfd);

    errno = saved_errno;

    return result;
}

/* =========================================================
   PROCESS LIST MANAGEMENT
   ========================================================= */

static Process *find_process(pid_t pid)
{
    Process *current = process_list;

    while (current) {

        if (current->pid == pid)
            return current;

        current = current->next;
    }

    return NULL;
}

static Process *add_process(
    pid_t pid,
    const ProcStat *stat,
    const char *username,
    double now
)
{
    Process *process = calloc(1, sizeof(Process));

    if (!process)
        return NULL;

    process->pid = pid;
    process->start_time = stat->start_time;
    process->cpu_ticks = stat->cpu_ticks;
    process->last_sample = now;

    snprintf(
        process->username,
        sizeof(process->username),
        "%s",
        username
    );

    snprintf(
        process->command,
        sizeof(process->command),
        "%s",
        stat->command
    );

    process->next = process_list;
    process_list = process;

    return process;
}

static void remove_process(pid_t pid)
{
    Process **current = &process_list;

    while (*current) {

        if ((*current)->pid == pid) {

            Process *old = *current;

            *current = old->next;

            free(old);

            return;
        }

        current = &(*current)->next;
    }
}

/* =========================================================
   PROCESS TERMINATION
   ========================================================= */

static void enforce_process(
    Process *process,
    double cpu,
    double now
)
{
    char message[512];

    /* Already terminated gracefully.
       Do not reset the timer when CPU usage drops. */

    if (process->term_sent) {

        if (process->killed)
            return;

        if (now - process->term_time >= TERM_GRACE) {

            if (signal_verified_process(process, SIGKILL) == 0) {

                snprintf(
                    message,
                    sizeof(message),
                    "[KILL] USER=%s PID=%d CMD=%s CPU=%.2f%%",
                    process->username,
                    process->pid,
                    process->command,
                    cpu
                );

                log_event(message);

            }
            else if (errno == ESRCH) {
                process->killed = true;
                return;
            }
            else {

                snprintf(
                    message,
                    sizeof(message),
                    "[ERROR] SIGKILL failed USER=%s PID=%d ERROR=%s",
                    process->username,
                    process->pid,
                    strerror(errno)
                );

                log_event(message);
            }

            process->killed = true;
        }

        return;
    }

    if (cpu <= CPU_THRESHOLD)
        return;

    if (signal_verified_process(process, SIGTERM) == 0) {

        process->term_sent = true;
        process->term_time = now;

        snprintf(
            message,
            sizeof(message),
            "[TERM] USER=%s PID=%d CMD=%s CPU=%.2f%%",
            process->username,
            process->pid,
            process->command,
            cpu
        );

        log_event(message);
    }
    else if (errno != ESRCH) {

        snprintf(
            message,
            sizeof(message),
            "[ERROR] SIGTERM failed USER=%s PID=%d ERROR=%s",
            process->username,
            process->pid,
            strerror(errno)
        );

        log_event(message);
    }
}

/* =========================================================
   MAIN MONITORING CYCLE
   ========================================================= */

static void monitor_processes(void)
{
    DIR *proc = opendir("/proc");

    if (!proc) {
        log_event("[ERROR] Cannot open /proc");
        return;
    }

    Process *current = process_list;

    while (current) {
        current->seen = false;
        current = current->next;
    }

    double now = monotonic_time();

    struct dirent *entry;

    while ((entry = readdir(proc)) != NULL) {

        char *end;

        long value = strtol(entry->d_name, &end, 10);

        if (*entry->d_name == '\0' ||
            *end != '\0' ||
            value <= 0 ||
            value > INT_MAX) {
            continue;
        }

        pid_t pid = (pid_t)value;

        ProcStat stat;

        if (!read_process_stat(pid, &stat))
            continue;

        if (stat.state == 'Z' || stat.state == 'X') {
            remove_process(pid);
            continue;
        }

        char username[MAX_USERNAME];

        if (!process_belongs_to_game(
                pid,
                username,
                sizeof(username))) {

            remove_process(pid);
            continue;
        }

        Process *process = find_process(pid);

        /* Detect PID reuse. */

        if (process &&
            process->start_time != stat.start_time) {

            remove_process(pid);
            process = NULL;
        }

        if (!process) {

            process = add_process(
                pid,
                &stat,
                username,
                now
            );

            if (!process)
                continue;
        }

        process->seen = true;

        snprintf(
            process->username,
            sizeof(process->username),
            "%s",
            username
        );

        snprintf(
            process->command,
            sizeof(process->command),
            "%s",
            stat.command
        );

        double elapsed = now - process->last_sample;

        if (elapsed <= 0.0)
            continue;

        uint64_t delta_ticks = 0;

        if (stat.cpu_ticks >= process->cpu_ticks) {
            delta_ticks = stat.cpu_ticks - process->cpu_ticks;
        }

        double cpu = (
            (double)delta_ticks /
            ((double)clock_ticks * elapsed)
        ) * 100.0;

        process->cpu_ticks = stat.cpu_ticks;
        process->last_sample = now;

        enforce_process(process, cpu, now);
    }

    closedir(proc);

    /* Remove processes no longer present in /proc. */

    Process **current_ptr = &process_list;

    while (*current_ptr) {

        if (!(*current_ptr)->seen) {

            Process *old = *current_ptr;

            *current_ptr = old->next;

            free(old);

        } else {
            current_ptr = &(*current_ptr)->next;
        }
    }
}

/* =========================================================
   SIGNAL HANDLING
   ========================================================= */

static void handle_signal(int signal_number)
{
    (void)signal_number;
    running = 0;
}

/* =========================================================
   CLEANUP
   ========================================================= */

static void cleanup(void)
{
    while (process_list) {

        Process *next = process_list->next;

        free(process_list);

        process_list = next;
    }
}

/* =========================================================
   MAIN
   ========================================================= */

int main(void)
{
    if (geteuid() != 0) {

        fprintf(
            stderr,
            "[ERROR] CPU watchdog must run as root.\n"
        );

        return EXIT_FAILURE;
    }

    umask(0077);

    /* Ignore broken stdout pipes. */

    signal(SIGPIPE, SIG_IGN);

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    struct group *game = getgrnam(GAME_GROUP);

    if (!game) {

        fprintf(
            stderr,
            "[ERROR] Group '%s' does not exist.\n",
            GAME_GROUP
        );

        return EXIT_FAILURE;
    }

    game_gid = game->gr_gid;

    clock_ticks = sysconf(_SC_CLK_TCK);

    if (clock_ticks <= 0) {

        fprintf(
            stderr,
            "[ERROR] Cannot determine system clock ticks.\n"
        );

        return EXIT_FAILURE;
    }

    if (!prepare_log())
        return EXIT_FAILURE;

    log_event(
        "[INFO] C CPU Watchdog started "
        "(threshold=15%, interval=2s)"
    );

    while (running) {

        monitor_processes();

        sleep_seconds(MONITOR_INTERVAL);
    }

    log_event("[INFO] CPU Watchdog stopped");

    cleanup();

    return EXIT_SUCCESS;
}
