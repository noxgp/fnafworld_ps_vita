// FNaF3 Vita port - Clickteam Fusion runtime subset
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <algorithm>
#include <functional>

void logf_(const char* fmt, ...);
#define LOG(...) logf_(__VA_ARGS__)

std::string data_path(const char* name);   // read-only game data dir
std::string save_path(const char* name);   // writable save dir
uint64_t now_ms();

struct Value {   // a number costs nothing to make or copy; the string is allocated only for strings
    enum T : uint8_t { INT = 0, DBL = 1, STR = 2 };
    T t = INT;
    int i = 0;
    union { double d; std::string* ps; };
    Value() : d(0) {}
    Value(int v) : i(v), d(0) {}
    Value(double v) : t(DBL), d(v) {}
    Value(const std::string& v) : t(STR) { ps = new std::string(v); }
    Value(const char* v) : t(STR) { ps = new std::string(v); }
    Value(const Value& o) : t(o.t), i(o.i) { if (t == STR) ps = new std::string(*o.ps); else d = o.d; }
    Value(Value&& o) noexcept : t(o.t), i(o.i) { if (t == STR) { ps = o.ps; o.t = INT; o.d = 0; } else d = o.d; }
    Value& operator=(const Value& o) { if (this != &o) { if (t == STR || o.t == STR) { Value c(o); swap(c); } else { t = o.t; i = o.i; d = o.d; } } return *this; }
    Value& operator=(Value&& o) noexcept { if (this != &o) { if (t == STR || o.t == STR) swap(o); else { t = o.t; i = o.i; d = o.d; } } return *this; }
    ~Value() { if (t == STR) delete ps; }
    void swap(Value& o) noexcept { char b[sizeof(Value)]; memcpy(b, (void*)this, sizeof b); memcpy((void*)this, (void*)&o, sizeof b); memcpy((void*)&o, b, sizeof b); }
    int getInt() const { return t == INT ? i : (t == DBL ? (int)d : 0); }
    double getDouble() const { return t == INT ? (double)i : (t == DBL ? d : 0.0); }
    const std::string& getString() const { static std::string e; return t == STR ? *ps : e; }
    bool isNum() const { return t != STR; }
};

// comparisons used by Clickteam (cmp codes): 0 =, 1 <>, 2 <=, 3 <, 4 >=, 5 >
bool compareValues(const Value& a, const Value& b, int cmp);
inline bool compareInts(int a, int b, int cmp) {
    switch (cmp) {
        case 0: return a == b; case 1: return a != b; case 2: return a <= b;
        case 3: return a < b; case 4: return a >= b; case 5: return a > b;
    }
    return false;
}

std::string lower(const std::string& s);
std::string fmt_double(double d);
