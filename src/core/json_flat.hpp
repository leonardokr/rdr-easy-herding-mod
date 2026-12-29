#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

/**
 * Strict flat JSON object parser supporting UTF-8 strings and \uXXXX escape sequences.
 */
namespace JsonFlat {

inline void appendUtf8CodePoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

inline bool parseHex4(const std::string& s, size_t pos, uint16_t& outVal) {
    if (pos + 4 > s.size()) return false;
    uint16_t val = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = s[pos + i];
        uint16_t d = 0;
        if (c >= '0' && c <= '9') d = static_cast<uint16_t>(c - '0');
        else if (c >= 'a' && c <= 'f') d = static_cast<uint16_t>(10 + c - 'a');
        else if (c >= 'A' && c <= 'F') d = static_cast<uint16_t>(10 + c - 'A');
        else return false;
        val = static_cast<uint16_t>((val << 4) | d);
    }
    outVal = val;
    return true;
}

inline void skipWhitespace(const std::string& s, size_t& pos) {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
        ++pos;
    }
}

inline bool parseString(const std::string& s, size_t& pos, std::string& outUtf8) {
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    outUtf8.clear();

    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '"') return true;
        if (c == '\\') {
            if (pos >= s.size()) return false;
            char esc = s[pos++];
            switch (esc) {
                case '"':  outUtf8.push_back('"');  break;
                case '\\': outUtf8.push_back('\\'); break;
                case '/':  outUtf8.push_back('/');  break;
                case 'b':  outUtf8.push_back('\b'); break;
                case 'f':  outUtf8.push_back('\f'); break;
                case 'n':  outUtf8.push_back('\n'); break;
                case 'r':  outUtf8.push_back('\r'); break;
                case 't':  outUtf8.push_back('\t'); break;
                case 'u': {
                    uint16_t u1 = 0;
                    if (!parseHex4(s, pos, u1)) return false;
                    pos += 4;
                    uint32_t cp = u1;
                    if (u1 >= 0xD800u && u1 <= 0xDBFFu && pos + 6 <= s.size() &&
                        s[pos] == '\\' && s[pos + 1] == 'u') {
                        uint16_t u2 = 0;
                        if (parseHex4(s, pos + 2, u2) && u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                            pos += 6;
                            cp = 0x10000u + ((static_cast<uint32_t>(u1 - 0xD800u) << 10) | static_cast<uint32_t>(u2 - 0xDC00u));
                        }
                    }
                    appendUtf8CodePoint(outUtf8, cp);
                    break;
                }
                default:
                    return false;
            }
        } else {
            outUtf8.push_back(c);
        }
    }
    return false;
}

inline bool parseObject(const std::string& utf8Content,
                        std::unordered_map<std::string, std::string>& outMap,
                        std::string& outError) {
    outMap.clear();
    outError.clear();

    size_t pos = 0;
    if (utf8Content.size() >= 3 &&
        static_cast<unsigned char>(utf8Content[0]) == 0xEF &&
        static_cast<unsigned char>(utf8Content[1]) == 0xBB &&
        static_cast<unsigned char>(utf8Content[2]) == 0xBF) {
        pos = 3;
    }

    skipWhitespace(utf8Content, pos);
    if (pos >= utf8Content.size() || utf8Content[pos] != '{') {
        outError = "Invalid JSON: expected '{' at start of file.";
        return false;
    }
    ++pos;

    while (pos < utf8Content.size()) {
        skipWhitespace(utf8Content, pos);
        if (pos >= utf8Content.size()) {
            outError = "Invalid JSON: unexpected end of file.";
            outMap.clear();
            return false;
        }
        if (utf8Content[pos] == '}') {
            ++pos;
            skipWhitespace(utf8Content, pos);
            if (pos != utf8Content.size()) {
                outError = "Invalid JSON: unexpected trailing tokens after '}'.";
                outMap.clear();
                return false;
            }
            return true;
        }

        std::string key;
        if (!parseString(utf8Content, pos, key)) {
            outError = "Invalid JSON: expected string key.";
            outMap.clear();
            return false;
        }

        skipWhitespace(utf8Content, pos);
        if (pos >= utf8Content.size() || utf8Content[pos] != ':') {
            outError = "Invalid JSON: expected ':' after key '" + key + "'.";
            outMap.clear();
            return false;
        }
        ++pos;

        skipWhitespace(utf8Content, pos);
        std::string valUtf8;
        if (!parseString(utf8Content, pos, valUtf8)) {
            outError = "Invalid JSON: expected string value for key '" + key + "'.";
            outMap.clear();
            return false;
        }

        outMap[key] = valUtf8;

        skipWhitespace(utf8Content, pos);
        if (pos < utf8Content.size() && utf8Content[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < utf8Content.size() && utf8Content[pos] == '}') {
            ++pos;
            skipWhitespace(utf8Content, pos);
            if (pos != utf8Content.size()) {
                outError = "Invalid JSON: unexpected trailing tokens after '}'.";
                outMap.clear();
                return false;
            }
            return true;
        }

        outError = "Invalid JSON: expected ',' or '}' after key '" + key + "'.";
        outMap.clear();
        return false;
    }

    outError = "Invalid JSON: unterminated object.";
    outMap.clear();
    return false;
}

}
