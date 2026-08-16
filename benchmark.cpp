#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include <random>
#include <numeric>
#include <iomanip>

#include "src/types.hpp"
#include "src/column.hpp"
#include "src/table.hpp"
#include "src/database.hpp"
#include "src/query_engine.hpp"
#include "src/cache.hpp"

using namespace std;
using namespace limodb;

struct StudentRow {
    int64_t id;
    string name;
    string branch;
    double cgpa;
    int64_t semester;
    string email;
    bool active;
};

void runBenchmarks() {
    cout << "================================================================" << endl;
    cout << "          LIMO DB — HARDWARE BENCHMARK HARNESS (MEASURED)        " << endl;
    cout << "================================================================" << endl;

    vector<size_t> testSizes = {100000, 500000, 1000000};
    vector<string> branches = {"CSE", "ECE", "MECH", "CIVIL", "EE", "IT"};

    mt19937_64 rng(42);
    uniform_real_distribution<double> cgpaDist(5.0, 10.0);
    uniform_int_distribution<size_t> branchDist(0, branches.size() - 1);
    uniform_int_distribution<int64_t> semDist(1, 8);

    for (size_t numRows : testSizes) {
        cout << "\n>>> BENCHMARKING WITH " << numRows << " ROWS <<<" << endl;

        vector<StudentRow> rowStore;
        rowStore.reserve(numRows);

        auto colTable = make_shared<Table>("benchmark_table");
        colTable->addColumn("id", DataType::INT);
        colTable->addColumn("name", DataType::STRING);
        colTable->addColumn("branch", DataType::STRING);
        colTable->addColumn("cgpa", DataType::DOUBLE);
        colTable->addColumn("semester", DataType::INT);
        colTable->addColumn("email", DataType::STRING);
        colTable->addColumn("active", DataType::BOOL);

        auto idCol = dynamic_pointer_cast<TypedColumn<int64_t>>(colTable->getColumn("id"));
        auto nameCol = dynamic_pointer_cast<TypedColumn<string>>(colTable->getColumn("name"));
        auto branchCol = dynamic_pointer_cast<TypedColumn<string>>(colTable->getColumn("branch"));
        auto cgpaCol = dynamic_pointer_cast<TypedColumn<double>>(colTable->getColumn("cgpa"));
        auto semCol = dynamic_pointer_cast<TypedColumn<int64_t>>(colTable->getColumn("semester"));
        auto emailCol = dynamic_pointer_cast<TypedColumn<string>>(colTable->getColumn("email"));
        auto activeCol = dynamic_pointer_cast<TypedColumn<bool>>(colTable->getColumn("active"));

        for (size_t i = 0; i < numRows; ++i) {
            int64_t id = static_cast<int64_t>(i + 1);
            string name = "Student_" + to_string(id);
            string branch = branches[branchDist(rng)];
            double cgpa = cgpaDist(rng);
            int64_t sem = semDist(rng);
            string email = "student" + to_string(id) + "@university.edu";
            bool active = (i % 10 != 0);

            rowStore.push_back({id, name, branch, cgpa, sem, email, active});

            idCol->mutableRawData().push_back(id);
            nameCol->mutableRawData().push_back(name);
            branchCol->mutableRawData().push_back(branch);
            cgpaCol->mutableRawData().push_back(cgpa);
            semCol->mutableRawData().push_back(sem);
            emailCol->mutableRawData().push_back(email);
            activeCol->mutableRawData().push_back(active);
        }

        const int ITERATIONS = 20;

        // Test A: Single Column Aggregation Scan (AVG cgpa)
        // Row store baseline
        auto start = chrono::high_resolution_clock::now();
        volatile double rowDummy = 0.0;
        for (int it = 0; it < ITERATIONS; ++it) {
            double rowSum = 0.0;
            for (const auto& r : rowStore) {
                rowSum += r.cgpa;
            }
            rowDummy += rowSum / numRows;
        }
        auto end = chrono::high_resolution_clock::now();
        double rowScanMs = chrono::duration<double, milli>(end - start).count() / ITERATIONS;

        // Columnar direct vector scan
        start = chrono::high_resolution_clock::now();
        volatile double colDummy = 0.0;
        const auto& cgpaData = cgpaCol->rawData();
        for (int it = 0; it < ITERATIONS; ++it) {
            double colSum = 0.0;
            for (double v : cgpaData) {
                colSum += v;
            }
            colDummy += colSum / cgpaData.size();
        }
        end = chrono::high_resolution_clock::now();
        double colScanMs = chrono::duration<double, milli>(end - start).count() / ITERATIONS;

        cout << fixed << setprecision(3);
        cout << "[1] Single-Column Scan (AVG cgpa):" << endl;
        cout << "    - Row-Store Scan:    " << setw(8) << rowScanMs << " ms" << endl;
        cout << "    - Columnar Scan:     " << setw(8) << colScanMs << " ms" << endl;
        cout << "    - Measured Speedup:  " << setw(8) << (rowScanMs / colScanMs) << "x" << endl;

        // Test B: Filter + Aggregate (cgpa > 8.0 -> AVG)
        start = chrono::high_resolution_clock::now();
        for (int it = 0; it < ITERATIONS; ++it) {
            double rowFiltSum = 0.0;
            size_t rowFiltCount = 0;
            for (const auto& r : rowStore) {
                if (r.cgpa > 8.0) {
                    rowFiltSum += r.cgpa;
                    rowFiltCount++;
                }
            }
            if (rowFiltCount > 0) rowDummy += rowFiltSum / rowFiltCount;
        }
        end = chrono::high_resolution_clock::now();
        double rowFiltMs = chrono::duration<double, milli>(end - start).count() / ITERATIONS;

        start = chrono::high_resolution_clock::now();
        for (int it = 0; it < ITERATIONS; ++it) {
            double colFiltSum = 0.0;
            size_t colFiltCount = 0;
            for (double v : cgpaData) {
                if (v > 8.0) {
                    colFiltSum += v;
                    colFiltCount++;
                }
            }
            if (colFiltCount > 0) colDummy += colFiltSum / colFiltCount;
        }
        end = chrono::high_resolution_clock::now();
        double colFiltMs = chrono::duration<double, milli>(end - start).count() / ITERATIONS;

        cout << "[2] Filter + Aggregate (cgpa > 8.0 -> AVG):" << endl;
        cout << "    - Row-Store Scan:    " << setw(8) << rowFiltMs << " ms" << endl;
        cout << "    - Columnar Scan:     " << setw(8) << colFiltMs << " ms" << endl;
        cout << "    - Measured Speedup:  " << setw(8) << (rowFiltMs / colFiltMs) << "x" << endl;

        // Test C: End-to-End Query Engine Pipeline Execution
        Database db;
        auto t = db.createTable("bench");
        t->addColumn("id", DataType::INT);
        t->addColumn("branch", DataType::STRING);
        t->addColumn("cgpa", DataType::DOUBLE);
        auto tId = dynamic_pointer_cast<TypedColumn<int64_t>>(t->getColumn("id"));
        auto tBranch = dynamic_pointer_cast<TypedColumn<string>>(t->getColumn("branch"));
        auto tCgpa = dynamic_pointer_cast<TypedColumn<double>>(t->getColumn("cgpa"));
        tId->mutableRawData() = idCol->rawData();
        tBranch->mutableRawData() = branchCol->rawData();
        tCgpa->mutableRawData() = cgpaCol->rawData();

        nlohmann::json queryJson = {
            {"table", "bench"},
            {"filter", {{"column", "cgpa"}, {"operator", ">"}, {"value", 8.0}}},
            {"groupBy", {"branch"}},
            {"select", {
                "branch",
                {{"function", "AVG"}, {"column", "cgpa"}, {"alias", "avg_cgpa"}},
                {{"function", "COUNT"}, {"column", "*"}, {"alias", "cnt"}}
            }},
            {"orderBy", {{"column", "avg_cgpa"}, {"direction", "DESC"}}},
            {"limit", 10}
        };

        QueryExecutor executor;
        start = chrono::high_resolution_clock::now();
        QueryResult qres;
        for (int it = 0; it < (numRows >= 1000000 ? 5 : 10); ++it) {
            qres = executor.execute(queryJson, db);
        }
        end = chrono::high_resolution_clock::now();
        double pipelineMs = chrono::duration<double, milli>(end - start).count() / (numRows >= 1000000 ? 5 : 10);

        cout << "[3] Full Pipeline (Scan -> Filter -> GroupBy -> Sort -> Limit):" << endl;
        cout << "    - Engine Pipeline:   " << setw(8) << pipelineMs << " ms (" << qres.rowsScanned << " rows scanned -> " << qres.rowsReturned << " returned)" << endl;

        // Test D: Cache Performance
        QueryCache cache(1000, chrono::seconds(300));
        string qHash = QueryCache::hashQuery(queryJson);
        cache.put(qHash, qres);

        const int CACHE_ITERATIONS = 500000;
        start = chrono::high_resolution_clock::now();
        for (int c = 0; c < CACHE_ITERATIONS; ++c) {
            auto hit = cache.get(qHash);
        }
        end = chrono::high_resolution_clock::now();
        double totalCacheUs = chrono::duration<double, micro>(end - start).count();
        double perLookupUs = totalCacheUs / CACHE_ITERATIONS;
        double qps = (CACHE_ITERATIONS / (totalCacheUs / 1000000.0));

        cout << "[4] O(1) Query Cache Performance:" << endl;
        cout << "    - Cache Hit Latency: " << setw(8) << perLookupUs << " microseconds (" << setprecision(5) << (perLookupUs / 1000.0) << " ms)" << setprecision(3) << endl;
        cout << "    - Cache Throughput:  " << setw(8) << static_cast<uint64_t>(qps) << " QPS" << endl;
    }
    cout << "================================================================" << endl;
}

int main() {
    runBenchmarks();
    return 0;
}
