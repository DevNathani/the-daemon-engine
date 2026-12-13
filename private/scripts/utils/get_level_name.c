
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "db.h"

int main() {
    char *user = getlogin();

    if (!user) {
        user = getenv("USER");
        if (!user) {
            fprintf(stderr, "[ERROR] Unable to identify user\n");
            return 1;
        }
    }

    sqlite3 *db = db_open();
    if (!db) {
        fprintf(stderr, "[ERROR] Database connection failed\n");
        return 1;
    }

    int level = db_get_level(db, user);
    const char *name = db_get_level_name(db, level);

    if (name) {
        printf("%s\n", name);
    } else {
        fprintf(stderr, "[ERROR] Level name not found for level %d\n", level);
        db_close(db);
        return 1;
    }

    db_close(db);
    return 0;
}
