
#include "db.h"
#include <stdio.h>
#include <unistd.h>

#ifdef DEV
#define DB_PATH "/home/k1ra/game-server/var/game/db/game.db"
#else
#define DB_PATH "/var/game/db/game.db"
#endif

// OPEN DATABASE
sqlite3* db_open() {
    sqlite3 *db = NULL;

    if (sqlite3_open(DB_PATH, &db) != SQLITE_OK) {
        fprintf(stderr, "DB open error: %s\n",
                db ? sqlite3_errmsg(db) : "Unable to allocate database");

        if (db)
            sqlite3_close(db);

        return NULL;
    }

    // Wait up to 5 seconds when another connection holds a lock.
    sqlite3_busy_timeout(db, 5000);

    // Enable WAL mode.
    if (sqlite3_exec(db, "PRAGMA journal_mode=WAL;",
                     NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "WAL error: %s\n", sqlite3_errmsg(db));
    }

    // Balance durability and performance.
    if (sqlite3_exec(db, "PRAGMA synchronous=NORMAL;",
                     NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "Synchronous pragma error: %s\n",
                sqlite3_errmsg(db));
    }

    // Enable foreign keys for this connection.
    if (sqlite3_exec(db, "PRAGMA foreign_keys=ON;",
                     NULL, NULL, NULL) != SQLITE_OK) {
        fprintf(stderr, "Foreign key pragma error: %s\n",
                sqlite3_errmsg(db));

        sqlite3_close(db);
        return NULL;
    }

    return db;
}


// CLOSE DATABASE
void db_close(sqlite3 *db) {
    if (db)
        sqlite3_close(db);
}


// PREPARE QUERY
sqlite3_stmt* db_prepare(sqlite3 *db, const char *query) {
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, query, -1, &stmt, NULL) != SQLITE_OK) {
        fprintf(stderr, "Prepare failed: %s\n",
                sqlite3_errmsg(db));
        return NULL;
    }

    return stmt;
}


// STEP QUERY
int db_step(sqlite3_stmt *stmt) {
    // sqlite3_busy_timeout() already handles SQLITE_BUSY.
    return sqlite3_step(stmt);
}


// GET PLAYER LEVEL
int db_get_level(sqlite3 *db, const char *user) {
    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT level FROM progress WHERE username=?"
    );

    if (!stmt)
        return -1;

    if (sqlite3_bind_text(stmt, 1, user, -1, SQLITE_TRANSIENT) != SQLITE_OK) {
        fprintf(stderr, "Failed to bind username: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    int rc = db_step(stmt);
    int level = -1;

    if (rc == SQLITE_ROW) {
        level = sqlite3_column_int(stmt, 0);
    } else if (rc == SQLITE_DONE) {
        fprintf(stderr, "Progress record not found for %s\n", user);
    } else {
        fprintf(stderr, "Level query failed: %s\n",
                sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return level;
}


// GET LEVEL NAME
const char* db_get_level_name(sqlite3 *db, int level) {
    static char name[128];
    name[0] = '\0';

    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT name FROM levels WHERE level=?"
    );

    if (!stmt)
        return NULL;

    sqlite3_bind_int(stmt, 1, level);

    if (db_step(stmt) == SQLITE_ROW) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);

        if (text)
            snprintf(name, sizeof(name), "%s", (const char*)text);
    }

    sqlite3_finalize(stmt);

    return (name[0] != '\0') ? name : NULL;
}


// GET LEVEL HASH
const char* db_get_level_hash(sqlite3 *db, int level) {
    static char hash[128];
    hash[0] = '\0';

    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT hash FROM levels WHERE level=?"
    );

    if (!stmt)
        return NULL;

    sqlite3_bind_int(stmt, 1, level);

    if (db_step(stmt) == SQLITE_ROW) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);

        if (text)
            snprintf(hash, sizeof(hash), "%s", (const char*)text);
    }

    sqlite3_finalize(stmt);

    return (hash[0] != '\0') ? hash : NULL;
}

// GET LEVEL SCORE
int db_get_level_score(sqlite3 *db, int level) {
    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT score FROM levels WHERE level=?"
    );

    if (!stmt)
        return -1;

    if (sqlite3_bind_int(stmt, 1, level) != SQLITE_OK) {
        fprintf(stderr, "Failed to bind level: %s\n",
                sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return -1;
    }

    int rc = db_step(stmt);
    int score = -1;

    if (rc == SQLITE_ROW) {
        if (sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            score = sqlite3_column_int(stmt, 0);
        }
    } else if (rc != SQLITE_DONE) {
        fprintf(stderr, "Level score query failed: %s\n",
                sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return score;
}

// UPDATE PLAYER PROGRESS
int db_update_progress(sqlite3 *db, const char *user,
                       int level, int score, int completed) {

    sqlite3_stmt *stmt = db_prepare(db,
        "UPDATE progress "
        "SET level=?, score=?, completed=?, gaveup=0, "
        "last_updated=strftime('%s','now') "
        "WHERE username=?"
    );

    if (!stmt)
        return -1;

    sqlite3_bind_int(stmt, 1, level);
    sqlite3_bind_int(stmt, 2, score);
    sqlite3_bind_int(stmt, 3, completed);
    sqlite3_bind_text(stmt, 4, user, -1, SQLITE_TRANSIENT);

    int rc = db_step(stmt);
    int changes = sqlite3_changes(db);

    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE || changes != 1) {
        fprintf(stderr, "Progress update failed for %s\n", user);
        return -1;
    }

    return 0;
}


// MARK GIVEUP
int db_set_giveup(sqlite3 *db, const char *user) {
    sqlite3_stmt *stmt = db_prepare(db,
        "UPDATE progress "
        "SET gaveup=1, last_updated=strftime('%s','now') "
        "WHERE username=?"
    );

    if (!stmt)
        return -1;

    sqlite3_bind_text(stmt, 1, user, -1, SQLITE_TRANSIENT);

    int rc = db_step(stmt);
    int changes = sqlite3_changes(db);

    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE || changes != 1) {
        fprintf(stderr, "Giveup update failed for %s\n", user);
        return -1;
    }

    return 0;
}


// INSERT SUBMISSION
int db_insert_submission(sqlite3 *db, const char *user,
                         int level, int gaveup, int completed) {

    sqlite3_stmt *stmt = db_prepare(db,
        "INSERT INTO submissions "
        "(username, level, gaveup, completed, time) "
        "VALUES (?, ?, ?, ?, strftime('%s','now'))"
    );

    if (!stmt)
        return -1;

    sqlite3_bind_text(stmt, 1, user, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, level);
    sqlite3_bind_int(stmt, 3, gaveup);
    sqlite3_bind_int(stmt, 4, completed);

    int rc = db_step(stmt);

    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        fprintf(stderr, "Submission insert failed: %s\n",
                sqlite3_errmsg(db));
        return -1;
    }

    return 0;
}


// GET LEVEL MESSAGE
const char* db_get_level_message(sqlite3 *db, int level) {
    static char msg[1024];
    msg[0] = '\0';

    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT messages FROM level_content WHERE level=?"
    );

    if (!stmt)
        return NULL;

    sqlite3_bind_int(stmt, 1, level);

    if (db_step(stmt) == SQLITE_ROW) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);

        if (text)
            snprintf(msg, sizeof(msg), "%s", (const char*)text);
    }

    sqlite3_finalize(stmt);

    return (msg[0] != '\0') ? msg : NULL;
}


// GET FINAL HINT
const char* db_get_final_hint(sqlite3 *db, int level) {
    static char hint[1024];
    hint[0] = '\0';

    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT final_hint FROM level_content WHERE level=?"
    );

    if (!stmt)
        return NULL;

    sqlite3_bind_int(stmt, 1, level);

    if (db_step(stmt) == SQLITE_ROW) {
        const unsigned char *text = sqlite3_column_text(stmt, 0);

        if (text)
            snprintf(hint, sizeof(hint), "%s", (const char*)text);
    }

    sqlite3_finalize(stmt);

    return (hint[0] != '\0') ? hint : NULL;
}


// GET MAX LEVEL
int db_get_max_level(sqlite3 *db) {
    sqlite3_stmt *stmt = db_prepare(db,
        "SELECT MAX(level) FROM levels"
    );

    if (!stmt)
        return -1;

    int max_level = -1;

    if (db_step(stmt) == SQLITE_ROW) {
        if (sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            max_level = sqlite3_column_int(stmt, 0);
        }
    }

    sqlite3_finalize(stmt);
    return max_level;
}
