#include <iostream>
#include <chrono>
#include <vector>
#include <thread>
#include <atomic>
#include <string>
#include "core/transaction_manager.h"

std::atomic<int> total_transactions(0);
std::atomic<int> failed_transactions(0);

void worker(
    TransactionManager* manager,
    int thread_id,
    int num_transactions
) {
    for (int i = 0; i < num_transactions; i++) {
        try {
            std::string key = "bench_" + 
                              std::to_string(thread_id) + 
                              "_" + 
                              std::to_string(i);

            std::string tx_id = manager->BeginTransaction(
                key,
                "acc_" + std::to_string(thread_id),
                "acc_target",
                10.00
            );

            manager->CommitTransaction(tx_id);
            total_transactions++;

        } catch (const std::exception& e) {
            failed_transactions++;
        }
    }
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Transaction Engine Benchmark"             << std::endl;
    std::cout << "========================================" << std::endl;

    TransactionManager manager;

    int num_threads = 8;
    int tx_per_thread = 10000;
    int total = num_threads * tx_per_thread;

    std::cout << "\nConfig:" << std::endl;
    std::cout << "  Threads:   " << num_threads << std::endl;
    std::cout << "  Tx/thread: " << tx_per_thread << std::endl;
    std::cout << "  Total tx:  " << total << std::endl;
    std::cout << "\nRunning benchmark..." << std::endl;

    auto start = std::chrono::high_resolution_clock::now();

    std::vector<std::thread> threads;
    for (int i = 0; i < num_threads; i++) {
        threads.emplace_back(worker, &manager, i, tx_per_thread);
    }

    for (auto& t : threads) {
        t.join();
    }

    auto end = std::chrono::high_resolution_clock::now();

    double seconds = std::chrono::duration<double>(end - start).count();
    double tx_per_sec = total_transactions / seconds;
    double ms_per_tx = (seconds * 1000) / total_transactions;

    std::cout << "\n========================================" << std::endl;
    std::cout << "RESULTS" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "  Total time:  " << seconds << "s" << std::endl;
    std::cout << "  Successful:  " << total_transactions << std::endl;
    std::cout << "  Failed:      " << failed_transactions << std::endl;
    std::cout << "  Throughput:  " << (int)tx_per_sec << " tx/sec" << std::endl;
    std::cout << "  Avg latency: " << ms_per_tx << "ms" << std::endl;
    std::cout << "========================================" << std::endl;

    return 0;
}
