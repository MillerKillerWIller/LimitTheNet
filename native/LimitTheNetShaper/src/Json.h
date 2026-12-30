#pragma once
// Minimalistisches JSON (Parser + Builder) ohne externe Abhaengigkeiten.
// Deckt exakt das LimitTheNet-Shaper-Protokoll ab (flache Objekte, Arrays,
// Strings, Zahlen, Booleans, null).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace limitssenet {

enum class JsonKind { Null, Bool, Number, String, Array, Object };

struct JsonValue {
    JsonKind kind = JsonKind::Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JsonValue> arr;
    std::vector<std::pair<std::string, JsonValue>> obj;

    const JsonValue* Find(const std::string& key) const;
    bool Has(const std::string& key) const { return Find(key) != nullptr; }
    std::string GetString(const std::string& key, const std::string& def = "") const;
    bool GetBool(const std::string& key, bool def = false) const;
    double GetNumber(const std::string& key, double def = 0.0) const;
    int64_t GetInt64(const std::string& key, int64_t def = 0) const;
};

bool JsonParse(const std::string& text, JsonValue& out, std::string& err);
std::string JsonEscape(const std::string& s);

/// Kompakter Response-Builder: {"ok":true,"message":"..."}
/// Nutzung: out("ok", true)("message", "pong").Dump();
class JsonOut {
public:
    JsonOut& operator()(const std::string& key, bool v);
    JsonOut& operator()(const std::string& key, int v);
    JsonOut& operator()(const std::string& key, int64_t v);
    JsonOut& operator()(const std::string& key, double v);
    JsonOut& operator()(const std::string& key, const char* v);
    JsonOut& operator()(const std::string& key, const std::string& v);
    /// Roher JSON-Ausdruck (z. B. verschachteltes Objekt/Array), wird 1:1 uebernommen.
    JsonOut& Raw(const std::string& key, const std::string& rawJson);
    std::string Dump() const;

private:
    void Add(const std::string& key, const std::string& renderedValue);
    std::string m_body;
    bool m_first = true;
};

} // namespace limitssenet
