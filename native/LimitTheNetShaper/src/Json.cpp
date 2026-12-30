#include "Json.h"

#include <cmath>
#include <cstdlib>
#include <sstream>

namespace limitssenet {

// ---------------------------------------------------------------- JsonValue

const JsonValue* JsonValue::Find(const std::string& key) const {
    if (kind != JsonKind::Object) return nullptr;
    for (const auto& kv : obj) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

std::string JsonValue::GetString(const std::string& key, const std::string& def) const {
    const JsonValue* v = Find(key);
    return (v && v->kind == JsonKind::String) ? v->str : def;
}

bool JsonValue::GetBool(const std::string& key, bool def) const {
    const JsonValue* v = Find(key);
    if (!v) return def;
    if (v->kind == JsonKind::Bool) return v->b;
    if (v->kind == JsonKind::Number) return v->num != 0.0;
    return def;
}

double JsonValue::GetNumber(const std::string& key, double def) const {
    const JsonValue* v = Find(key);
    return (v && v->kind == JsonKind::Number) ? v->num : def;
}

int64_t JsonValue::GetInt64(const std::string& key, int64_t def) const {
    const JsonValue* v = Find(key);
    if (!v) return def;
    if (v->kind == JsonKind::Number) return static_cast<int64_t>(v->num);
    if (v->kind == JsonKind::Bool) return v->b ? 1 : 0;
    return def;
}

// ---------------------------------------------------------------- Parser

namespace {

struct Parser {
    const std::string& s;
    size_t i = 0;
    std::string err;

    explicit Parser(const std::string& text) : s(text) {}

    void SkipWs() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    }

    bool Fail(const std::string& msg) {
        if (err.empty()) err = msg + " (Position " + std::to_string(i) + ")";
        return false;
    }

    bool ParseValue(JsonValue& out) {
        SkipWs();
        if (i >= s.size()) return Fail("Unerwartetes Ende");
        char c = s[i];
        if (c == '{') return ParseObject(out);
        if (c == '[') return ParseArray(out);
        if (c == '"') { out.kind = JsonKind::String; return ParseString(out.str); }
        if (c == 't' && s.compare(i, 4, "true") == 0) { i += 4; out.kind = JsonKind::Bool; out.b = true; return true; }
        if (c == 'f' && s.compare(i, 5, "false") == 0) { i += 5; out.kind = JsonKind::Bool; out.b = false; return true; }
        if (c == 'n' && s.compare(i, 4, "null") == 0) { i += 4; out.kind = JsonKind::Null; return true; }
        return ParseNumber(out);
    }

    bool ParseNumber(JsonValue& out) {
        const char* start = s.c_str() + i;
        char* end = nullptr;
        double v = std::strtod(start, &end);
        if (end == start) return Fail("Ungueltige Zahl");
        i += static_cast<size_t>(end - start);
        out.kind = JsonKind::Number;
        out.num = v;
        return true;
    }

    bool ParseString(std::string& out) {
        // oefffendes fuehrendes " wurde schon geprueft
        ++i;
        out.clear();
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c == '\\') {
                if (i >= s.size()) return Fail("Ungueltiges Escape");
                char e = s[i++];
                switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    if (i + 4 > s.size()) return Fail("Ungueltiges \\u");
                    unsigned cp = 0;
                    for (int k = 0; k < 4; ++k) {
                        char h = s[i++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
                        else return Fail("Ungueltiges \\u-Zeichen");
                    }
                    // BMP -> UTF-8 (Surrogate-Paare werden nicht zusammengefasst;
                    // fuer das Shaper-Protokoll irrelevant).
                    if (cp < 0x80) {
                        out += static_cast<char>(cp);
                    } else if (cp < 0x800) {
                        out += static_cast<char>(0xC0 | (cp >> 6));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else {
                        out += static_cast<char>(0xE0 | (cp >> 12));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    break;
                }
                default: return Fail("Unbekanntes Escape");
                }
            } else {
                out += c;
            }
        }
        return Fail("String nicht geschlossen");
    }

    bool ParseArray(JsonValue& out) {
        ++i; // [
        out.kind = JsonKind::Array;
        SkipWs();
        if (i < s.size() && s[i] == ']') { ++i; return true; }
        while (true) {
            JsonValue item;
            if (!ParseValue(item)) return false;
            out.arr.push_back(std::move(item));
            SkipWs();
            if (i >= s.size()) return Fail("Array nicht geschlossen");
            if (s[i] == ',') { ++i; continue; }
            if (s[i] == ']') { ++i; return true; }
            return Fail("Unerwartetes Zeichen im Array");
        }
    }

    bool ParseObject(JsonValue& out) {
        ++i; // {
        out.kind = JsonKind::Object;
        SkipWs();
        if (i < s.size() && s[i] == '}') { ++i; return true; }
        while (true) {
            SkipWs();
            if (i >= s.size() || s[i] != '"') return Fail("Objekt-Key erwartet");
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (i >= s.size() || s[i] != ':') return Fail("'=' erwartet");
            ++i;
            JsonValue val;
            if (!ParseValue(val)) return false;
            out.obj.emplace_back(std::move(key), std::move(val));
            SkipWs();
            if (i >= s.size()) return Fail("Objekt nicht geschlossen");
            if (s[i] == ',') { ++i; continue; }
            if (s[i] == '}') { ++i; return true; }
            return Fail("Unerwartetes Zeichen im Objekt");
        }
    }
};

} // namespace

bool JsonParse(const std::string& text, JsonValue& out, std::string& err) {
    Parser p(text);
    out = JsonValue();
    if (!p.ParseValue(out)) { err = p.err; return false; }
    p.SkipWs();
    if (p.i != text.size()) { err = "Zusatzdaten nach JSON-Wert"; return false; }
    return true;
}

// ---------------------------------------------------------------- Escape / Builder

std::string JsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\b': o += "\\b"; break;
        case '\f': o += "\\f"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                o += buf;
            } else {
                o += c;
            }
        }
    }
    return o;
}

namespace {
std::string RenderNumber(double v) {
    if (std::isfinite(v) && v == std::floor(v) && std::abs(v) < 1e15) {
        std::ostringstream os;
        os << static_cast<long long>(v);
        return os.str();
    }
    std::ostringstream os;
    os.precision(10);
    os << v;
    return os.str();
}
} // namespace

void JsonOut::Add(const std::string& key, const std::string& renderedValue) {
    if (!m_first) m_body += ',';
    m_first = false;
    m_body += '"';
    m_body += JsonEscape(key);
    m_body += "\":";
    m_body += renderedValue;
}

JsonOut& JsonOut::operator()(const std::string& key, bool v) {
    Add(key, v ? "true" : "false");
    return *this;
}
JsonOut& JsonOut::operator()(const std::string& key, int v) {
    Add(key, std::to_string(v));
    return *this;
}
JsonOut& JsonOut::operator()(const std::string& key, int64_t v) {
    Add(key, std::to_string(v));
    return *this;
}
JsonOut& JsonOut::operator()(const std::string& key, double v) {
    Add(key, RenderNumber(v));
    return *this;
}
JsonOut& JsonOut::operator()(const std::string& key, const char* v) {
    Add(key, "\"" + JsonEscape(v ? v : "") + "\"");
    return *this;
}
JsonOut& JsonOut::operator()(const std::string& key, const std::string& v) {
    Add(key, "\"" + JsonEscape(v) + "\"");
    return *this;
}
JsonOut& JsonOut::Raw(const std::string& key, const std::string& rawJson) {
    Add(key, rawJson.empty() ? "null" : rawJson);
    return *this;
}

std::string JsonOut::Dump() const {
    return "{" + m_body + "}";
}

} // namespace limitssenet
