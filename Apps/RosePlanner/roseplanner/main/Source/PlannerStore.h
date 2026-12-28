#pragma once

#include "PlannerData.h"

#include <string>

// Device-side file storage for the planner database. The directory is the
// app's user data directory (survives OS upgrades); the database is a single
// UTF-8 text file written atomically through planner.db.tmp.

enum class PlannerLoadResult {
    /** A supported database was read. */
    Ok,
    /** There is no planner.db yet: first run, seed sample content and save. */
    Missing,
    /** The file exists but is unreadable or not a supported database; it was moved to planner.db.bak. */
    Corrupt,
    /** Storage is not initialized (no directory). */
    Error,
};

class PlannerStore {
public:

    /**
     * Resolves and creates the app's user data directory and prepares
     * <root>/planner.db. @param appId must match manifest.properties' app.id.
     */
    bool init(const char* appId);

    /** Uses an existing directory as the storage root (no app paths involved). */
    bool openAt(const std::string& rootDirectory);

    /**
     * Reads the database.
     * - Missing leaves @p db untouched.
     * - Corrupt moves the unreadable file to planner.db.bak so a later save
     *   never silently destroys it, and leaves @p db untouched.
     */
    PlannerLoadResult load(PlannerDb& db) const;

    /** Writes the whole database via planner.db.tmp and a rename. */
    bool save(const PlannerDb& db) const;

    const std::string& getRoot() const { return root; }
    std::string getPath() const { return root + "/planner.db"; }
    std::string getTemporaryPath() const { return root + "/planner.db.tmp"; }
    std::string getPreservedPath() const { return root + "/planner.db.bak"; }

private:

    bool preserveUnreadable() const;

    std::string root;
};
