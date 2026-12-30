#include "MonitorShaper.h"

namespace limitssenet {

ShaperStatus MonitorShaper::Initialize(std::string& errorOut) {
    errorOut.clear();
    return ShaperStatus{true, "monitor-shaper aktiv (kein Packet-Shaping ohne Treiber)"};
}

bool MonitorShaper::ApplyRule(const ShapedRule& rule, std::string& errorOut) {
    std::lock_guard<std::mutex> lk(m_mu);
    m_rules[rule.id] = rule;
    TokenBucket& down = m_buckets[rule.id + ":down"];
    TokenBucket& up = m_buckets[rule.id + ":up"];
    down.SetRate(static_cast<double>(rule.downBps));
    up.SetRate(static_cast<double>(rule.upBps));
    errorOut.clear();
    return true;
}

bool MonitorShaper::RemoveRule(const std::string& id, std::string& errorOut) {
    std::lock_guard<std::mutex> lk(m_mu);
    m_rules.erase(id);
    m_buckets.erase(id + ":down");
    m_buckets.erase(id + ":up");
    errorOut.clear();
    return true;
}

void MonitorShaper::UndoAll() {
    std::lock_guard<std::mutex> lk(m_mu);
    m_rules.clear();
    m_buckets.clear();
}

bool MonitorShaper::GetBucketState(const std::string& id, double& downTokens, double& upTokens) const {
    std::lock_guard<std::mutex> lk(m_mu);
    auto d = m_buckets.find(id + ":down");
    auto u = m_buckets.find(id + ":up");
    if (d == m_buckets.end() && u == m_buckets.end()) return false;
    downTokens = d != m_buckets.end() ? d->second.Tokens() : 0.0;
    upTokens = u != m_buckets.end() ? u->second.Tokens() : 0.0;
    return true;
}

} // namespace limitssenet
