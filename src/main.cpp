#define WIN32_LEAN_AND_MEAN
#define _HAS_STD_BYTE 0

#include "server.hpp"
#include "database.hpp"
#include "cache.hpp"
#include "persistence.hpp"
#include <iostream>
#include <csignal>

using namespace std;
using namespace limodb;

static unique_ptr<HttpServer> g_server;

void handleSignal(int) {
    cout << "\n[LIMO DB] Shutting down gracefully..." << endl;
    if (g_server) {
        g_server->stop();
    }
}

int main() {
    signal(SIGINT, handleSignal);
    signal(SIGTERM, handleSignal);

    cout << "==================================================" << endl;
    cout << "           LIMO DB (In-Memory OLAP DB)            " << endl;
    cout << "==================================================" << endl;

    // 1. Initialize core system components
    Database db;
    QueryCache cache(1000, chrono::seconds(300)); // Max 1000 queries cached, 5 min TTL
    WALManager wal("data/wal.log");
    MetricsCollector metrics;

    // 2. Recovery: Load snapshot if available
    SnapshotManager snapshot;
    if (snapshot.exists("data/snapshot.ldb")) {
        cout << "[Recovery] Loading latest snapshot from data/snapshot.ldb..." << endl;
        try {
            snapshot.loadInto(db, "data/snapshot.ldb");
            cout << "[Recovery] Snapshot loaded successfully. Total tables: " 
                 << db.listTables().size() << endl;
        } catch (const exception& e) {
            cerr << "[Recovery Warning] Could not load snapshot: " << e.what() << endl;
        }
    }

    // 3. Recovery: Replay WAL log to restore any transactions after snapshot
    cout << "[Recovery] Replaying Write-Ahead Log (WAL)..." << endl;
    wal.replay(db);

    // 4. Default Seed: If database is empty, load the sample students.csv dataset
    if (db.listTables().empty()) {
        cout << "[Bootstrap] Seeding database with sample 'students.csv'..." << endl;
        try {
            auto students = db.createTable("students");
            students->loadFromCSV("data/students.csv");
            cout << "[Bootstrap] Loaded " << students->rowCount() << " rows into 'students' table." << endl;
        } catch (const exception& e) {
            cerr << "[Bootstrap Error] Failed to load sample data: " << e.what() << endl;
        }
    }

    // 5. Initialize Service Layer & Launch HTTP Server
    QueryService service(db, cache, wal, metrics);
    g_server = make_unique<HttpServer>(service, 8080);

    g_server->start();

    return 0;
}
