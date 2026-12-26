#include "kiln/core/xml.h"

#include <cctype>
#include <cstdlib>
#include <optional>
#include <utility>

#include "kiln/core/text.h"

namespace kiln {
namespace {

// Stops at the first mistake, which is then in problem.
class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    std::optional<XmlElement> document() {
        skip_between();
        XmlElement root;
        if (!element(root, 0)) return std::nullopt;
        skip_between();
        if (at_ < text_.size()) {
            fail("there is something after the outermost element");
            return std::nullopt;
        }
        return root;
    }

    std::string problem;
    int line() const { return line_at(text_, at_); }

private:
    static constexpr int kMaxDepth = 200;

    bool fail(std::string what) {
        if (problem.empty()) problem = std::move(what);
        return false;
    }
    bool sees(std::string_view word) const { return text_.substr(at_, word.size()) == word; }
    bool take(std::string_view word) {
        if (!sees(word)) return false;
        at_ += word.size();
        return true;
    }
    void skip_space() {
        while (at_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[at_]))) ++at_;
    }
    void skip_past(std::string_view end) {
        const size_t found = text_.find(end, at_);
        at_ = found == std::string_view::npos ? text_.size() : found + end.size();
    }
    // Skips text, comments, and everything else that is no element.
    void skip_between() {
        while (at_ < text_.size()) {
            if (take("<!--")) {
                skip_past("-->");
            } else if (take("<![CDATA[")) {
                skip_past("]]>");
            } else if (take("<?")) {
                skip_past("?>");
            } else if (take("<!")) {
                skip_past(">");
            } else if (text_[at_] == '<') {
                return;
            } else {
                ++at_;
            }
        }
    }
    std::string name() {
        const size_t start = at_;
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.' &&
                c != ':' && static_cast<unsigned char>(c) < 128) {
                break;
            }
            ++at_;
        }
        return std::string(text_.substr(start, at_ - start));
    }
    static std::string decode(std::string_view raw) {
        static const std::pair<std::string_view, char> kNames[] = {
            {"&lt;", '<'}, {"&gt;", '>'}, {"&amp;", '&'}, {"&quot;", '"'}, {"&apos;", '\''}};
        std::string result;
        for (size_t i = 0; i < raw.size();) {
            const std::string_view rest = raw.substr(i);
            const size_t end = rest.find(';');
            bool found = false;
            for (const auto& [code, character] : kNames) {
                if (!rest.starts_with(code)) continue;
                result += character;
                i += code.size();
                found = true;
                break;
            }
            if (found) continue;
            if (rest.starts_with("&#") && end != std::string_view::npos && end > 2) {
                const bool hex = rest[2] == 'x';
                const std::string digits(rest.substr(hex ? 3 : 2, end - (hex ? 3 : 2)));
                const unsigned long code = std::strtoul(digits.c_str(), nullptr, hex ? 16 : 10);
                if (code > 0 && code < 0x110000) append_utf8(result, static_cast<char32_t>(code));
                i += end + 1;
                continue;
            }
            result += raw[i++];
        }
        return result;
    }

    bool element(XmlElement& result, int depth) {
        if (!sees("<")) return fail("there is no element");
        if (depth > kMaxDepth) return fail("elements are nested too deeply");
        result.line = line();
        ++at_;
        result.name = name();
        if (result.name.empty()) return fail("an element has no name");
        while (true) {
            skip_space();
            if (take("/>")) return true;
            if (take(">")) break;
            const std::string key = name();
            if (key.empty()) return fail("<" + result.name + "> does not end");
            skip_space();
            if (!take("=")) return fail("the attribute " + key + " has no value");
            skip_space();
            const char quote = at_ < text_.size() ? text_[at_] : '\0';
            if (quote != '"' && quote != '\'') return fail("the value of " + key + " needs quotes");
            const size_t end = text_.find(quote, at_ + 1);
            if (end == std::string_view::npos) return fail("the value of " + key + " does not end");
            result.attributes[key] = decode(text_.substr(at_ + 1, end - at_ - 1));
            at_ = end + 1;
        }
        while (true) {
            skip_between();
            if (at_ >= text_.size()) return fail("<" + result.name + "> is never closed");
            if (take("</")) {
                const std::string closed = name();
                if (closed != result.name) {
                    return fail("</" + closed + "> closes <" + result.name + ">");
                }
                skip_space();
                return take(">") || fail("</" + closed + "> does not end");
            }
            if (!element(result.children.emplace_back(), depth + 1)) return false;
        }
    }

    std::string_view text_;
    size_t at_ = 0;
};

}  // namespace

const XmlElement* XmlElement::child(std::string_view child_name) const {
    for (const XmlElement& element : children) {
        if (element.name == child_name) return &element;
    }
    return nullptr;
}

std::string XmlElement::attribute(const std::string& attribute_name,
                                  const std::string& fallback) const {
    const auto found = attributes.find(attribute_name);
    return found == attributes.end() ? fallback : found->second;
}

Result<XmlElement> parse_xml(std::string_view text, const std::string& file) {
    Parser parser(text);
    std::optional<XmlElement> root = parser.document();
    if (root) return std::move(*root);
    return Error{parser.problem, "this must be an XML file", file, parser.line()};
}

}  // namespace kiln
