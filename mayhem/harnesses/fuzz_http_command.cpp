// libFuzzer harness for WebUI::parse_http_command, the parser for the value of the
// `$HTTP/Command=<url>{json options}` command (URL / JSON-options split, ${...} token skipping).
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "WebUI/HttpCommandParser.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string url, json;
    std::string_view value(reinterpret_cast<const char*>(data), size);
    if (WebUI::parse_http_command(value, url, json)) {
        // The split never invents bytes: both pieces fit in the input.
        if (url.size() + json.size() > size) {
            __builtin_trap();
        }
    }
    return 0;
}
