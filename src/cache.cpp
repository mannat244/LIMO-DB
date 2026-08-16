#include "cache.hpp"
#include <mutex>
#include <sstream>
#include <iomanip>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// LRUPolicy Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
void LRUPolicy::onAccess(const string& key) {
    auto it = map_.find(key);
    if (it != map_.end()) {
        order_.erase(it->second);
    }
    order_.push_front(key);
    map_[key] = order_.begin();
}

string LRUPolicy::evict() {
    if (order_.empty()) return "";
    string victim = order_.back();
    order_.pop_back();
    map_.erase(victim);
    return victim;
}

void LRUPolicy::onRemove(const string& key) {
    auto it = map_.find(key);
    if (it != map_.end()) {
        order_.erase(it->second);
        map_.erase(it);
    }
}

size_t LRUPolicy::size() const {
    return order_.size();
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// QueryCache Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
QueryCache::QueryCache(size_t maxSize, chrono::seconds defaultTTL)
    : policy_(make_unique<LRUPolicy>()), maxSize_(maxSize), defaultTTL_(defaultTTL) {}

optional<QueryResult> QueryCache::get(const string& queryHash) {
    unique_lock<shared_mutex> lock(mutex_);
    auto it = store_.find(queryHash);
    if (it == store_.end()) {
        misses_++;
        return nullopt;
    }

    // TTL check
    auto now = chrono::steady_clock::now();
    if (now - it->second.insertedAt > it->second.ttl) {
        // Expired entry
        policy_->onRemove(queryHash);
        store_.erase(it);
        misses_++;
        return nullopt;
    }

    hits_++;
    policy_->onAccess(queryHash);
    QueryResult res = it->second.result;
    res.cacheHit = true;
    return res;
}

void QueryCache::put(const string& queryHash, const QueryResult& result) {
    unique_lock<shared_mutex> lock(mutex_);

    // If key already exists, update and mark accessed
    auto it = store_.find(queryHash);
    if (it != store_.end()) {
        it->second.result = result;
        it->second.insertedAt = chrono::steady_clock::now();
        policy_->onAccess(queryHash);
        return;
    }

    // Evict if at capacity
    if (store_.size() >= maxSize_) {
        string victim = policy_->evict();
        if (!victim.empty()) {
            store_.erase(victim);
            evictions_++;
        }
    }

    CacheEntry entry;
    entry.result = result;
    entry.insertedAt = chrono::steady_clock::now();
    entry.ttl = defaultTTL_;

    store_[queryHash] = move(entry);
    policy_->onAccess(queryHash);
}

void QueryCache::clear() {
    unique_lock<shared_mutex> lock(mutex_);
    store_.clear();
    policy_ = make_unique<LRUPolicy>();
}

CacheStats QueryCache::getStats() const {
    shared_lock<shared_mutex> lock(mutex_);
    CacheStats s;
    s.hits = hits_.load();
    s.misses = misses_.load();
    s.evictions = evictions_.load();
    s.currentSize = store_.size();
    s.maxSize = maxSize_;
    uint64_t total = s.hits + s.misses;
    s.hitRate = (total == 0) ? 0.0 : (static_cast<double>(s.hits) / total * 100.0);
    return s;
}

string QueryCache::hashQuery(const nlohmann::json& query) {
    // Produce deterministic normalized JSON string
    return query.dump();
}

} // namespace limodb
