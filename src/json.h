// Lector de JSON mínimo: lo justo para entender la salida de pdfannots.
#pragma once

#include <cwchar>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace json {

struct Value {
    std::wstring str;                     // si es texto
    double num = 0;                       // si es número
    std::vector<Value> items;             // si es una lista
    std::map<std::wstring, Value> fields; // si es un objeto

    std::wstring text(const std::wstring& key) const {
        auto it = fields.find(key);
        return it == fields.end() ? L"" : it->second.str;
    }
    double number(const std::wstring& key) const {
        auto it = fields.find(key);
        return it == fields.end() ? 0 : it->second.num;
    }
};

class Parser {
public:
    explicit Parser(const std::wstring& s) : s_(s) {}

    Value parse() {
        Value v = value();
        skip();
        if (i_ != s_.size()) fail();
        return v;
    }

private:
    const std::wstring& s_;
    size_t i_ = 0;

    [[noreturn]] static void fail() { throw std::runtime_error("JSON no válido"); }
    void skip() { while (i_ < s_.size() && (s_[i_] == L' ' || s_[i_] == L'\n' || s_[i_] == L'\r' || s_[i_] == L'\t')) ++i_; }
    wchar_t peek() { skip(); if (i_ >= s_.size()) fail(); return s_[i_]; }
    void expect(wchar_t c) { if (peek() != c) fail(); ++i_; }
    bool accept(wchar_t c) { if (peek() != c) return false; ++i_; return true; }
    bool word(const wchar_t* w) {
        const size_t n = wcslen(w);
        if (s_.compare(i_, n, w) != 0) return false;
        i_ += n;
        return true;
    }

    Value value() {
        Value v;
        const wchar_t c = peek();
        if (c == L'"') {
            v.str = string();
        } else if (c == L'[') {
            ++i_;
            if (accept(L']')) return v;
            do v.items.push_back(value()); while (accept(L','));
            expect(L']');
        } else if (c == L'{') {
            ++i_;
            if (accept(L'}')) return v;
            do {
                if (peek() != L'"') fail();
                std::wstring key = string();
                expect(L':');
                v.fields[key] = value();
            } while (accept(L','));
            expect(L'}');
        } else if (!word(L"null") && !word(L"true") && !word(L"false")) {
            wchar_t* end = nullptr;
            v.num = wcstod(s_.c_str() + i_, &end);
            const size_t next = end - s_.c_str();
            if (next == i_) fail();
            i_ = next;
        }
        return v;
    }

    std::wstring string() {
        std::wstring out;
        ++i_;  // comilla inicial
        while (true) {
            if (i_ >= s_.size()) fail();
            wchar_t c = s_[i_++];
            if (c == L'"') return out;
            if (c != L'\\') { out += c; continue; }
            if (i_ >= s_.size()) fail();
            c = s_[i_++];
            switch (c) {
                case L'n': out += L'\n'; break;
                case L't': out += L'\t'; break;
                case L'r': out += L'\r'; break;
                case L'b': case L'f': break;
                case L'u':
                    if (i_ + 4 > s_.size()) fail();
                    out += static_cast<wchar_t>(wcstoul(s_.substr(i_, 4).c_str(), nullptr, 16));
                    i_ += 4;
                    break;
                default: out += c;
            }
        }
    }
};

inline Value parse(const std::wstring& s) { return Parser(s).parse(); }

}  // namespace json
