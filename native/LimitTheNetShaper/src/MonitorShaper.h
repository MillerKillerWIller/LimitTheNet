#pragma once
// Referenz-/Fallback-Shaper: verwaltet Regeln und Bucket-Zustand,
// begrenzt aber KEINE Pakete (keine Treiber/Signatur verfuegbar).
// IsEnforcing() = false -> Engine meldt enforced=false an LimitTheNet.
#include <map>
#include <mutex>
#include <string>

#include "IShaper.h"
#include "TokenBucket.h"

namespace limitssenet {

class MonitorShaper : public IShaper {
public:
    MonitorShaper() = default;

    std::string Name() const override { return "monitor"; }
    ShaperStatus Initialize(std::string& errorOut) override;
    bool ApplyRule(const ShapedRule& rule, std::string& errorOut) override;
    bool RemoveRule(const std::string& id, std::string& errorOut) override;
    void UndoAll() override;
    bool IsEnforcing() const override { return false; }
    bool Reactivate(std::string& errorOut) override { errorOut.clear(); return true; }

    /// Fuer stats: Bucket-Stand einer Regel (Tokens, Rate).
    bool GetBucketState(const std::string& id, double& downTokens, double& upTokens) const;

private:
    mutable std::mutex m_mu;
    std::map<std::string, ShapedRule> m_rules;
    std::map<std::string, TokenBucket> m_buckets;
};

} // namespace limitssenet
