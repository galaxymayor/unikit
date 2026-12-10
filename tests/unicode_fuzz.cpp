#include "unikit/unicode.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view bytes(reinterpret_cast<const char*>(data), size);

    std::u16string utf16;
    std::u32string utf32;
    std::wstring wide;
    (void)unikit::utf8_to_wide<char16_t>(bytes, utf16, unikit::Policy::Strict);
    (void)unikit::utf8_to_wide<char32_t>(bytes, utf32, unikit::Policy::Replace);
    (void)unikit::utf8_to_wide<wchar_t>(bytes, wide, unikit::Policy::Replace);

    std::string utf8;
    std::u16string units16;
    for (std::size_t i = 0; i + 1 < size; i += 2)
        units16.push_back(static_cast<char16_t>(data[i] | (static_cast<char16_t>(data[i + 1]) << 8)));
    (void)unikit::wide_to_utf8<char16_t>(units16, utf8, unikit::Policy::Replace);
    (void)unikit::wide_to_utf32<char16_t>(units16, utf32, unikit::Policy::Replace);

    std::u32string units32;
    for (std::size_t i = 0; i + 3 < size; i += 4) {
        std::uint32_t unit = data[i];
        unit |= static_cast<std::uint32_t>(data[i + 1]) << 8;
        unit |= static_cast<std::uint32_t>(data[i + 2]) << 16;
        unit |= static_cast<std::uint32_t>(data[i + 3]) << 24;
        units32.push_back(static_cast<char32_t>(unit));
    }
    (void)unikit::wide_to_utf8<char32_t>(units32, utf8, unikit::Policy::Replace);
    (void)unikit::wide_to_utf32<char32_t>(units32, utf32, unikit::Policy::Replace);

    std::wstring units_wide;
    for (std::size_t i = 0; i + sizeof(wchar_t) <= size; i += sizeof(wchar_t)) {
        std::uint32_t unit = 0;
        for (std::size_t j = 0; j < sizeof(wchar_t); ++j)
            unit |= static_cast<std::uint32_t>(data[i + j]) << (8 * j);
        units_wide.push_back(static_cast<wchar_t>(unit));
    }
    (void)unikit::wide_to_utf8<wchar_t>(units_wide, utf8, unikit::Policy::Replace);
    (void)unikit::wide_to_utf32<wchar_t>(units_wide, utf32, unikit::Policy::Replace);
    (void)unikit::validate_wide<wchar_t>(units_wide);
    (void)unikit::count_code_points<wchar_t>(units_wide);

    (void)unikit::validate_utf8(bytes);
    (void)unikit::count_code_points_utf8(bytes);
    (void)unikit::CodePointIndex<char16_t>(units16);
    (void)unikit::CodePointIndex<char32_t>(units32);
    return 0;
}
