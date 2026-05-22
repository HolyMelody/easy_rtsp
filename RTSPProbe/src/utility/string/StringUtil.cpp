#include "utility/string/StringUtil.h"

#include <algorithm>
#include <cctype>

namespace nccs {

std::string StringUtil::ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

}  // namespace nccs

