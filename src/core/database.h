#pragma once
#include <string>
#include <optional>
#include <iostream>
#include <libpq-fe.h>    // PostgreSQL C library
#include "transaction_manager.h"

// ============================================================
// DATABASE CLASS
// Handles all communication with PostgreSQL
// Separate from TransactionManager — single responsibility
//
// Think of it like this:
// TransactionManager = business logic (what to do)
// Database = persistence layer (how to save it)
// ============================================================
class Database {
public:

    // --------------------------------------------------------
    // CONSTRUCTOR
    // Connects to PostgreSQL when Database object is created
    // connection_string format:
    // "host=localhost dbname=tx_engine user=postgres"
    // --------------------------------------------------------
    Database(const std::string& connection_string) {
        // Connect to PostgreSQL
        conn_ = PQconnectdb(connection_string.c_str());

        // Check if connection worked
        if (PQstatus(conn_) != CONNECTION_OK) {
            std::cerr << "[DB] Connection failed: " 
                      << PQerrorMessage(conn_) << std::endl;
            PQfinish(conn_);
            conn_ = nullptr;
        } else {
            std::cout << "[DB] Connected to PostgreSQL" << std::endl;
        }
    }

    // --------------------------------------------------------
    // DESTRUCTOR
    // Always close the connection when done
    // Prevents connection leaks
    // --------------------------------------------------------
    ~Database() {
        if (conn_) {
            PQfinish(conn_);
            std::cout << "[DB] Connection closed" << std::endl;
        }
    }

    // --------------------------------------------------------
    // IS CONNECTED
    // Check if we have a valid database connection
    // --------------------------------------------------------
    bool IsConnected() const {
        return conn_ != nullptr && PQstatus(conn_) == CONNECTION_OK;
    }

    // --------------------------------------------------------
    // SAVE TRANSACTION
    // Inserts a new transaction into PostgreSQL
    // Returns true if successful
    // --------------------------------------------------------
    bool SaveTransaction(const Transaction& tx) {
        if (!IsConnected()) return false;

        // Build the SQL query
        // $1, $2 etc are placeholders — prevents SQL injection
        const char* query = R"(
            INSERT INTO transactions 
                (id, idempotency_key, from_account, to_account, 
                 amount, status, created_at, updated_at)
            VALUES 
                ($1, $2, $3, $4, $5, $6, $7, $8)
            ON CONFLICT (idempotency_key) DO NOTHING
        )";

        // Convert amount to string for PostgreSQL
        std::string amount_str = std::to_string(tx.amount);

        // Parameters array — matches $1, $2, $3... in query
        const char* params[] = {
            tx.id.c_str(),
            tx.idempotency_key.c_str(),
            tx.from_account.c_str(),
            tx.to_account.c_str(),
            amount_str.c_str(),
            "PENDING",
            tx.created_at.c_str(),
            tx.updated_at.c_str()
        };

        // Execute the query
        PGresult* result = PQexecParams(
            conn_,
            query,
            8,       // Number of parameters
            nullptr, // PostgreSQL infers types
            params,  // Our parameter values
            nullptr, // Parameter lengths (text mode)
            nullptr, // Parameter formats (text mode)
            0        // Result in text format
        );

        // Check if it worked
        bool success = PQresultStatus(result) == PGRES_COMMAND_OK;
        if (!success) {
            std::cerr << "[DB] SaveTransaction failed: "
                      << PQerrorMessage(conn_) << std::endl;
        } else {
            std::cout << "[DB] Transaction saved: " << tx.id << std::endl;
        }

        // Always free the result to prevent memory leaks
        PQclear(result);
        return success;
    }

    // --------------------------------------------------------
    // UPDATE TRANSACTION STATUS
    // Changes status to COMMITTED or ROLLED_BACK
    // --------------------------------------------------------
    bool UpdateTransactionStatus(
        const std::string& transaction_id,
        const std::string& new_status
    ) {
        if (!IsConnected()) return false;

        const char* query = R"(
            UPDATE transactions 
            SET status = $1, updated_at = NOW()
            WHERE id = $2
        )";

        const char* params[] = {
            new_status.c_str(),
            transaction_id.c_str()
        };

        PGresult* result = PQexecParams(
            conn_, query, 2,
            nullptr, params, nullptr, nullptr, 0
        );

        bool success = PQresultStatus(result) == PGRES_COMMAND_OK;
        if (!success) {
            std::cerr << "[DB] UpdateStatus failed: "
                      << PQerrorMessage(conn_) << std::endl;
        } else {
            std::cout << "[DB] Status updated: " << transaction_id 
                      << " → " << new_status << std::endl;
        }

        PQclear(result);
        return success;
    }

    // --------------------------------------------------------
    // GET TRANSACTION BY ID
    // Fetches a transaction from PostgreSQL
    // Returns empty optional if not found
    // --------------------------------------------------------
    std::optional<Transaction> GetTransaction(
        const std::string& transaction_id
    ) {
        if (!IsConnected()) return std::nullopt;

        const char* query = R"(
            SELECT id, idempotency_key, from_account, to_account,
                   amount, status, created_at, updated_at
            FROM transactions
            WHERE id = $1
        )";

        const char* params[] = { transaction_id.c_str() };

        PGresult* result = PQexecParams(
            conn_, query, 1,
            nullptr, params, nullptr, nullptr, 0
        );

        // No rows returned — transaction not found
        if (PQntuples(result) == 0) {
            PQclear(result);
            return std::nullopt;
        }

        // Build Transaction struct from database row
        Transaction tx;
        tx.id              = PQgetvalue(result, 0, 0);
        tx.idempotency_key = PQgetvalue(result, 0, 1);
        tx.from_account    = PQgetvalue(result, 0, 2);
        tx.to_account      = PQgetvalue(result, 0, 3);
        tx.amount          = std::stod(PQgetvalue(result, 0, 4));
        tx.created_at      = PQgetvalue(result, 0, 6);
        tx.updated_at      = PQgetvalue(result, 0, 7);

        // Convert status string back to enum
        std::string status = PQgetvalue(result, 0, 5);
        if (status == "COMMITTED")   
            tx.status = TransactionStatus::COMMITTED;
        else if (status == "ROLLED_BACK") 
            tx.status = TransactionStatus::ROLLED_BACK;
        else if (status == "FAILED")      
            tx.status = TransactionStatus::FAILED;
        else                              
            tx.status = TransactionStatus::PENDING;

        PQclear(result);
        return tx;
    }

    // --------------------------------------------------------
    // CHECK IDEMPOTENCY KEY EXISTS
    // Returns transaction ID if key already used
    // Empty string if key is new
    // --------------------------------------------------------
    std::string CheckIdempotencyKey(const std::string& key) {
        if (!IsConnected()) return "";

        const char* query = R"(
            SELECT id FROM transactions
            WHERE idempotency_key = $1
        )";

        const char* params[] = { key.c_str() };

        PGresult* result = PQexecParams(
            conn_, query, 1,
            nullptr, params, nullptr, nullptr, 0
        );

        std::string tx_id = "";
        if (PQntuples(result) > 0) {
            tx_id = PQgetvalue(result, 0, 0);
        }

        PQclear(result);
        return tx_id;
    }

private:
    // PostgreSQL connection pointer
    // This represents our open connection to the database
    PGconn* conn_ = nullptr;
};