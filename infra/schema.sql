CREATE TABLE IF NOT EXISTS transactions (
    id              VARCHAR(50)  PRIMARY KEY,
    idempotency_key VARCHAR(255) UNIQUE NOT NULL,
    from_account    VARCHAR(100) NOT NULL,
    to_account      VARCHAR(100) NOT NULL,
    amount          DECIMAL(15,2) NOT NULL,
    status          VARCHAR(20)  NOT NULL DEFAULT 'PENDING',
    created_at      TIMESTAMP    NOT NULL DEFAULT NOW(),
    updated_at      TIMESTAMP    NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_idempotency_key 
ON transactions(idempotency_key);

CREATE INDEX IF NOT EXISTS idx_status 
ON transactions(status);
