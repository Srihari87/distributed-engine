# ============================================================
# BUILD STAGE
# Uses a full compiler image to build our C++ binary
# We don't need the compiler in production — just the binary
# ============================================================
FROM ubuntu:22.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    g++ \
    cmake \
    libpq-dev \
    libhiredis-dev \
    libgrpc++-dev \
    libprotobuf-dev \
    protobuf-compiler \
    protobuf-compiler-grpc \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY src/ ./src/
COPY proto/ ./proto/

# Regenerate proto files inside Docker
# This ensures version compatibility
RUN protoc \
    --cpp_out=src/gateway \
    --grpc_out=src/gateway \
    --plugin=protoc-gen-grpc=/usr/bin/grpc_cpp_plugin \
    -I proto \
    proto/transaction.proto

# Compile
RUN g++ -std=c++17 \
    src/gateway/server.cpp \
    src/gateway/transaction.pb.cc \
    src/gateway/transaction.grpc.pb.cc \
    src/core/transaction_manager.cpp \
    -I/usr/include/postgresql \
    -I/usr/include \
    -lpq -lhiredis -lgrpc++ -lgrpc -lprotobuf \
    -lgrpc++_reflection \
    -o tx_engine
# ============================================================
# PRODUCTION STAGE
# Tiny image — only contains our binary and runtime libraries
# Much smaller than including the full compiler
# ============================================================
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

# Only install runtime dependencies — not compiler
RUN apt-get update && apt-get install -y \
    libpq5 \
    libhiredis0.14 \
    libgrpc++1 \
    libprotobuf23 \
    bash \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

# Copy only the compiled binary from builder stage
COPY --from=builder /app/tx_engine .

# Run the engine
CMD bash -c "sleep 5 && ./tx_engine"
