
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/sha.h>
#include <openssl/crypto.h>
#include <unistd.h>
#include <sys/types.h>
#include <pwd.h>
#include "db.h"

#define MAXP 256

// SHA256 helper
void sha256_hex(const char *in, char *out) {
    unsigned char h[SHA256_DIGEST_LENGTH];

    SHA256((const unsigned char *)in, strlen(in), h);

    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
        sprintf(out + i * 2, "%02x", h[i]);

    out[64] = '\0';
}

// Get real Linux user
const char* get_current_user() {
    uid_t uid = getuid();
    struct passwd *pw = getpwuid(uid);

    if (!pw || !pw->pw_name)
        return NULL;

    return pw->pw_name;
}

// Rollback and close database
void abort_transaction(sqlite3 *db) {
    sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
    db_close(db);
}

int main(int argc, char **argv) {

    if (argc != 2) {
        fprintf(stderr, "[ERROR] Invalid arguments\n");
        return 1;
    }

    const char *user = argv[1];

    // Verify caller identity
    const char *real_user = get_current_user();

    if (!real_user || strcmp(user, real_user) != 0) {
        fprintf(stderr, "[ERROR] Unauthorized access\n");
        return 1;
    }

    sqlite3 *db = db_open();

    if (!db) {
        fprintf(stderr, "[ERROR] Database connection failed\n");
        return 1;
    }

    char pass[MAXP];
    char inhash[65];

    // Read key
    if (!fgets(pass, sizeof(pass), stdin)) {
        fprintf(stderr, "[ERROR] Failed to read key\n");
        db_close(db);
        return 1;
    }

    // Reject oversized input
    if (!strchr(pass, '\n') && !feof(stdin)) {
        int ch;

        while ((ch = getchar()) != '\n' && ch != EOF);

        fprintf(stderr, "[ERROR] Key too long\n");
        db_close(db);
        return 1;
    }

    pass[strcspn(pass, "\n")] = '\0';

    if (pass[0] == '\0') {
        fprintf(stderr, "[ERROR] Empty key\n");
        db_close(db);
        return 1;
    }

    sha256_hex(pass, inhash);

    // START TRANSACTION BEFORE READING PROGRESS
    if (sqlite3_exec(db, "BEGIN IMMEDIATE;", NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Unable to start transaction: %s\n",
                sqlite3_errmsg(db));
        db_close(db);
        return 1;
    }

    // Fetch player progress
    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT level, score, gaveup, completed "
        "FROM progress WHERE username=?"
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
        fprintf(stderr, "[ERROR] Player progress not found or query failed\n");
        sqlite3_finalize(stmt);
        abort_transaction(db);
        return 1;
    }

    int level = sqlite3_column_int(stmt, 0);
    int score = sqlite3_column_int(stmt, 1);
    int gaveup = sqlite3_column_int(stmt, 2);
    int completed = sqlite3_column_int(stmt, 3);

    sqlite3_finalize(stmt);

    // Game already completed
    if (completed == 1) {
        abort_transaction(db);

        // Exit code 3 = Game already completed
        return 3;
    }

    // Get expected hash for current level
    const char *realhash = db_get_level_hash(db, level);

    if (!realhash) {
        fprintf(stderr, "[ERROR] Level hash not found\n");
        abort_transaction(db);
        return 1;
    }

    // Validate SHA256 hash length
    if (strlen(realhash) != SHA256_DIGEST_LENGTH * 2) {
        fprintf(stderr, "[ERROR] Invalid stored level hash\n");
        abort_transaction(db);
        return 1;
    }

    // Constant-time hash comparison
    if (CRYPTO_memcmp(inhash, realhash, SHA256_DIGEST_LENGTH * 2) != 0) {
        abort_transaction(db);
        return 2;
    }

    // Calculate score using configured level reward
    if (gaveup == 0) {
        int level_score = db_get_level_score(db, level);

        if (level_score < 0) {
            fprintf(stderr, "[ERROR] Unable to retrieve level score\n");
            abort_transaction(db);
            return 1;
        }

        score += level_score;
    }

    int new_level = level + 1;

    // Get maximum available level
    int max_level = db_get_max_level(db);

    if (max_level < 0) {
        fprintf(stderr, "[ERROR] Unable to determine maximum level\n");
        abort_transaction(db);
        return 1;
    }

    int completed_flag = (new_level > max_level) ? 1 : 0;

    // Update player progress
    if (db_update_progress(db, user, new_level, score, completed_flag) != 0) {
        fprintf(stderr, "[ERROR] Progress update failed\n");
        abort_transaction(db);
        return 1;
    }

    // Record successful submission
    if (db_insert_submission(db, user, level, gaveup, 1) != 0) {
        fprintf(stderr, "[ERROR] Submission logging failed\n");
        abort_transaction(db);
        return 1;
    }

    // Commit transaction
    if (sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "[ERROR] Transaction commit failed: %s\n",
                sqlite3_errmsg(db));
        abort_transaction(db);
        return 1;
    }

    db_close(db);

    return 0;
}
