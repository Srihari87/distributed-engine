#pragma once

#include <string>
#include <iostream>
#include <hiredis/hiredis.h>  // Redis C library

// ============================================================
// CACHE CLASS
// Handles all communication with Redis
// Used for:
// 1. Idempotency key lookups — sub-millisecond vs 5ms PostgreSQL
// 2. Transaction status caching — avoid hitting database
// 3. Rate limiting (future feature)
//
// Think of it like this:
// PostgreSQL = permanent storage (slow but durable)
// Redis = fast temporary storage (fast but volatile)
// ============================================================
class Cache {
public:

    // --------------------------------------------------------
    // CONSTRUCTOR
    // Connects to Redis when Cache object is created
    // Default Redis runs on localhost:6379
    // --------------------------------------------------------
    Cache(const std::string& host = "127.0.0.1", int port = 6379) {
        // Connect to Redis
        context_ = redisConnect(host.c_str(), port);

        // Check if connection worked
        if (context_ == nullptr || context_->err) {
            if (context_) {
                std::cerr << "[CACHE] Connection failed: "
                          << context_->errstr << std::endl;
                redisFree(context_);
                context_ = nullptr;
            } else {
                std::cerr << "[CACHE] Cannot allocate Redis context" 
                          << std::endl;
            }
        } else {
            std::cout << "[CACHE] Connected to Redis" << std::endl;
        }
    }

    // --------------------------------------------------------
    // DESTRUCTOR
    // Always close Redis connection when done
    // --------------------------------------------------------
    ~Cache() {
        if (context_) {
            redisFree(context_);
            std::cout << "[CACHE] Connection closed" << std::endl;
        }
    }

    // --------------------------------------------------------
    // IS CONNECTED
    // Check if we have a valid Redis connection
    // --------------------------------------------------------
    bool IsConnected() const {
        return context_ != nullptr && !context_->err;
    }

    // --------------------------------------------------------
    // SET IDEMPOTENCY KEY
    // Stores idempotency_key → transaction_id mapping
    // TTL = time to live in seconds (default 24 hours)
    // After TTL expires Redis automatically deletes it
    // --------------------------------------------------------
    bool SetIdempotencyKey(
        const std::string& idempotency_key,
        const std::string& transaction_id,
        int ttl_seconds = 86400  // 24 hours
    ) {
        if (!IsConnected()) return false;

        // SETEX = SET with EXpiry
        // Format: SETEX key ttl value
        redisReply* reply = (redisReply*)redisCommand(
            context_,
            "SETEX idem:%s %d %s",  // idem: prefix for namespacing
            idempotency_key.c_str(),
            ttl_seconds,
            transaction_id.c_str()
        );

        bool success = reply && reply->type != REDIS_REPLY_ERROR;
        if (!success) {
            std::cerr << "[CACHE] SetIdempotencyKey failed" << std::endl;
        } else {
            std::cout << "[CACHE] Idempotency key cached: " 
                      << idempotency_key << std::endl;
        }

        freeReplyObject(reply);
        return success;
    }

    // --------------------------------------------------------
    // GET IDEMPOTENCY KEY
    // Looks up idempotency_key → transaction_id
    // Returns empty string if not found
    // This is the fast path — ~0.1ms vs ~5ms for PostgreSQL
    // --------------------------------------------------------
    std::string GetIdempotencyKey(const std::string& idempotency_key) {
        if (!IsConnected()) return "";

        // GET the value for this key
        redisReply* reply = (redisReply*)redisCommand(
            context_,
            "GET idem:%s",
            idempotency_key.c_str()
        );

        std::string transaction_id = "";

        // Check if key exists and has a value
        if (reply && reply->type == REDIS_REPLY_STRING) {
            transaction_id = reply->str;
            std::cout << "[CACHE] Idempotency hit: " 
                      << idempotency_key << std::endl;
        } else {
            std::cout << "[CACHE] Idempotency miss: " 
                      << idempotency_key << std::endl;
        }

        freeReplyObject(reply);
        return transaction_id;
    }

    // --------------------------------------------------------
    // SET TRANSACTION STATUS
    // Caches transaction status for fast lookups
    // Avoids hitting PostgreSQL for every status check
    // --------------------------------------------------------
    bool SetTransactionStatus(
        const std::string& transaction_id,
        const std::string& status,
        int ttl_seconds = 3600  // 1 hour
    ) {
        if (!IsConnected()) return false;

        redisReply* reply = (redisReply*)redisCommand(
            context_,
            "SETEX tx:%s %d %s",  // tx: prefix for namespacing
            transaction_id.c_str(),
            ttl_seconds,
            status.c_str()
        );

        bool success = reply && reply->type != REDIS_REPLY_ERROR;
        if (success) {
            std::cout << "[CACHE] Status cached: " 
                      << transaction_id << " → " << status << std::endl;
        }

        freeReplyObject(reply);
        return success;
    }

    // --------------------------------------------------------
    // GET TRANSACTION STATUS
    // Fast status lookup from Redis cache
    // Returns empty string if not in cache (check PostgreSQL)
    // --------------------------------------------------------
    std::string GetTransactionStatus(const std::string& transaction_id) {
        if (!IsConnected()) return "";

        redisReply* reply = (redisReply*)redisCommand(
            context_,
            "GET tx:%s",
            transaction_id.c_str()
        );

        std::string status = "";
        if (reply && reply->type == REDIS_REPLY_STRING) {
            status = reply->str;
            std::cout << "[CACHE] Status hit: " 
                      << transaction_id << " → " << status << std::endl;
        } else {
            std::cout << "[CACHE] Status miss: " 
                      << transaction_id << std::endl;
        }

        freeReplyObject(reply);
        return status;
    }

    // --------------------------------------------------------
    // DELETE KEY
    // Removes a key from Redis
    // Used when transaction is finalized
    // --------------------------------------------------------
    bool DeleteKey(const std::string& key) {
        if (!IsConnected()) return false;

        redisReply* reply = (redisReply*)redisCommand(
            context_,
            "DEL %s",
            key.c_str()
        );

        bool success = reply && reply->integer > 0;
        freeReplyObject(reply);
        return success;
    }

private:
    // Redis connection context
    // Represents our open connection to Redis
    redisContext* context_ = nullptr;
};