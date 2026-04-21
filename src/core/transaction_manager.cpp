#include "transaction_manager.h"
#include <iostream>      // For logging
#include <sstream>       // For building strings
#include <random>        // For generating unique IDs
#include <iomanip>       // For timestamp formatting

// ============================================================
// CONSTRUCTOR
// Called when TransactionManager is first created
// Sets up any initial state
// ============================================================
TransactionManager::TransactionManager() {
    std::cout << "TransactionManager initialized" << std::endl;
}

// ============================================================
// DESTRUCTOR
// Called when TransactionManager is destroyed
// Clean up any resources
// ============================================================
TransactionManager::~TransactionManager() {
    std::cout << "TransactionManager shutting down" << std::endl;
}

// ============================================================
// BEGIN TRANSACTION
// Creates a brand new transaction
// Key concept: idempotency check happens FIRST
// If same idempotency_key comes in twice → return same result
// This prevents double charges (critical for Stripe/Brex/Ramp)
// ============================================================
std::string TransactionManager::BeginTransaction(
    const std::string& idempotency_key,
    const std::string& from_account,
    const std::string& to_account,
    double amount
) {
    // Lock the mutex — only one thread can run this at a time
    // lock_guard automatically unlocks when it goes out of scope
    std::lock_guard<std::mutex> lock(mutex_);

    // --------------------------------------------------------
    // IDEMPOTENCY CHECK
    // Has this exact request been made before?
    // If yes → return the existing transaction ID
    // This handles client retries safely
    // --------------------------------------------------------
    auto existing = idempotency_map_.find(idempotency_key);
    if (existing != idempotency_map_.end()) {
        // Request already processed — return same transaction ID
        std::cout << "Duplicate request detected for key: " 
                  << idempotency_key << std::endl;
        return existing->second; // Return existing transaction ID
    }

    // --------------------------------------------------------
    // VALIDATION
    // Make sure the request makes sense before processing
    // --------------------------------------------------------
    if (amount <= 0) {
        throw std::invalid_argument("Amount must be positive");
    }
    if (from_account.empty() || to_account.empty()) {
        throw std::invalid_argument("Account IDs cannot be empty");
    }
    if (from_account == to_account) {
        throw std::invalid_argument("Cannot transfer to same account");
    }

    // --------------------------------------------------------
    // CREATE NEW TRANSACTION
    // Build the transaction struct with all required fields
    // --------------------------------------------------------
    Transaction tx;
    tx.id               = GenerateTransactionId();  // e.g. "tx_a3f8b2"
    tx.idempotency_key  = idempotency_key;
    tx.from_account     = from_account;
    tx.to_account       = to_account;
    tx.amount           = amount;
    tx.status           = TransactionStatus::PENDING; // Starts as PENDING
    tx.created_at       = GetCurrentTimestamp();
    tx.updated_at       = GetCurrentTimestamp();

    // --------------------------------------------------------
    // STORE THE TRANSACTION
    // Save to both maps for fast lookup
    // --------------------------------------------------------

    // Store transaction by its ID
    transactions_[tx.id] = tx;

    // Store idempotency key → transaction ID mapping
    // So future duplicate requests return same result
    idempotency_map_[idempotency_key] = tx.id;

    std::cout << "Transaction created: " << tx.id 
              << " Amount: $" << amount << std::endl;

    return tx.id;
}

// ============================================================
// COMMIT TRANSACTION
// Makes a PENDING transaction permanent
// In a real system this would:
// 1. Write to database with WAL (write-ahead log)
// 2. Update account balances atomically
// 3. Notify downstream systems
// ============================================================
bool TransactionManager::CommitTransaction(
    const std::string& transaction_id
) {
    // Lock the mutex for thread safety
    std::lock_guard<std::mutex> lock(mutex_);

    // Find the transaction
    auto it = transactions_.find(transaction_id);

    // Transaction doesn't exist — can't commit
    if (it == transactions_.end()) {
        std::cout << "Transaction not found: " << transaction_id << std::endl;
        return false;
    }

    Transaction& tx = it->second;

    // --------------------------------------------------------
    // STATE VALIDATION
    // Can only commit a PENDING transaction
    // Already committed or rolled back → reject
    // --------------------------------------------------------
    if (tx.status != TransactionStatus::PENDING) {
        std::cout << "Cannot commit transaction in state: "
                  << StatusToString(tx.status) << std::endl;
        return false;
    }

    // --------------------------------------------------------
    // COMMIT THE TRANSACTION
    // Update status and timestamp
    // In production: this would be a database write with WAL
    // --------------------------------------------------------
    tx.status     = TransactionStatus::COMMITTED;
    tx.updated_at = GetCurrentTimestamp();

    std::cout << "Transaction committed: " << transaction_id 
              << " Amount: $" << tx.amount << std::endl;

    return true;
}

// ============================================================
// ROLLBACK TRANSACTION
// Completely undoes a PENDING transaction
// Critical for handling failures mid-transaction
// e.g. if account has insufficient funds after begin
// ============================================================
bool TransactionManager::RollbackTransaction(
    const std::string& transaction_id,
    const std::string& reason
) {
    // Lock the mutex for thread safety
    std::lock_guard<std::mutex> lock(mutex_);

    // Find the transaction
    auto it = transactions_.find(transaction_id);

    // Transaction doesn't exist — can't rollback
    if (it == transactions_.end()) {
        std::cout << "Transaction not found: " << transaction_id << std::endl;
        return false;
    }

    Transaction& tx = it->second;

    // --------------------------------------------------------
    // STATE VALIDATION
    // Can only rollback a PENDING transaction
    // Already committed → too late to rollback
    // --------------------------------------------------------
    if (tx.status != TransactionStatus::PENDING) {
        std::cout << "Cannot rollback transaction in state: "
                  << StatusToString(tx.status) << std::endl;
        return false;
    }

    // --------------------------------------------------------
    // ROLLBACK THE TRANSACTION
    // Update status and timestamp
    // --------------------------------------------------------
    tx.status     = TransactionStatus::ROLLED_BACK;
    tx.updated_at = GetCurrentTimestamp();

    std::cout << "Transaction rolled back: " << transaction_id
              << " Reason: " << reason << std::endl;

    return true;
}

// ============================================================
// GET TRANSACTION
// Look up any transaction by its ID
// Returns std::optional — empty if not found
// ============================================================
std::optional<Transaction> TransactionManager::GetTransaction(
    const std::string& transaction_id
) {
    // Lock the mutex for thread safety
    std::lock_guard<std::mutex> lock(mutex_);

    // Find the transaction
    auto it = transactions_.find(transaction_id);

    // Not found — return empty optional
    if (it == transactions_.end()) {
        return std::nullopt;
    }

    // Found — return the transaction
    return it->second;
}

// ============================================================
// PRIVATE HELPER: GENERATE TRANSACTION ID
// Creates a unique ID like "tx_a3f8b2c1d4e5"
// Uses random hex characters for uniqueness
// In production: would use UUID library
// ============================================================
std::string TransactionManager::GenerateTransactionId() {
    // Random number generator
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 15);

    // Hex characters to choose from
    const char* hex = "0123456789abcdef";

    // Build the ID: "tx_" + 12 random hex characters
    std::string id = "tx_";
    for (int i = 0; i < 12; i++) {
        id += hex[dis(gen)];
    }

    return id; // e.g. "tx_a3f8b2c1d4e5"
}

// ============================================================
// PRIVATE HELPER: GET CURRENT TIMESTAMP
// Returns current time as ISO 8601 string
// e.g. "2026-04-18T19:00:00Z"
// ============================================================
std::string TransactionManager::GetCurrentTimestamp() {
    // Get current time
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);

    // Format as ISO 8601
    std::stringstream ss;
    ss << std::put_time(std::gmtime(&time), "%Y-%m-%dT%H:%M:%SZ");
    return ss.str();
}

// ============================================================
// PRIVATE HELPER: STATUS TO STRING
// Converts enum to human readable string
// e.g. TransactionStatus::PENDING → "PENDING"
// ============================================================
std::string TransactionManager::StatusToString(TransactionStatus status) {
    switch (status) {
        case TransactionStatus::PENDING:     return "PENDING";
        case TransactionStatus::COMMITTED:   return "COMMITTED";
        case TransactionStatus::ROLLED_BACK: return "ROLLED_BACK";
        case TransactionStatus::FAILED:      return "FAILED";
        default:                             return "UNKNOWN";
    }
}