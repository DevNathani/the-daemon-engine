
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <pwd.h>
#include <unistd.h>
#include <sqlite3.h>

#include "db.h"
#include "l13_cleanup.h"

static int valid_username(const char *username) {
    if (!username || !*username || strlen(username) > 32)
        return 0;

    for (const unsigned char *p = (const unsigned char *)username; *p; p++) {
        if (!isalnum(*p) && *p != '_' && *p != '-')
            return 0;
    }

    return 1;
}

static int valid_level(const char *value, int *level) {
    if (!value || !*value)
        return 0;

    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        if (!isdigit(*p))
            return 0;
    }

    char *end = NULL;
    long parsed = strtol(value, &end, 10);

    if (*end != '\0' || parsed < 0 || parsed > 2147483647L)
        return 0;

    *level = (int)parsed;
    return 1;
}

static int user_exists(const char *username) {
    struct passwd *pw = getpwnam(username);
    return pw != NULL;
}

static int level_exists(sqlite3 *db, int level) {
    sqlite3_stmt *stmt = db_prepare(
        db, "SELECT 1 FROM levels WHERE level = ?"
    );

    if (!stmt)
        return -1;

    if (sqlite3_bind_int(stmt, 1, level) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Level binding failed: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    int rc = db_step(stmt);
    int result = (rc == SQLITE_ROW) ? 1 :
                 (rc == SQLITE_DONE) ? 0 : -1;

    if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        fprintf(stderr, "[ERROR] Level lookup failed: %s\n",
                sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return result;
}

static int jump_player(sqlite3 *db, const char *username, int level) {
    if (sqlite3_exec(db, "BEGIN IMMEDIATE;", NULL, NULL, NULL)
        != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Transaction start failed: %s\n",
                sqlite3_errmsg(db));
        return -1;
    }

    sqlite3_stmt *stmt = db_prepare(
        db,
        "UPDATE progress "
        "SET level = ?, "
        "    gaveup = 0, "
        "    completed = 0, "
        "    last_updated = strftime('%s', 'now') "
        "WHERE username = ?"
    );

    if (!stmt) {
        goto rollback;
    }

    if (sqlite3_bind_int(stmt, 1, level) != SQLITE_OK ||
        sqlite3_bind_text(stmt, 2, username, -1, SQLITE_TRANSIENT)
            != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Parameter binding failed: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        goto rollback;
    }

    int rc = db_step(stmt);
    int changes = sqlite3_changes(db);

    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE || changes != 1) {
        fprintf(stderr,
                "[ERROR] Player progress update failed or record not found\n");
        goto rollback;
    }

    if (sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Commit failed: %s\n",
                sqlite3_errmsg(db));
        goto rollback;
    }

    return 0;

rollback:
    sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
    return -1;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr,
                "Usage: jump_player <username> <target_level>\n");
        return EXIT_FAILURE;
    }

    const char *username = argv[1];
    int target_level;

    if (!valid_username(username)) {
        fprintf(stderr, "[ERROR] Invalid username\n");
        return EXIT_FAILURE;
    }

    if (!valid_level(argv[2], &target_level)) {
        fprintf(stderr, "[ERROR] Invalid target level\n");
        return EXIT_FAILURE;
    }

    // Require root or admin account.
    if (geteuid() != 0) {
        fprintf(stderr, "[ERROR] Administrative privileges required\n");
        return EXIT_FAILURE;
    }

    if (!user_exists(username)) {
        fprintf(stderr, "[ERROR] Linux player does not exist: %s\n",
                username);
        return EXIT_FAILURE;
    }

    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[ERROR] Database connection failed\n");
        return EXIT_FAILURE;
    }

    int exists = level_exists(db, target_level);

    if (exists != 1) {
        fprintf(stderr, "[ERROR] Target level does not exist\n");
        db_close(db);
        return EXIT_FAILURE;
    }

    if (jump_player(db, username, target_level) != 0) {
        db_close(db);
        return EXIT_FAILURE;
    }

    db_close(db);

    cleanup_player_level13(username);

    printf("\n[+] Player progression updated successfully\n");
    printf("[+] Player       : %s\n", username);
    printf("[+] Target level : %d\n", target_level);
    printf("[+] Score        : Preserved\n");
    printf("[+] Submissions  : Preserved\n");
    printf("[!] Workspace was not reloaded.\n");
    printf("[!] Ask the player to reconnect and run load_level.\n");

    return EXIT_SUCCESS;
}
