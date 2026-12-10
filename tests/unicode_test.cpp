#include "unikit/unicode.hpp"

#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"

using namespace unikit;
using namespace std::string_view_literals;

namespace {

std::string_view trim(std::string_view value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    return value;
}

std::uint8_t parse_hex_byte(std::string_view h, std::size_t pos) {
    if (pos + 2 > h.size()) throw std::runtime_error("truncated hexadecimal byte");
    unsigned int value = 0;
    const auto [ptr, ec] = std::from_chars(h.data() + pos, h.data() + pos + 2, value, 16);
    if (ec != std::errc{} || ptr != h.data() + pos + 2 || value > 0xFF)
        throw std::runtime_error("invalid hexadecimal byte");
    return static_cast<std::uint8_t>(value);
}

std::string unhex(const std::string& h) {
    std::string out;
    if (h == "-") return out;
    if (h.size() % 2 != 0) throw std::runtime_error("odd-length hexadecimal field");
    out.reserve(h.size() / 2);
    for (std::size_t i = 0; i < h.size(); i += 2) out.push_back(static_cast<char>(parse_hex_byte(h, i)));
    return out;
}

long long parse_integer(std::string_view value) {
    value = trim(value);
    long long result = 0;
    const auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (ec != std::errc{} || ptr != value.data() + value.size())
        throw std::runtime_error("invalid integer field");
    return result;
}

template <class C>
std::basic_string<C> units_from_le(const std::string& raw) {
    std::basic_string<C> out;
    for (std::size_t i = 0; i + sizeof(C) <= raw.size(); i += sizeof(C)) {
        std::uint32_t v = 0;
        for (std::size_t k = 0; k < sizeof(C); ++k) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(raw[i + k])) << (8 * k);
        out.push_back(static_cast<C>(v));
    }
    return out;
}

template <class C>
std::string le_from_units(const std::basic_string<C>& u) {
    std::string out;
    for (C c : u) {
        const std::uint32_t v = static_cast<std::uint32_t>(c);
        for (std::size_t k = 0; k < sizeof(C); ++k) out.push_back(static_cast<char>((v >> (8 * k)) & 0xFF));
    }
    return out;
}

std::vector<std::vector<std::string>> read_rows(const std::string& path, std::size_t column_count) {
    std::ifstream f(path);
    std::vector<std::vector<std::string>> rows;
    std::string line;
    if (!f) throw std::runtime_error("cannot open " + path);
    std::size_t line_number = 0;
    while (std::getline(f, line)) {
        ++line_number;
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string c;
        while (std::getline(ss, c, '\t')) cols.push_back(c);
        if (cols.size() != column_count)
            throw std::runtime_error(path + ":" + std::to_string(line_number) + ": expected " +
                                     std::to_string(column_count) + " columns, got " +
                                     std::to_string(cols.size()));
        rows.push_back(std::move(cols));
    }
    if (f.bad()) throw std::runtime_error("failed while reading " + path);
    return rows;
}

void test_vectors(const std::string& dir) {
    // UTF-8 -> UTF-16 / UTF-32 (oracle: CPython)
    for (const auto& r : read_rows(dir + "/utf8_vectors.txt", 4)) {
        const std::string in = unhex(r[0]);
        const std::string want16 = unhex(r[1]), want32 = unhex(r[2]);
        const long long err = parse_integer(r[3]);

        std::u16string o16;
        const Result r16 = utf8_to_wide<char16_t>(in, o16, Policy::Replace);
        CHECK(r16.ok);
        CHECK(le_from_units(o16) == want16);
        std::u32string o32;
        const Result r32 = utf8_to_wide<char32_t>(in, o32, Policy::Replace);
        CHECK(r32.ok);
        CHECK(le_from_units(o32) == want32);
        std::wstring ow;
        CHECK(utf8_to_wide<wchar_t>(in, ow, Policy::Replace).ok);
        CHECK(static_cast<std::size_t>(count_code_points<wchar_t>(ow)) == count_code_points_utf8(in));

        CHECK(count_code_points<char32_t>(o32) == o32.size());
        CHECK(count_code_points_utf8(in) == o32.size());

        // Strict
        std::u16string s16 = u"keep";
        const Result st = utf8_to_wide<char16_t>(in, s16, Policy::Strict);
        if (err < 0) {
            CHECK(st.ok);
            CHECK(s16 == u"keep" + o16);
            CHECK(is_valid_utf8(in));
        } else {
            CHECK(!st.ok);
            CHECK(st.error_pos == static_cast<std::size_t>(err));
            CHECK(s16 == u"keep");  // restored
            CHECK(validate_utf8(in) == static_cast<std::size_t>(err));
        }
        // Valid text round-trips; invalid text becomes the replacement text, which round-trips.
        std::string back;
        CHECK(wide_to_utf8<char16_t>(o16, back, Policy::Strict).ok);
        std::u16string again;
        CHECK(utf8_to_wide<char16_t>(back, again, Policy::Strict).ok);
        CHECK(again == o16);
        if (err < 0) CHECK(back == in);
    }
    // UTF-16 -> UTF-8
    for (const auto& r : read_rows(dir + "/utf16_vectors.txt", 3)) {
        const std::u16string in = units_from_le<char16_t>(unhex(r[0]));
        const std::string want = unhex(r[1]);
        const long long err = parse_integer(r[2]);
        std::string out;
        CHECK(wide_to_utf8<char16_t>(in, out, Policy::Replace).ok);
        CHECK(out == want);
        std::string strict = "keep";
        const Result st = wide_to_utf8<char16_t>(in, strict, Policy::Strict);
        if (err < 0) {
            CHECK(st.ok);
            CHECK(strict == "keep" + want);
        } else {
            CHECK(!st.ok);
            CHECK(st.error_pos == static_cast<std::size_t>(err));
            CHECK(strict == "keep");
        }
        CHECK(validate_wide<char16_t>(in) == (err < 0 ? npos : static_cast<std::size_t>(err)));
    }
    // UTF-32 -> UTF-8
    for (const auto& r : read_rows(dir + "/utf32_vectors.txt", 3)) {
        const std::u32string in = units_from_le<char32_t>(unhex(r[0]));
        const std::string want = unhex(r[1]);
        const long long err = parse_integer(r[2]);
        std::string out;
        CHECK(wide_to_utf8<char32_t>(in, out, Policy::Replace).ok);
        CHECK(out == want);
        std::string strict;
        const Result st = wide_to_utf8<char32_t>(in, strict, Policy::Strict);
        CHECK(st.ok == (err < 0));
        if (err >= 0) CHECK(st.error_pos == static_cast<std::size_t>(err));
    }
}

void test_handwritten() {
    // Replacement counts (maximal-subpart rule): ED A0 80 -> 3, E4 B8 (truncated) -> 1, F0 9F 98 -> 1.
    {
        std::u16string o;
        const Result r = utf8_to_wide<char16_t>("\xED\xA0\x80"sv, o, Policy::Replace);
        CHECK(r.replaced == 3 && o == u"���");
    }
    {
        std::u16string o;
        const Result r = utf8_to_wide<char16_t>("a\xE4\xB8"sv, o, Policy::Replace);
        CHECK(r.replaced == 1 && o == u"a�");
    }
    // Embedded NUL is preserved.
    {
        std::u16string o;
        CHECK(utf8_to_wide<char16_t>("a\0b"sv, o).ok && o.size() == 3 && o[1] == 0);
    }
    // BOM: converted like any other character; strip_utf8_bom removes it at file boundaries.
    {
        std::u16string o;
        CHECK(utf8_to_wide<char16_t>("\xEF\xBB\xBF" "a"sv, o).ok && o.size() == 2 && o[0] == 0xFEFF);
        CHECK(strip_utf8_bom("\xEF\xBB\xBF" "a"sv) == "a"sv);
        CHECK(strip_utf8_bom("a"sv) == "a"sv);
        CHECK(strip_utf8_bom(""sv).empty());
    }
    // Non-BMP encodes to a surrogate pair in UTF-16 and one unit in UTF-32.
    {
        std::u16string o16;
        std::u32string o32;
        utf8_to_wide<char16_t>("\xF0\x9F\x98\x80"sv, o16);
        utf8_to_wide<char32_t>("\xF0\x9F\x98\x80"sv, o32);
        CHECK(o16 == u"\xD83D\xDE00");
        CHECK(o32 == U"\x1F600");
    }
    // Throwing wrappers on the platform wide type.
    {
        CHECK(to_wide("abc") == L"abc");
        CHECK(to_utf8(L"abc") == "abc");
        bool threw = false;
        try {
            (void)to_wide("\xFF");
        } catch (const EncodingError& e) {
            threw = (e.position() == 0);
        }
        CHECK(threw);
        CHECK(to_wide("\xFF", Policy::Replace) == L"�");
        const std::string cjk = "\xE4\xB8\xAD\xE6\x96\x87";  // 中文
        CHECK(to_utf8(to_wide(cjk)) == cjk);
        CHECK(to_wide(cjk).size() == 2);
    }
    // Append semantics, including reserve behaviour on repeated appends.
    {
        std::wstring w;
        for (int i = 0; i < 1000; ++i) CHECK(utf8_to_wide<wchar_t>("ab", w).ok);
        CHECK(w.size() == 2000);
    }
    // Large ASCII input.
    {
        const std::string big(1 << 20, 'x');
        std::wstring w;
        CHECK(utf8_to_wide<wchar_t>(big, w).ok && w.size() == big.size());
        CHECK(to_utf8(w) == big);
    }
    CHECK(kWideIsUtf16 == (sizeof(wchar_t) == 2));
}

// Reference implementation: walk the text.
struct Naive {
    std::vector<std::size_t> cp_to_unit;  // size = cps + 1
    std::vector<std::size_t> unit_to_cp;  // size = units + 1 (number of cps starting before unit)
};

template <class C>
Naive naive_map(const std::basic_string<C>& t) {
    Naive n;
    std::size_t i = 0;
    n.unit_to_cp.assign(t.size() + 1, 0);
    std::size_t cp = 0;
    while (i < t.size()) {
        const std::size_t start = i;
        detail::decode_wide_one<C>(std::basic_string_view<C>(t), i);
        n.cp_to_unit.push_back(start);
        for (std::size_t u = start + 1; u <= i && u <= t.size(); ++u) n.unit_to_cp[u] = cp + 1;
        ++cp;
    }
    n.cp_to_unit.push_back(t.size());
    n.unit_to_cp[0] = 0;
    return n;
}

void test_index() {
    // identity cases
    {
        const std::u16string t = u"abc中";
        CodePointIndex<char16_t> idx{std::u16string_view(t)};
        CHECK(idx.identity());
        CHECK(idx.code_point_size() == 4 && idx.unit_size() == 4);
        CHECK(idx.cp_to_unit(2) == 2 && idx.unit_to_cp(3) == 3);
    }
    {
        const std::u32string t = U"a\U0001F600b";
        CodePointIndex<char32_t> idx{std::u32string_view(t)};
        CHECK(idx.identity() && idx.code_point_size() == 3);
    }
    // "a😀b😀😀c": units a,H,L,b,H,L,H,L,c = 9 units, 6 cps
    {
        const std::u16string t = u"a\U0001F600b\U0001F600\U0001F600c";
        CodePointIndex<char16_t> idx{std::u16string_view(t)};
        CHECK(!idx.identity());
        CHECK(idx.unit_size() == 9 && idx.code_point_size() == 6);
        const std::size_t cps[] = {0, 1, 3, 4, 6, 8, 9};  // cp index -> unit
        for (std::size_t cp = 0; cp <= 6; ++cp) CHECK(idx.cp_to_unit(cp) == cps[cp]);
        CHECK(idx.unit_to_cp(0) == 0 && idx.unit_to_cp(1) == 1 && idx.unit_to_cp(3) == 2 && idx.unit_to_cp(9) == 6);
        CHECK(idx.is_boundary(1) && !idx.is_boundary(2) && idx.is_boundary(3) && !idx.is_boundary(5));
        CHECK(idx.cp_to_unit(100) == 9 && idx.unit_to_cp(100) == 6);
    }
    // random property test against the naive walk (UTF-16, with lone surrogates mixed in)
    std::mt19937 rng(12345);
    const char16_t alphabet[] = {u'a', u'b', 0x4E2D, 0xD83D, 0xDE00, 0xD800, 0xDC00, 0xDBFF, 0xDFFF};
    for (int round = 0; round < 3000; ++round) {
        std::u16string t;
        const int n = static_cast<int>(rng() % 14);
        for (int i = 0; i < n; ++i) t.push_back(alphabet[rng() % std::size(alphabet)]);
        CodePointIndex<char16_t> idx{std::u16string_view(t)};
        const Naive ref = naive_map(t);
        CHECK(idx.code_point_size() == ref.cp_to_unit.size() - 1);
        CHECK(idx.code_point_size() == count_code_points<char16_t>(t));
        for (std::size_t cp = 0; cp < ref.cp_to_unit.size(); ++cp) CHECK(idx.cp_to_unit(cp) == ref.cp_to_unit[cp]);
        for (std::size_t u = 0; u <= t.size(); ++u) CHECK(idx.unit_to_cp(u) == ref.unit_to_cp[u]);
        // boundary round trip
        for (std::size_t cp = 0; cp <= idx.code_point_size(); ++cp) {
            const std::size_t u = idx.cp_to_unit(cp);
            CHECK(idx.is_boundary(u) && idx.unit_to_cp(u) == cp);
        }
    }
}

// wide_to_utf32 must agree with the two-step conversion through UTF-8, including errors.
template <class C>
void test_wide_to_utf32_units() {
    const char32_t pool[] = {0x41, 0, 0x7F, 0x800, 0xD7FF, 0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xE000, 0xFFFF,
                             0x10000, 0x10FFFF, 0x110000};
    std::mt19937 rng(7);
    for (int round = 0; round < 20000; ++round) {
        std::basic_string<C> in;
        for (int k = static_cast<int>(rng() % 7); k > 0; --k) in.push_back(static_cast<C>(pool[rng() % std::size(pool)]));
        for (const Policy policy : {Policy::Strict, Policy::Replace}) {
            std::string utf8;
            std::u32string want = U"keep", got = U"keep";
            const Result a = wide_to_utf8<C>(in, utf8, policy);
            if (a.ok) CHECK(utf8_to_wide<char32_t>(utf8, want, policy).ok);
            const Result b = wide_to_utf32<C>(in, got, policy);
            CHECK(a.ok == b.ok && a.error_pos == b.error_pos && a.replaced == b.replaced);
            CHECK(got == want);
        }
    }
}

void test_wide_to_utf32() {
    test_wide_to_utf32_units<char16_t>();
    test_wide_to_utf32_units<char32_t>();
    test_wide_to_utf32_units<wchar_t>();
}

}  // namespace

int main(int argc, char** argv) {
    try {
        test_handwritten();
        test_index();
        test_wide_to_utf32();
        if (argc > 1) test_vectors(argv[1]);
        else std::cerr << "note: no vector directory given, oracle tests skipped\n";
    } catch (const std::exception& e) {
        std::cerr << "test setup error: " << e.what() << "\n";
        ++unikit_test::failures();
    }
    return TEST_SUMMARY("unicode_test");
}
