#include "TokenBucket.h"

#include <algorithm>

namespace limitssenet {

TokenBucket::TokenBucket(double bytesPerSec, double burstSeconds) {
    SetRate(bytesPerSec);
    m_capacity = bytesPerSec * burstSeconds;
    m_tokens = m_capacity;
}

void TokenBucket::SetRate(double bytesPerSec) {
    std::lock_guard<std::mutex> lk(m_mu);
    RefillLocked();
    m_rate = bytesPerSec < 0.0 ? 0.0 : bytesPerSec;
    m_capacity = m_rate * 1.0; // 1s Burst nach Rate-Aenderung
    if (m_tokens > m_capacity) m_tokens = m_capacity;
}

void TokenBucket::Reset() {
    std::lock_guard<std::mutex> lk(m_mu);
    m_tokens = m_capacity;
    m_consumed = 0;
    m_last = std::chrono::steady_clock::now();
}

void TokenBucket::RefillLocked() const {
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::chrono::duration<double>(now - m_last).count();
    m_last = now;
    if (dt > 0.0 && m_rate > 0.0) {
        m_tokens = std::min(m_capacity, m_tokens + m_rate * dt);
    }
}

bool TokenBucket::TryConsume(uint64_t bytes, double* waitSeconds) {
    std::lock_guard<std::mutex> lk(m_mu);
    RefillLocked();
    const double need = static_cast<double>(bytes);
    if (m_tokens >= need) {
        m_tokens -= need;
        m_consumed += bytes;
        if (waitSeconds) *waitSeconds = 0.0;
        return true;
    }
    if (waitSeconds) {
        *waitSeconds = m_rate > 0.0 ? (need - m_tokens) / m_rate : -1.0;
    }
    return false;
}

double TokenBucket::Rate() const {
    std::lock_guard<std::mutex> lk(m_mu);
    return m_rate;
}

double TokenBucket::Tokens() const {
    std::lock_guard<std::mutex> lk(m_mu);
    RefillLocked();
    return m_tokens;
}

} // namespace limitssenet
