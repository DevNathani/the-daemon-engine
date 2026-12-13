
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <pwd.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>

#define CHECK "/opt/game/bin/player/check_and_advance"
#define LOAD  "/opt/game/bin/player/load_level"
#define MAXP 256


char* trim(char *str) {
    char *end;

    while (isspace((unsigned char)*str))
        str++;

    if (*str == '\0')
        return str;

    end = str + strlen(str) - 1;

    while (end > str && isspace((unsigned char)*end))
        end--;

    *(end + 1) = '\0';

    return str;
}


// Write all bytes, handling interrupted or partial writes
int write_all(int fd, const char *buffer, size_t length) {
    size_t written = 0;

    while (written < length) {
        ssize_t n = write(fd, buffer + written, length - written);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }

        written += n;
    }

    return 0;
}


int main() {

    // Ignore SIGPIPE if child exits before reading input
    signal(SIGPIPE, SIG_IGN);

    // Identify user using real UID
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name) {
        fprintf(stderr, "[ERROR] Unable to determine user\n");
        return 1;
    }

    const char *user = pw->pw_name;

    // Read password/key
    char pass[MAXP];

    printf("Enter Key: ");
    fflush(stdout);

    if (!fgets(pass, sizeof(pass), stdin)) {
        fprintf(stderr, "[ERROR] Failed to read key\n");
        return 1;
    }

    // Reject input that exceeds the buffer
    if (!strchr(pass, '\n') && !feof(stdin)) {
        int ch;

        while ((ch = getchar()) != '\n' && ch != EOF);

        fprintf(stderr, "[ERROR] Key is too long\n");
        return 1;
    }

    pass[strcspn(pass, "\n")] = '\0';

    char *clean = trim(pass);

    if (*clean == '\0') {
        fprintf(stderr, "[ERROR] Empty key\n");
        return 1;
    }

    // Create pipe
    int fd[2];

    if (pipe(fd) == -1) {
        perror("pipe");
        return 1;
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        close(fd[0]);
        close(fd[1]);
        return 1;
    }

    // CHILD: execute check_and_advance
    if (pid == 0) {

        close(fd[1]);

        if (dup2(fd[0], STDIN_FILENO) == -1) {
            perror("dup2");
            _exit(1);
        }

        close(fd[0]);

        execl(CHECK, "check_and_advance", user, NULL);

        perror("exec check_and_advance");
        _exit(1);
    }

    // PARENT: send key through pipe
    close(fd[0]);

    size_t len = strlen(clean);

    int write_status = write_all(fd[1], clean, len);

    if (write_status == 0)
        write_status = write_all(fd[1], "\n", 1);

    close(fd[1]);

    if (write_status == -1)
        perror("write");

    int status;

    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return 1;
        }
    }

    if (write_status == -1)
        return 1;

    // Handle check_and_advance result
    if (!WIFEXITED(status)) {
        fprintf(stderr, "[ERROR] Key validation process terminated unexpectedly\n");
        return 1;
    }

    int result = WEXITSTATUS(status);

    // Wrong key
    if (result == 2) {
        printf("Wrong key\n");
        return 1;
    }

    // Internal/database error
    if (result == 1) {
        fprintf(stderr, "[ERROR] Unable to process submission\n");
        return 1;
    }

    // Game already completed
    if (result == 3) {
        printf("Congratulations! You have already completed the game.\n");
        return 0;
    }

    // Unexpected exit code
    if (result != 0) {
        fprintf(stderr, "[ERROR] Unexpected validation result: %d\n", result);
        return 1;
    }

    // SUCCESS: load next level
    pid_t load_pid = fork();

    if (load_pid < 0) {
        perror("fork load_level");
        return 1;
    }

    if (load_pid == 0) {
        execl(LOAD, "load_level", user, "1", NULL);

        perror("exec load_level");
        _exit(1);
    }

    int load_status;

    while (waitpid(load_pid, &load_status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid load_level");
            return 1;
        }
    }

    if (!WIFEXITED(load_status) || WEXITSTATUS(load_status) != 0) {
        fprintf(stderr, "[ERROR] Failed to load next level\n");
        return 1;
    }

    return 0;
}
