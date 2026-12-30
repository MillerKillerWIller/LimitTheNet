#pragma once
// Thread-sicherer Token-Bucket fuer Byte-Raten (MB/s bzw. kbit/s -> Byte/s).
// Burst = rate * burstSeconds (Default 1s), damit kurze SDKs nicht sofort verwerfen.
#include <chrono>
#include <cstdint>
#include <mutex>

namespace limitssenet {

class TokenBucket {
public:
    TokenBucket() = default;
    explicit TokenBucket(double bytesPerSec, double burstSeconds = 1.0);

    void SetRate(double bytesPerSec);
    void Reset();

    /// Versucht `bytes` Tokens zu verbrauchen. Bei Ablehnung: waitSeconds =
    /// Wartezeit (s), bis genuegend Tokens verfuegbar waeren.
    bool TryConsume(uint64_t bytes, double* waitSeconds = nullptr);

    double Rate() const;
    double Tokens() const;
    uint64_t ConsumedTotal() const { return m_consumed; }

private:
    void RefillLocked() const;

    mutable std::mutex m_mu;
    double m_rate = 0.0;          // Bytes/s
    double m_capacity = 0.0;      // Burst-Capacity in Bytes
    mutable double m_tokens = 0.0;
    uint64_t m_consumed = 0;
    mutable std::chrono::steady_clock::time_point m_last = std::chrono::steady_clock::now();
};

} // namespace limitssenet
