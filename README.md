# unikit

只依賴標準函式庫的 C++23 純標頭 library：UTF-8 ⇄ UTF-16／UTF-32 的驗證、計數、轉換，以及 code unit ⇄ code point 索引對映。

## 使用

```cmake
include(FetchContent)
FetchContent_Declare(
    unikit
    GIT_REPOSITORY <repo>
    GIT_TAG <full-40-character-commit-sha>
)
FetchContent_MakeAvailable(unikit)
target_link_libraries(app PRIVATE unikit::unikit)
```

使用完整 commit hash 而不是可移動的 tag，以固定相依版本。發佈時應將
`<full-40-character-commit-sha>` 換成實際的完整 SHA。

```cpp
#include "unikit/unicode.hpp"

std::wstring w = unikit::to_wide(utf8);                          // 非法輸入丟 unikit::EncodingError
std::string  s = unikit::to_utf8(w, unikit::Policy::Replace);    // 非法輸入換成 U+FFFD

std::u16string out;
const unikit::Result r = unikit::utf8_to_wide<char16_t>(utf8, out);  // 不丟例外
```

## API（namespace `unikit`）

| 名稱 | 用途 |
|---|---|
| `to_wide`、`to_utf8` | `std::wstring` 的便利包裝；`Strict`（預設）失敗時丟 `EncodingError` |
| `utf8_to_wide<C>`、`wide_to_utf8<C>` | `C` 為 `char16_t`、`char32_t`、`wchar_t`；回傳 `Result{ok, error_pos, replaced}` |
| `wide_to_utf32<C>` | 寬字串直接轉成 `std::u32string`，不經過 UTF-8；行為與上列轉換相同 |
| `validate_utf8`、`is_valid_utf8`、`validate_wide<C>` | 驗證；回傳第一個非法位置或 `npos` |
| `count_code_points<C>`、`count_code_points_utf8` | 計算 code point 數 |
| `strip_utf8_bom` | 去掉開頭的 UTF-8 BOM |
| `CodePointIndex<C>` | code unit ⇄ code point 位置對映，建構後不可變 |

## 行為

- 轉換一律**附加**到輸出字串；`Strict` 失敗時輸出還原為原長度。
- 非法序列依 WHATWG／CPython 的「maximal subpart」規則：每個最長非法前綴換成一個 U+FFFD。個數與 Windows `MultiByteToWideChar` 不同（例如 `ED A0 80`：這裡 3 個，Windows 2 個）。
- 孤立代理字元視為非法；`CodePointIndex` 中計為一個 code point。
- `sizeof(wchar_t) == 2` 視為 UTF-16，`== 4` 視為 UTF-32；其他大小會在編譯期失敗。
- 各函式的時間與空間複雜度寫在標頭註解。

## 測試

需要 Python 3（以 CPython 產生比對向量）。

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```
