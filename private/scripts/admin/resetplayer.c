#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <pwd.h>
#include <sys/types.h>

#include "db.h"
#include "l13_cleanup.h"

#define MAX_USERNAME 32

// --------------------------------------------------
// Validate username
// --------------------------------------------------

static int valid_username(const char *username)
{
    if (!username)
        return 0;

    size_t len = strlen(username);

    if (len == 0 || len > MAX_USERNAME)
        return 0;

    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)username[i];

        if (!isalnum(c) && c != '_')
            return 0;
    }

    return 1;
}

// --------------------------------------------------
// Protect privileged accounts
// --------------------------------------------------

static int protected_user(const char *username)
{
    static const char *protected_users[] = {
        "root",
        "admin",
        "netadmin"
    };

    for (size_t i = 0;
         i < sizeof(protected_users) / sizeof(protected_users[0]);
         i++) {

        if (strcmp(username, protected_users[i]) == 0)
            return 1;
    }

    return 0;
}

// --------------------------------------------------
// Check whether Linux account exists
// --------------------------------------------------

static int user_exists(const char *username)
{
    struct passwd *pw = getpwnam(username);

    return pw != NULL;
}

// --------------------------------------------------
// Execute SQL statement
// --------------------------------------------------

static int execute_sql(sqlite3 *db, const char *sql)
{
    char *error_message = NULL;

    int rc = sqlite3_exec(db, sql, NULL, NULL, &error_message);

    if (rc != SQLITE_OK) {
        fprintf(stderr, "[!] SQLite error: %s\n",
                error_message ? error_message : sqlite3_errmsg(db));

        sqlite3_free(error_message);
        return -1;
    }

    return 0;
}

// --------------------------------------------------
// Delete player submissions
// --------------------------------------------------

static int delete_submissions(sqlite3 *db, const char *username)
{
    sqlite3_stmt *stmt = db_prepare(
        db,
        "DELETE FROM submissions WHERE username = ?"
    );

    if (!stmt) {
        fprintf(stderr, "[!] Failed to prepare submissions query: %s\n",
                sqlite3_errmsg(db));
        return -1;
    }

    int rc = sqlite3_bind_text(
        stmt, 1, username, -1, SQLITE_TRANSIENT
    );

    if (rc != SQLITE_OK) {
        fprintf(stderr, "[!] Failed to bind username: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    rc = sqlite3_step(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "[!] Failed to delete submissions: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    sqlite3_finalize(stmt);

    return 0;
}

// --------------------------------------------------
// Reset player progress
// --------------------------------------------------

static int reset_progress(sqlite3 *db, const char *username)
{
    sqlite3_stmt *stmt = db_prepare(
        db,
        "UPDATE progress SET "
        "level = 0, "
        "score = 0, "
        "completed = 0, "
        "gaveup = 0, "
        "last_updated = strftime('%s', 'now') "
        "WHERE username = ?"
    );

    if (!stmt) {
        fprintf(stderr, "[!] Failed to prepare progress query: %s\n",
                sqlite3_errmsg(db));
        return -1;
    }

    int rc = sqlite3_bind_text(
        stmt, 1, username, -1, SQLITE_TRANSIENT
    );

    if (rc != SQLITE_OK) {
        fprintf(stderr, "[!] Failed to bind username: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    rc = sqlite3_step(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "[!] Failed to reset progress: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    int affected_rows = sqlite3_changes(db);

    sqlite3_finalize(stmt);

    if (affected_rows != 1) {
        fprintf(stderr,
                "[!] Expected one progress record, found %d\n",
                affected_rows);
        return -1;
    }

    return 0;
}

// --------------------------------------------------
// Reset database state transactionally
// --------------------------------------------------

static int reset_database(sqlite3 *db, const char *username)
{
    if (execute_sql(db, "BEGIN IMMEDIATE") != 0)
        return -1;

    if (delete_submissions(db, username) != 0) {
        execute_sql(db, "ROLLBACK");
        return -1;
    }

    if (reset_progress(db, username) != 0) {
        execute_sql(db, "ROLLBACK");
        return -1;
    }

    if (execute_sql(db, "COMMIT") != 0) {
        execute_sql(db, "ROLLBACK");
        return -1;
    }

    return 0;
}

// --------------------------------------------------
// Main
// --------------------------------------------------

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <username>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *username = argv[1];

    // 1. Root privilege check
    if (geteuid() != 0) {
        fprintf(stderr, "[!] This operation requires root privileges\n");
        return EXIT_FAILURE;
    }

    // 2. Username validation
    if (!valid_username(username)) {
        fprintf(stderr, "[!] Invalid username\n");
        return EXIT_FAILURE;
    }

    // 3. Protect administrative accounts
    if (protected_user(username)) {
        fprintf(stderr, "[!] Cannot reset a protected account: %s\n",
                username);
        return EXIT_FAILURE;
    }

    // 4. Check Linux account
    if (!user_exists(username)) {
        fprintf(stderr, "[!] Linux user does not exist: %s\n",
                username);
        return EXIT_FAILURE;
    }

    printf("[+] Resetting player: %s\n", username);

    // 5. Open database
    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[!] Database open failed\n");
        return EXIT_FAILURE;
    }

    sqlite3_busy_timeout(db, 3000);

    // 6. Transactional database reset
    printf("[+] Resetting database state...\n");

    if (reset_database(db, username) != 0) {
        fprintf(stderr, "[!] Database reset failed\n");
        db_close(db);
        return EXIT_FAILURE;
    }

    db_close(db);

    cleanup_player_level13(username);

    printf("[+] Database reset committed successfully\n");

    // 7. Workspace reload is performed manually by the player.
    printf("[!] Workspace was not reloaded.\n");
    printf("[!] Ask the player to reconnect and run: load_level\n");

    printf("[✓] Player database reset successful: %s\n", username);

    return EXIT_SUCCESS;
}
