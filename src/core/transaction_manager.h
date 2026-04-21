#pragma once

// Standard library includes
#include <string>        // For std::string
#include <unordered_map> // For fast key-value lookup (like a hashmap)
#include <mutex>         // For thread safety — prevents race conditions
#include <chrono>        // For timestamps
#include <optional>      // For values that might not exist

// ============================================================
// TRANSACTION STATUS
// Represents every possible state a transaction can be in
// Think of it like a state machine:
// PENDING → COMMITTED (success path)
// PENDING → ROLLED_BACK (failure path)
// ============================================================
enum class TransactionStatus {
    PENDING,        // Transaction started but not finalized
    COMMITTED,      // Transaction permanently applied
    ROLLED_BACK,    // Transaction undone
    FAILED          // Something went wrong
};

// ============================================================
// TRANSACTION STRUCT
// This is one complete transaction record
// Every field we need to track for a single money transfer
// ============================================================
struct Transaction {
    std::string id;              // Unique ID e.g. "tx_abc123"
    std::string idempotency_key; // Prevents duplicate transactions
    std::string from_account;    // Sender account ID
    std::string to_account;      // Receiver account ID
    double amount;               // How much money
    TransactionStatus status;    // Current state
    std::string created_at;      // When it was created
    std::string updated_at;      // When it was last modified
};

// ============================================================
// TRANSACTION MANAGER CLASS
// The core brain of the entire system
// Handles: creating, committing, rolling back transactions
// Thread-safe: multiple requests can come in simultaneously
// ============================================================
class TransactionManager {
public:
    // Constructor — sets up the manager
    TransactionManager();

    // Destructor — cleans up resources
    ~TransactionManager();

    // --------------------------------------------------------
    // Begin a new transaction
    // Returns: the new transaction ID
    // Throws: if idempotency key already used (duplicate request)
    // --------------------------------------------------------
    std::string BeginTransaction(
        const std::string& idempotency_key,  // Unique key per request
        const std::string& from_account,      // Who's sending
        const std::string& to_account,        // Who's receiving
        double amount                          // How much
    );

    // --------------------------------------------------------
    // Commit a transaction — make it permanent
    // Returns: true if successful, false if failed
    // --------------------------------------------------------
    bool CommitTransaction(const std::string& transaction_id);

    // --------------------------------------------------------
    // Rollback a transaction — undo it completely
    // Returns: true if successful, false if failed
    // --------------------------------------------------------
    bool RollbackTransaction(
        const std::string& transaction_id,
        const std::string& reason
    );

    // --------------------------------------------------------
    // Get a transaction by ID
    // Returns: the transaction if found, empty if not
    // std::optional means "this might not exist"
    // --------------------------------------------------------
    std::optional<Transaction> GetTransaction(
        const std::string& transaction_id
    );

private:
    // --------------------------------------------------------
    // PRIVATE DATA MEMBERS
    // Only this class can access these directly
    // --------------------------------------------------------

    // Stores all transactions in memory
    // Key: transaction_id, Value: Transaction struct
    // unordered_map = O(1) lookup — very fast
    std::unordered_map<std::string, Transaction> transactions_;

    // Maps idempotency keys to transaction IDs
    // Key: idempotency_key, Value: transaction_id
    // Used to detect duplicate requests
    std::unordered_map<std::string, std::string> idempotency_map_;

    // Mutex for thread safety
    // Prevents two threads from modifying data simultaneously
    // Like a lock on a door — only one thread enters at a time
    std::mutex mutex_;

    // --------------------------------------------------------
    // PRIVATE HELPER METHODS
    // --------------------------------------------------------

    // Generates a unique transaction ID
    // e.g. "tx_a3f8b2c1d4e5"
    std::string GenerateTransactionId();

    // Gets current timestamp as a string
    // e.g. "2026-04-18T19:00:00Z"
    std::string GetCurrentTimestamp();

    // Converts TransactionStatus enum to string
    // e.g. TransactionStatus::PENDING → "PENDING"
    std::string StatusToString(TransactionStatus status);
};