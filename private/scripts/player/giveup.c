
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pwd.h>
#include <sys/types.h>
#include <ctype.h>
#include "db.h"

#define RED   "\033[31m"
#define RESET "\033[0m"
#define BOLD  "\033[1m"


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


void print_hint(const char *hint) {
    print_interpreted(hint);
    putchar('\n');
}


// ROLLBACK AND CLOSE
void abort_transaction(sqlite3 *db) {
    sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
    db_close(db);
}


int main() {

    // IDENTIFY REAL USER
    const char *user = get_current_user();

    if (!user) {
        fprintf(stderr, "[ERROR] Unable to identify current user\n");
        return 1;
    }

    // CONFIRM GIVEUP
    char input[16];

    printf(RED BOLD "\nAre you sure you want to run this? (y/n): " RESET);
    fflush(stdout);

    if (!fgets(input, sizeof(input), stdin)) {
        fprintf(stderr, "[ERROR] Failed to read input\n");
        return 1;
    }

    char choice = '\0';

    for (int i = 0; input[i] != '\0'; i++) {
        if (!isspace((unsigned char)input[i])) {
            choice = input[i];
            break;
        }
    }

    if (choice == 'n' || choice == 'N') {
        printf("Aborted\n");
        return 0;
    }

    if (choice != 'y' && choice != 'Y') {
        printf("No valid input found. Aborting.\n");
        return 1;
    }

    // OPEN DATABASE
    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[ERROR] Database connection failed\n");
        return 1;
    }

    // START TRANSACTION
    if (sqlite3_exec(db, "BEGIN IMMEDIATE;", NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Unable to start transaction: %s\n",
                sqlite3_errmsg(db));
        db_close(db);
        return 1;
    }

    // GET CURRENT LEVEL
    int level = db_get_level(db, user);

    if (level < 0) {
        fprintf(stderr, "[ERROR] Unable to retrieve player level\n");
        abort_transaction(db);
        return 1;
    }

    // CHECK COMPLETION STATUS
    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT completed FROM progress WHERE username=?"
    );

    if (!stmt) {
        abort_transaction(db);
        return 1;
    }

    if (sqlite3_bind_text(stmt, 1, user, -1, SQLITE_TRANSIENT) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Failed to bind username\n");
        sqlite3_finalize(stmt);
        abort_transaction(db);
        return 1;
    }

    int rc = db_step(stmt);

    if (rc != SQLITE_ROW) {
        fprintf(stderr, "[ERROR] Unable to retrieve completion status\n");
        sqlite3_finalize(stmt);
        abort_transaction(db);
        return 1;
    }

    int completed = sqlite3_column_int(stmt, 0);

    sqlite3_finalize(stmt);

    if (completed == 1) {
        printf("[INFO] You have already completed the game.\n");
        abort_transaction(db);
        return 0;
    }

    // GET LEVEL NAME
    const char *level_name = db_get_level_name(db, level);

    // GET FINAL HINT
    const char *hint = db_get_final_hint(db, level);

    // MARK GIVEUP
    if (db_set_giveup(db, user) != 0) {
        fprintf(stderr, "[ERROR] Failed to update giveup status\n");
        abort_transaction(db);
        return 1;
    }

    // LOG SUBMISSION
    if (db_insert_submission(db, user, level, 1, 0) != 0) {
        fprintf(stderr, "[ERROR] Failed to record giveup submission\n");
        abort_transaction(db);
        return 1;
    }

    // COMMIT TRANSACTION
    if (sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Transaction commit failed: %s\n",
                sqlite3_errmsg(db));
        abort_transaction(db);
        return 1;
    }

    db_close(db);

    // DISPLAY RESULT AFTER SUCCESSFUL COMMIT
    printf("\n========================================\n");
    printf(" GIVEUP ACTIVATED\n");
    printf("========================================\n");

    printf("Level  : %d\n", level);
    printf("Island : %s\n", level_name ? level_name : "Unknown");

    printf("----------------------------------------\n");

    if (hint && strlen(hint) > 0) {
        print_hint(hint);
    } else {
        printf("No hint available for this level.\n");
    }

    printf("----------------------------------------\n");

    printf(RED "You will receive 0 points for this level\n" RESET);

    printf("========================================\n\n");

    return 0;
}
