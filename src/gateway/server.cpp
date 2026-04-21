#include <iostream>
#include <memory>
#include <string>
#include <cstdlib>

// gRPC includes
#include <grpcpp/grpcpp.h>
#include <grpcpp/ext/proto_server_reflection_plugin.h>

// Generated protobuf files
#include "transaction.grpc.pb.h"
#include "transaction.pb.h"

// Our core components
#include "../core/transaction_manager.h"
#include "../core/database.h"
#include "../core/cache.h"

using grpc::Server;
using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::Status;
using transaction::TransactionService;
using transaction::BeginRequest;
using transaction::BeginResponse;
using transaction::CommitRequest;
using transaction::CommitResponse;
using transaction::RollbackRequest;
using transaction::RollbackResponse;
using transaction::GetRequest;
using transaction::GetResponse;

// ============================================================
// GRPC SERVICE IMPLEMENTATION
// This is the real network layer
// Each method handles an actual network request from a client
// ============================================================
class TransactionServiceImpl final 
    : public TransactionService::Service {
public:
    TransactionServiceImpl() :
        db_("host=postgres dbname=tx_engine user=postgres password=password"),
        cache_("redis") {}

    // --------------------------------------------------------
    // BEGIN TRANSACTION
    // Client sends BeginRequest over network
    // We process it and send back BeginResponse
    // --------------------------------------------------------
    Status BeginTransaction(
        ServerContext* context,
        const BeginRequest* request,
        BeginResponse* response
    ) override {
        std::cout << "[gRPC] BeginTransaction called" << std::endl;
        std::cout << "  From: " << request->from_account() << std::endl;
        std::cout << "  To:   " << request->to_account() << std::endl;
        std::cout << "  Amt:  $" << request->amount() << std::endl;

        try {
            // Check Redis cache first — fast path
            std::string cached = cache_.GetIdempotencyKey(
                request->idempotency_key()
            );

            if (!cached.empty()) {
                // Duplicate request — return existing transaction
                std::cout << "[gRPC] Duplicate detected: " 
                          << cached << std::endl;
                response->set_transaction_id(cached);
                response->set_status("DUPLICATE");
                return Status::OK;
            }

            // New request — create transaction
            std::string tx_id = manager_.BeginTransaction(
                request->idempotency_key(),
                request->from_account(),
                request->to_account(),
                request->amount()
            );

            // Save to PostgreSQL
            auto tx = manager_.GetTransaction(tx_id);
            if (tx.has_value()) {
                db_.SaveTransaction(tx.value());
            }

            // Cache in Redis
            cache_.SetIdempotencyKey(request->idempotency_key(), tx_id);
            cache_.SetTransactionStatus(tx_id, "PENDING");

            // Set response
            response->set_transaction_id(tx_id);
            response->set_status("PENDING");

            std::cout << "[gRPC] Transaction created: " 
                      << tx_id << std::endl;

            return Status::OK;

        } catch (const std::exception& e) {
            std::cerr << "[gRPC] Error: " << e.what() << std::endl;
            return Status(grpc::StatusCode::INTERNAL, e.what());
        }
    }

    // --------------------------------------------------------
    // COMMIT TRANSACTION
    // --------------------------------------------------------
    Status CommitTransaction(
        ServerContext* context,
        const CommitRequest* request,
        CommitResponse* response
    ) override {
        std::cout << "[gRPC] CommitTransaction: " 
                  << request->transaction_id() << std::endl;

        bool success = manager_.CommitTransaction(
            request->transaction_id()
        );

        if (success) {
            db_.UpdateTransactionStatus(
                request->transaction_id(), "COMMITTED"
            );
            cache_.SetTransactionStatus(
                request->transaction_id(), "COMMITTED"
            );
            response->set_status("COMMITTED");
            response->set_message("Transaction committed successfully");
        } else {
            response->set_status("FAILED");
            response->set_message("Could not commit transaction");
        }

        return Status::OK;
    }

    // --------------------------------------------------------
    // ROLLBACK TRANSACTION
    // --------------------------------------------------------
    Status RollbackTransaction(
        ServerContext* context,
        const RollbackRequest* request,
        RollbackResponse* response
    ) override {
        std::cout << "[gRPC] RollbackTransaction: " 
                  << request->transaction_id() << std::endl;

        bool success = manager_.RollbackTransaction(
            request->transaction_id(),
            request->reason()
        );

        if (success) {
            db_.UpdateTransactionStatus(
                request->transaction_id(), "ROLLED_BACK"
            );
            cache_.SetTransactionStatus(
                request->transaction_id(), "ROLLED_BACK"
            );
            response->set_status("ROLLED_BACK");
        } else {
            response->set_status("FAILED");
        }

        return Status::OK;
    }

    // --------------------------------------------------------
    // GET TRANSACTION
    // --------------------------------------------------------
    Status GetTransaction(
        ServerContext* context,
        const GetRequest* request,
        GetResponse* response
    ) override {
        std::cout << "[gRPC] GetTransaction: " 
                  << request->transaction_id() << std::endl;

        // Check Redis first
        std::string cached_status = cache_.GetTransactionStatus(
            request->transaction_id()
        );

        // Try memory
        auto tx = manager_.GetTransaction(request->transaction_id());

        if (!tx.has_value()) {
            // Try database
            tx = db_.GetTransaction(request->transaction_id());
        }

        if (tx.has_value()) {
            response->set_transaction_id(tx->id);
            response->set_from_account(tx->from_account);
            response->set_to_account(tx->to_account);
            response->set_amount(tx->amount);
            response->set_created_at(tx->created_at);
            response->set_status(
                cached_status.empty() ? "UNKNOWN" : cached_status
            );
        }

        return Status::OK;
    }

private:
    TransactionManager manager_;
    Database db_;
    Cache cache_;
};

// ============================================================
// MAIN — Start the gRPC server
// ============================================================
int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Distributed Transaction Engine v0.3"     << std::endl;
    std::cout << "gRPC Server starting..."                 << std::endl;
    std::cout << "========================================" << std::endl;

    // Server address — listen on all interfaces port 50051
    std::string server_address("0.0.0.0:50051");

    TransactionServiceImpl service;

    // Build the gRPC server
    grpc::reflection::InitProtoReflectionServerBuilderPlugin();
    ServerBuilder builder;

    // Listen on port 50051 without SSL for now
    builder.AddListeningPort(
        server_address,
        grpc::InsecureServerCredentials()
    );

    // Register our service
    builder.RegisterService(&service);

    // Start the server
    std::unique_ptr<Server> server(builder.BuildAndStart());

    std::cout << "[gRPC] Server listening on " 
              << server_address << std::endl;
    std::cout << "[gRPC] Waiting for connections..." << std::endl;

    // Keep server running until killed
    server->Wait();

    return 0;
}