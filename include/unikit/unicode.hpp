#pragma once

// unikit — dependency-free Unicode utilities (C++23, standard library only).
//
// Behaviour and API notes: README.md.  Standard library only, header only.
//
// Conventions
//  * "wide" text means std::basic_string<C> with C in {char16_t, char32_t, wchar_t}.
//    sizeof(C)==2 is UTF-16 (Windows wchar_t), sizeof(C)==4 is UTF-32 (Linux wchar_t).
//  * UTF-8 text is std::string / std::string_view (char).
//  * Conversions APPEND to the output (so callers can build documents in one buffer).
//    On a Strict failure the output is restored to its original size.
//  * Invalid-sequence handling follows the WHATWG / CPython "maximal subpart" rule, i.e. one
//    U+FFFD per maximal invalid prefix.  This is NOT the same count as Windows
//    MultiByteToWideChar (e.g. ED A0 80 -> 3 here, 2 there); see README.md.

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// namespace unikit: UTF-8 / UTF-16 / UTF-32 validation, counting, conversion and code-point indexing.
// Time: every function below is O(n) in its input unless stated otherwise; no function allocates except the
// conversions (output buffer, one allocation) and CodePointIndex (O(pairs) memory).
namespace unikit {

static_assert(sizeof(wchar_t) == 2 || sizeof(wchar_t) == 4,
              "unikit requires wchar_t to be either UTF-16 or UTF-32");

// Replacement character U+FFFD / largest code point / "not found" index / whether wchar_t is UTF-16.  Time: O(1).
inline constexpr char32_t kReplacementChar = 0xFFFD;
inline constexpr char32_t kMaxCodePoint = 0x10FFFF;
inline constexpr std::size_t npos = static_cast<std::size_t>(-1);
inline constexpr bool kWideIsUtf16 = sizeof(wchar_t) == 2;

// Concept: the three wide code-unit types accepted by this library.  Time: compile-time only.
template <class C>
concept WideUnit = std::same_as<C, char16_t> || std::same_as<C, char32_t> || std::same_as<C, wchar_t>;

// Surrogate / scalar-value classification of one code point.  Time: O(1).
constexpr bool is_high_surrogate(char32_t c) noexcept { return c >= 0xD800 && c <= 0xDBFF; }
constexpr bool is_low_surrogate(char32_t c) noexcept { return c >= 0xDC00 && c <= 0xDFFF; }
constexpr bool is_surrogate(char32_t c) noexcept { return c >= 0xD800 && c <= 0xDFFF; }
constexpr bool is_scalar_value(char32_t c) noexcept { return c <= kMaxCodePoint && !is_surrogate(c); }

// Unit -> unsigned code unit value (wchar_t may be signed on some platforms).  Time: O(1).
template <WideUnit C>
constexpr char32_t unit_value(C c) noexcept {
    return static_cast<char32_t>(static_cast<std::make_unsigned_t<C>>(c));
}

// Policy: how conversions treat invalid input.  Time: n/a.
enum class Policy : unsigned char {
    Strict,   // invalid input -> failure (output restored, error_pos set)
    Replace,  // invalid input -> U+FFFD (one per maximal invalid subpart)
};

// Result of a conversion: ok flag, first error position (Strict) and U+FFFD count (Replace).  Time: n/a.
struct Result {
    bool ok = true;
    std::size_t error_pos = npos;  // Strict failure: input unit index where the first invalid sequence starts
    std::size_t replaced = 0;      // Replace: number of U+FFFD emitted
    explicit operator bool() const noexcept { return ok; }
};

// EncodingError: thrown by the throwing wrappers on a Strict failure; carries the input unit index.  Time: O(1).
class EncodingError : public std::runtime_error {
public:
    explicit EncodingError(std::size_t pos)
        : std::runtime_error("invalid Unicode text at unit " + std::to_string(pos)), position_(pos) {}
    std::size_t position() const noexcept { return position_; }

private:
    std::size_t position_;
};

// namespace detail: decoding primitives shared by the public functions; not part of the API.
namespace detail {

// Sentinel returned by the decoders for an invalid sequence.  Time: O(1).
inline constexpr char32_t kBad = 0xFFFFFFFFu;

// Decodes one scalar value from s[i], advancing i.  On an invalid sequence returns kBad and advances i
// past the maximal invalid prefix (always >= 1 byte; the first offending byte is not consumed).
// Time: O(1) (at most 4 bytes).  Precondition: i < s.size().
constexpr char32_t decode_utf8_one(std::string_view s, std::size_t& i) noexcept {
    const unsigned char b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
        ++i;
        return b0;
    }
    unsigned need = 0;
    unsigned char lo = 0x80, hi = 0xBF;
    char32_t cp = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        need = 1;
        cp = b0 & 0x1Fu;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        need = 2;
        cp = b0 & 0x0Fu;
        if (b0 == 0xE0) lo = 0xA0;       // no overlongs
        else if (b0 == 0xED) hi = 0x9F;  // no surrogates
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        need = 3;
        cp = b0 & 0x07u;
        if (b0 == 0xF0) lo = 0x90;       // no overlongs
        else if (b0 == 0xF4) hi = 0x8F;  // <= U+10FFFF
    } else {
        ++i;  // 80..C1, F5..FF
        return kBad;
    }
    std::size_t j = i + 1;
    for (unsigned k = 0; k < need; ++k, ++j) {
        if (j >= s.size()) {  // truncated at end of input
            i = j;
            return kBad;
        }
        const unsigned char b = static_cast<unsigned char>(s[j]);
        if (b < lo || b > hi) {
            i = j;  // b is not consumed
            return kBad;
        }
        lo = 0x80;
        hi = 0xBF;
        cp = (cp << 6) | (b & 0x3Fu);
    }
    i = j;
    return cp;
}

// Reads one scalar from wide text at in[i], advancing i; kBad for an invalid unit (lone surrogate / non-scalar),
// consuming exactly one unit.  Time: O(1).  Precondition: i < in.size().
template <WideUnit C>
constexpr char32_t decode_wide_one(std::basic_string_view<C> in, std::size_t& i) noexcept {
    const char32_t c = unit_value(in[i]);
    if constexpr (sizeof(C) == 4) {
        ++i;
        return is_scalar_value(c) ? c : kBad;
    } else {
        if (!is_surrogate(c)) {
            ++i;
            return c;
        }
        if (is_high_surrogate(c) && i + 1 < in.size()) {
            const char32_t d = unit_value(in[i + 1]);
            if (is_low_surrogate(d)) {
                i += 2;
                return 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
            }
        }
        ++i;
        return kBad;
    }
}

}  // namespace detail

// ---------------------------------------------------------------------------------------------------------
// Validation / counting (no allocation)
// ---------------------------------------------------------------------------------------------------------

// Index of the first invalid UTF-8 sequence, or npos if the whole text is valid.
// Time: O(n), n = bytes.  Space: O(1).
constexpr std::size_t validate_utf8(std::string_view s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        if (static_cast<unsigned char>(s[i]) < 0x80) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        if (detail::decode_utf8_one(s, i) == detail::kBad) return start;
    }
    return npos;
}

// True when s is well-formed UTF-8.  Time: O(n).  Space: O(1).
constexpr bool is_valid_utf8(std::string_view s) noexcept { return validate_utf8(s) == npos; }

// Index of the first lone surrogate (UTF-16) / non-scalar value (UTF-32), or npos.  Time: O(n).  Space: O(1).
template <WideUnit C>
constexpr std::size_t validate_wide(std::basic_string_view<C> s) noexcept {
    std::size_t i = 0;
    while (i < s.size()) {
        const std::size_t start = i;
        if (detail::decode_wide_one<C>(s, i) == detail::kBad) return start;
    }
    return npos;
}

// Number of code points; every invalid unit counts as one code point (what Policy::Replace would produce).
// Time: O(n).  Space: O(1).
template <WideUnit C>
constexpr std::size_t count_code_points(std::basic_string_view<C> s) noexcept {
    std::size_t n = 0, i = 0;
    while (i < s.size()) {
        detail::decode_wide_one<C>(s, i);
        ++n;
    }
    return n;
}

// Number of code points of the UTF-8 text under Policy::Replace semantics.  Time: O(n).  Space: O(1).
constexpr std::size_t count_code_points_utf8(std::string_view s) noexcept {
    std::size_t n = 0, i = 0;
    while (i < s.size()) {
        detail::decode_utf8_one(s, i);
        ++n;
    }
    return n;
}

// Drops a leading UTF-8 BOM (EF BB BF) if present; the result is a view into s.  Time: O(1).
constexpr std::string_view strip_utf8_bom(std::string_view s) noexcept {
    return s.starts_with("\xEF\xBB\xBF") ? s.substr(3) : s;
}

// ---------------------------------------------------------------------------------------------------------
// Conversions (append semantics)
// ---------------------------------------------------------------------------------------------------------

// Implementation notes: both directions use std::string::resize_and_overwrite so the
// output is written through a raw pointer, and ASCII runs are moved 8 bytes at a time.  utf8_to_wide and
// wide_to_utf8 / wide_to_utf32 run a counting pass first so the result is allocated exactly once.

// UTF-8 -> wide, appended to out.  Time: O(n), n = bytes.  Space: O(n) output (amortized by the append).
template <WideUnit C>
Result utf8_to_wide(std::string_view in, std::basic_string<C>& out, Policy policy = Policy::Strict) {
    Result r;
    const std::size_t base = out.size();
    const bool strict = (policy == Policy::Strict);
    std::size_t total = 0;
    for (std::size_t i = 0; i < in.size();) {
        if (static_cast<unsigned char>(in[i]) < 0x80) {
            while (i + 8 <= in.size()) {  // ASCII run, one unit per byte
                std::uint64_t w;
                std::memcpy(&w, in.data() + i, 8);
                if (w & 0x8080808080808080ull) break;
                total += 8;
                i += 8;
            }
            while (i < in.size() && static_cast<unsigned char>(in[i]) < 0x80) {
                ++total;
                ++i;
            }
            continue;
        }
        const std::size_t start = i;
        const char32_t cp = detail::decode_utf8_one(in, i);
        if (cp == detail::kBad) {
            if (strict) {
                r.ok = false;
                r.error_pos = start;
                return r;
            }
            ++r.replaced;
            ++total;
        } else {
            total += sizeof(C) == 4 || cp < 0x10000 ? 1 : 2;
        }
    }
    out.resize_and_overwrite(base + total, [&](C* buf, std::size_t) -> std::size_t {
        C* p = buf + base;
        const char* d = in.data();
        const std::size_t n = in.size();
        std::size_t i = 0;
        while (i < n) {
            while (i + 8 <= n) {  // ASCII run
                std::uint64_t w;
                std::memcpy(&w, d + i, 8);
                if (w & 0x8080808080808080ull) break;
                for (int k = 0; k < 8; ++k) p[k] = static_cast<C>(static_cast<unsigned char>(d[i + k]));
                p += 8;
                i += 8;
            }
            if (i >= n) break;
            const unsigned char b = static_cast<unsigned char>(d[i]);
            if (b < 0x80) {
                *p++ = static_cast<C>(b);
                ++i;
                continue;
            }
            const std::size_t start = i;
            const char32_t cp = detail::decode_utf8_one(in, i);
            if (cp == detail::kBad) {
                if (strict) {
                    r.ok = false;
                    r.error_pos = start;
                    return base;  // restore the original size
                }
                *p++ = static_cast<C>(kReplacementChar);
            } else if (sizeof(C) == 4 || cp < 0x10000) {
                *p++ = static_cast<C>(cp);
            } else {
                const char32_t v = cp - 0x10000;
                *p++ = static_cast<C>(0xD800 + (v >> 10));
                *p++ = static_cast<C>(0xDC00 + (v & 0x3FF));
            }
        }
        return static_cast<std::size_t>(p - buf);
    });
    return r;
}

// Wide -> UTF-8, appended to out (out is untouched on a Strict failure).
// Time: O(n), n = units (two passes).  Space: O(output) allocated once.
template <WideUnit C>
Result wide_to_utf8(std::basic_string_view<C> in, std::string& out, Policy policy = Policy::Strict) {
    Result r;
    const std::size_t n = in.size();
    // pass 1: output size, first error, replacement count
    std::size_t total = 0;
    for (std::size_t i = 0; i < n;) {
        if (unit_value(in[i]) < 0x80) {
            ++total;
            ++i;
            continue;
        }
        const std::size_t start = i;
        const char32_t cp = detail::decode_wide_one<C>(in, i);
        if (cp == detail::kBad) {
            if (policy == Policy::Strict) {
                r.ok = false;
                r.error_pos = start;
                return r;  // out untouched
            }
            ++r.replaced;
            total += 3;  // U+FFFD
        } else {
            total += cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        }
    }
    const std::size_t base = out.size();
    out.resize_and_overwrite(base + total, [&](char* buf, std::size_t) -> std::size_t {
        char* p = buf + base;
        std::size_t i = 0;
        while (i < n) {
            constexpr std::size_t chunk = 8 / sizeof(C);
            while (i + chunk <= n) {  // ASCII run
                std::uint64_t w;
                std::memcpy(&w, in.data() + i, 8);
                if (w & (sizeof(C) == 2 ? 0xFF80FF80FF80FF80ull : 0xFFFFFF80FFFFFF80ull)) break;
                for (std::size_t k = 0; k < chunk; ++k) p[k] = static_cast<char>(unit_value(in[i + k]));
                p += chunk;
                i += chunk;
            }
            if (i >= n) break;
            if (unit_value(in[i]) < 0x80) {
                *p++ = static_cast<char>(unit_value(in[i]));
                ++i;
                continue;
            }
            const char32_t cp = [&] {
                const char32_t v = detail::decode_wide_one<C>(in, i);
                return v == detail::kBad ? kReplacementChar : v;  // Strict errors were rejected in pass 1
            }();
            if (cp < 0x800) {
                *p++ = static_cast<char>(0xC0 | (cp >> 6));
                *p++ = static_cast<char>(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                *p++ = static_cast<char>(0xE0 | (cp >> 12));
                *p++ = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                *p++ = static_cast<char>(0x80 | (cp & 0x3F));
            } else {
                *p++ = static_cast<char>(0xF0 | (cp >> 18));
                *p++ = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                *p++ = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                *p++ = static_cast<char>(0x80 | (cp & 0x3F));
            }
        }
        return static_cast<std::size_t>(p - buf);
    });
    return r;
}

// Wide -> UTF-32, appended to out (out is untouched on a Strict failure).  No UTF-8 intermediate.
// Units below the surrogate range are handled inline.
// Time: O(n), n = units (two passes).  Space: O(code points) allocated once.
template <WideUnit C>
Result wide_to_utf32(std::basic_string_view<C> in, std::u32string& out, Policy policy = Policy::Strict) {
    Result r;
    const std::size_t n = in.size();
    // pass 1: output size, first error, replacement count
    std::size_t total = 0;
    for (std::size_t i = 0; i < n; ++total) {
        if (unit_value(in[i]) < 0xD800) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        if (detail::decode_wide_one<C>(in, i) == detail::kBad) {
            if (policy == Policy::Strict) {
                r.ok = false;
                r.error_pos = start;
                return r;  // out untouched
            }
            ++r.replaced;
        }
    }
    const std::size_t base = out.size();
    out.resize_and_overwrite(base + total, [&](char32_t* buf, std::size_t) noexcept {
        char32_t* p = buf + base;
        for (std::size_t i = 0; i < n;) {
            const char32_t u = unit_value(in[i]);
            if (u < 0xD800) {
                *p++ = u;
                ++i;
                continue;
            }
            const char32_t c = detail::decode_wide_one<C>(in, i);
            *p++ = c == detail::kBad ? kReplacementChar : c;  // Strict errors were rejected in pass 1
        }
        return static_cast<std::size_t>(p - buf);
    });
    return r;
}

// Convenience wrappers on the platform wide type.  Strict failures throw EncodingError.
// to_wide: UTF-8 -> std::wstring.  Time: O(n).  Space: O(n).
inline std::wstring to_wide(std::string_view in, Policy policy = Policy::Strict) {
    std::wstring out;
    const Result r = utf8_to_wide<wchar_t>(in, out, policy);
    if (!r.ok) throw EncodingError(r.error_pos);
    return out;
}

// to_utf8: std::wstring_view -> UTF-8.  Time: O(n).  Space: O(n).
inline std::string to_utf8(std::wstring_view in, Policy policy = Policy::Strict) {
    std::string out;
    const Result r = wide_to_utf8<wchar_t>(in, out, policy);
    if (!r.ok) throw EncodingError(r.error_pos);
    return out;
}

// ---------------------------------------------------------------------------------------------------------
// Code point <-> code unit index mapping
// ---------------------------------------------------------------------------------------------------------

// Maps between code-unit offsets (what Motion index/length use) and code-point offsets (what Python str uses).
// Immutable after construction => safe to share between threads.
// Space: O(p), p = number of surrogate pairs (0 on the identity fast path).
//  * UTF-32 text, or UTF-16 text without surrogate pairs: identity, no allocation (identity() == true).
//  * Otherwise one sorted array of the unit index of every valid pair's high surrogate: O(log pairs) per query.
// A lone surrogate counts as one code point (consistent with Policy::Replace).
template <WideUnit C>
class CodePointIndex {
public:
    // Empty index (identity, size 0).  Time: O(1).
    CodePointIndex() = default;

    // Builds the index from text.  Time: O(n), n = units.  Space: O(p).

    explicit CodePointIndex(std::basic_string_view<C> text) : units_(text.size()) {
        if constexpr (sizeof(C) == 2) {
            for (std::size_t i = 0; i + 1 < text.size(); ++i) {
                if (is_high_surrogate(unit_value(text[i])) && is_low_surrogate(unit_value(text[i + 1]))) {
                    high_.emplace_back(i);
                    ++i;  // skip the low surrogate
                }
            }
        }
    }

    // True when unit offsets equal code-point offsets.  Time: O(1).
    bool identity() const noexcept { return high_.empty(); }
    // Text length in units / in code points.  Time: O(1).
    std::size_t unit_size() const noexcept { return units_; }
    std::size_t code_point_size() const noexcept { return units_ - high_.size(); }

    // Number of code points that start before unit offset u (u is clamped to unit_size()).
    // For u on a code-point boundary this is the code-point index of u.  Time: O(log p).
    std::size_t unit_to_cp(std::size_t u) const noexcept {
        if (u >= units_) return code_point_size();
        if (high_.empty() || u == 0) return u;
        // low surrogates fully before u: pairs with high + 1 < u
        const auto it = std::lower_bound(high_.begin(), high_.end(), u - 1);
        return u - static_cast<std::size_t>(it - high_.begin());
    }

    // Unit offset of code point index cp (clamped to code_point_size()).  Time: O(log p).
    std::size_t cp_to_unit(std::size_t cp) const noexcept {
        if (cp >= code_point_size()) return units_;
        std::size_t lo = 0, hi = high_.size();
        while (lo < hi) {  // first pair whose cp position (high - j) is >= cp; positions are strictly increasing
            const std::size_t mid = lo + (hi - lo) / 2;
            if (high_[mid] - mid < cp) lo = mid + 1;
            else hi = mid;
        }
        return cp + lo;
    }

    // false when u points at the low surrogate of a valid pair.  Time: O(log p).
    bool is_boundary(std::size_t u) const noexcept {
        if (u == 0 || u >= units_ || high_.empty()) return true;
        return !std::binary_search(high_.begin(), high_.end(), u - 1);
    }

private:
    std::size_t units_ = 0;
    std::vector<std::size_t> high_;
};

}  // namespace unikit
