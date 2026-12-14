#ifndef SM_MIGRATIONS_H
#define SM_MIGRATIONS_H

#include <QtGlobal>

namespace sm {

class Database;

// SQLite's application_id for Sales Manager files: "SMG1".
const qint32 kApplicationId = 0x534D4731;

// The schema version this build makes and understands.
int latestSchemaVersion();

// The version stored in the file (PRAGMA user_version); 0 for a new, empty file.
int schemaVersion(Database &db);

// True if the file is a new empty one or a Sales Manager database.
bool isSalesManagerDatabase(Database &db);

// Brings the schema up to date, one migration per transaction. Migrations are append-only once released.
// Throws Error if the file belongs to another program or was written by a newer version of this one. Tests pass
// a target version to build an older schema.
void migrate(Database &db, int targetVersion = -1);

} // namespace sm

#endif
