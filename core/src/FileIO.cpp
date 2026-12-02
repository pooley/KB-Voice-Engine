#include "FileIO.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace kbve::fileio {

namespace fs = std::filesystem;

namespace {
void fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}
}  // namespace

bool readText(const fs::path& file, std::uintmax_t maxBytes, std::string& text) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size > maxBytes) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad();
}

bool writeAtomically(const fs::path& file, const std::string& text, std::string* error) {
    fs::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            fail(error, "impossible de créer " + utf8Of(temporary));
            return false;
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code ignored;
            fs::remove(temporary, ignored);
            fail(error, "écriture impossible : " + utf8Of(temporary));
            return false;
        }
    }
    std::error_code ec;
    fs::rename(temporary, file, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        fail(error, ec.message());
        return false;
    }
    return true;
}

}  // namespace kbve::fileio
