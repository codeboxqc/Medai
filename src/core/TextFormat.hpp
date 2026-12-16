#pragma once

#include "ui/SystemFont.hpp"
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace medai {

enum class RichBlockKind {
    Paragraph = 0,
    Heading,
    Bullet,
    CodeBlock
};

struct RichBlock {
    RichBlockKind kind = RichBlockKind::Paragraph;
    FontRole font = FontRole::Body;
    std::string codeLang;
    size_t startByte = 0; // byte range in formatted displayText
    size_t endByte = 0;
};

namespace detail {

inline const char* superscriptUtf8(char c) {
    switch (c) {
        case '0': return "\xE2\x81\xB0";
        case '1': return "\xC2\xB9";
        case '2': return "\xC2\xB2";
        case '3': return "\xC2\xB3";
        case '4': return "\xE2\x81\xB4";
        case '5': return "\xE2\x81\xB5";
        case '6': return "\xE2\x81\xB6";
        case '7': return "\xE2\x81\xB7";
        case '8': return "\xE2\x81\xB8";
        case '9': return "\xE2\x81\xB9";
        case '+': return "\xE2\x81\xBA";
        case '-': return "\xE2\x81\xBB";
        case 'n': return "\xE2\x81\xBF";
        default:  return nullptr;
    }
}

inline const char* subscriptUtf8(char c) {
    switch (c) {
        case '0': return "\xE2\x82\x80";
        case '1': return "\xE2\x82\x81";
        case '2': return "\xE2\x82\x82";
        case '3': return "\xE2\x82\x83";
        case '4': return "\xE2\x82\x84";
        case '5': return "\xE2\x82\x85";
        case '6': return "\xE2\x82\x86";
        case '7': return "\xE2\x82\x87";
        case '8': return "\xE2\x82\x88";
        case '9': return "\xE2\x82\x89";
        case '+': return "\xE2\x82\x8A";
        case '-': return "\xE2\x82\x8B";
        default:  return nullptr;
    }
}

inline std::string transformProseSegment(std::string_view src) {
    static const std::pair<std::string_view, std::string_view> kLatexSymbols[] = {
        {"\\rightleftharpoons", "\xE2\x87\x8C"},
        {"\\leftrightarrow",    "\xE2\x86\x94"},
        {"\\rightarrow",        "\xE2\x86\x92"},
        {"\\Rightarrow",        "\xE2\x87\x92"},
        {"\\leftarrow",         "\xE2\x86\x90"},
        {"\\Leftarrow",         "\xE2\x87\x90"},
        {"\\varepsilon",        "\xCE\xB5"},
        {"\\approx",            "\xE2\x89\x88"},
        {"\\partial",           "\xE2\x88\x82"},
        {"\\infty",             "\xE2\x88\x9E"},
        {"\\Delta",             "\xCE\x94"},
        {"\\delta",             "\xCE\xB4"},
        {"\\nabla",             "\xE2\x88\x87"},
        {"\\alpha",             "\xCE\xB1"},
        {"\\beta",              "\xCE\xB2"},
        {"\\gamma",             "\xCE\xB3"},
        {"\\Gamma",             "\xCE\x93"},
        {"\\theta",             "\xCE\xB8"},
        {"\\Theta",             "\xCE\x98"},
        {"\\lambda",            "\xCE\xBB"},
        {"\\Lambda",            "\xCE\x9B"},
        {"\\sigma",             "\xCF\x83"},
        {"\\Sigma",             "\xCE\xA3"},
        {"\\omega",             "\xCF\x89"},
        {"\\Omega",             "\xCE\xA9"},
        {"\\epsilon",           "\xCE\xB5"},
        {"\\times",             "\xC3\x97"},
        {"\\cdot",              "\xC2\xB7"},
        {"\\sqrt",              "\xE2\x88\x9A"},
        {"\\circ",              "\xC2\xB0"},
        {"\\neq",               "\xE2\x89\xA0"},
        {"\\leq",               "\xE2\x89\xA4"},
        {"\\geq",               "\xE2\x89\xA5"},
        {"\\sum",               "\xE2\x88\x91"},
        {"\\int",               "\xE2\x88\xAB"},
        {"\\phi",               "\xCF\x86"},
        {"\\Phi",               "\xCE\xA6"},
        {"\\psi",               "\xCF\x88"},
        {"\\Psi",               "\xCE\xA8"},
        {"\\tau",               "\xCF\x84"},
        {"\\rho",               "\xCF\x81"},
        {"\\pi",                "\xCF\x80"},
        {"\\Pi",                "\xCE\xA0"},
        {"\\mu",                "\xCE\xBC"},
        {"\\pm",                "\xC2\xB1"},
        {"\\to",                "\xE2\x86\x92"},
        {"\\ne",                "\xE2\x89\xA0"},
        {"\\le",                "\xE2\x89\xA4"},
        {"\\ge",                "\xE2\x89\xA5"},
    };

    std::string out;
    out.reserve(src.size());
    size_t i = 0;
    const size_t n = src.size();

    while (i < n) {
        // Strip inline LaTeX math brackets \( \) \[ \] and $$
        if (src[i] == '\\' && i + 1 < n && (src[i + 1] == '(' || src[i + 1] == ')' || src[i + 1] == '[' || src[i + 1] == ']')) {
            i += 2;
            continue;
        }
        if (src[i] == '$' && i + 1 < n && src[i + 1] == '$') {
            i += 2;
            continue;
        }
        // Strip inline $...$ delimiter when used around math (not currency like "$100")
        if (src[i] == '$') {
            bool looksCurrency = (i + 1 < n && std::isdigit(static_cast<unsigned char>(src[i + 1])) &&
                                  (i == 0 || std::isspace(static_cast<unsigned char>(src[i - 1])) || src[i - 1] == '('));
            if (!looksCurrency) {
                ++i;
                continue;
            }
        }

        // Unwrap \text{...}, \mathrm{...}, \mathbf{...}
        if (src[i] == '\\') {
            bool unwrapped = false;
            for (std::string_view macro : {"\\text{", "\\mathrm{", "\\mathbf{", "\\mathit{"}) {
                if (src.substr(i).rfind(macro, 0) == 0) {
                    size_t close = src.find('}', i + macro.size());
                    if (close != std::string_view::npos && close - (i + macro.size()) < 64) {
                        out += transformProseSegment(src.substr(i + macro.size(), close - (i + macro.size())));
                        i = close + 1;
                        unwrapped = true;
                        break;
                    }
                }
            }
            if (unwrapped) continue;

            // \frac{a}{b} -> (a)/(b)
            if (src.substr(i).rfind("\\frac{", 0) == 0) {
                size_t c1 = src.find('}', i + 6);
                if (c1 != std::string_view::npos && c1 + 1 < n && src[c1 + 1] == '{') {
                    size_t c2 = src.find('}', c1 + 2);
                    if (c2 != std::string_view::npos && (c2 - i) < 96) {
                        std::string num = transformProseSegment(src.substr(i + 6, c1 - (i + 6)));
                        std::string den = transformProseSegment(src.substr(c1 + 2, c2 - (c1 + 2)));
                        out += "(" + num + ")/(" + den + ")";
                        i = c2 + 1;
                        continue;
                    }
                }
            }

            // Replace LaTeX symbol macros
            bool matchedSym = false;
            for (const auto& [cmd, repl] : kLatexSymbols) {
                if (src.substr(i).rfind(cmd, 0) == 0) {
                    size_t after = i + cmd.size();
                    if (after >= n || !std::isalpha(static_cast<unsigned char>(src[after]))) {
                        out.append(repl);
                        i = after;
                        if (i < n && src[i] == ' ' && after + 1 < n && !std::isalnum(static_cast<unsigned char>(src[i + 1]))) {
                            // keep natural spacing
                        }
                        matchedSym = true;
                        break;
                    }
                }
            }
            if (matchedSym) continue;
        }

        // Strip markdown **bold** double-asterisks cleanly in prose
        if (src[i] == '*' && i + 1 < n && src[i + 1] == '*') {
            i += 2;
            continue;
        }

        // Superscripts: ^{23} or ^2
        if (src[i] == '^' && i + 1 < n) {
            if (src[i + 1] == '{') {
                size_t close = src.find('}', i + 2);
                if (close != std::string_view::npos && close > i + 2 && close - (i + 2) <= 6) {
                    bool allOk = true;
                    std::string sup;
                    for (size_t k = i + 2; k < close; ++k) {
                        const char* u = superscriptUtf8(src[k]);
                        if (!u) { allOk = false; break; }
                        sup += u;
                    }
                    if (allOk) {
                        out += sup;
                        i = close + 1;
                        continue;
                    }
                }
            } else if (const char* u = superscriptUtf8(src[i + 1])) {
                out += u;
                i += 2;
                continue;
            }
        }

        // Subscripts: _{2} or H_2O / x_1
        if (src[i] == '_' && i > 0 && i + 1 < n &&
            (std::isalnum(static_cast<unsigned char>(src[i - 1])) || src[i - 1] == ')' || src[i - 1] == '}')) {
            if (src[i + 1] == '{') {
                size_t close = src.find('}', i + 2);
                if (close != std::string_view::npos && close > i + 2 && close - (i + 2) <= 6) {
                    bool allOk = true;
                    std::string sub;
                    for (size_t k = i + 2; k < close; ++k) {
                        const char* u = subscriptUtf8(src[k]);
                        if (!u) { allOk = false; break; }
                        sub += u;
                    }
                    if (allOk) {
                        out += sub;
                        i = close + 1;
                        continue;
                    }
                }
            } else if (std::isdigit(static_cast<unsigned char>(src[i + 1]))) {
                // Convert consecutive digits e.g. C_12H_22O_11 -> C₁₂H₂₂O₁₁
                size_t k = i + 1;
                while (k < n && std::isdigit(static_cast<unsigned char>(src[k]))) ++k;
                // Avoid snake_case_2_var identifiers
                bool looksIdentifier = (k < n && src[k] == '_');
                if (!looksIdentifier && (k - (i + 1)) <= 4) {
                    for (size_t d = i + 1; d < k; ++d) {
                        if (const char* u = subscriptUtf8(src[d])) out += u;
                    }
                    i = k;
                    continue;
                }
            }
        }

        out.push_back(src[i]);
        ++i;
    }
    return out;
}

} // namespace detail

// Converts raw markdown + LaTeX math/chemistry text into clean display text
// while preserving fenced ```code``` blocks verbatim.
inline std::string formatDisplayMarkdown(std::string_view rawSanitized) {
    std::string out;
    out.reserve(rawSanitized.size());

    size_t pos = 0;
    const size_t n = rawSanitized.size();
    while (pos < n) {
        size_t fence = rawSanitized.find("```", pos);
        if (fence == std::string_view::npos) {
            out += detail::transformProseSegment(rawSanitized.substr(pos));
            break;
        }
        if (fence > pos) {
            out += detail::transformProseSegment(rawSanitized.substr(pos, fence - pos));
        }
        size_t closeFence = rawSanitized.find("```", fence + 3);
        if (closeFence == std::string_view::npos) {
            // Unclosed streaming code block: keep verbatim from fence to end
            out.append(rawSanitized.substr(fence));
            break;
        }
        out.append(rawSanitized.substr(fence, (closeFence + 3) - fence));
        pos = closeFence + 3;
    }
    return out;
}

// Builds structured RichBlocks referencing byte ranges inside `outCleanText`.
// `outCleanText` strips fence markers (```lang) and heading `#` prefixes so
// byte offsets for selection & rendering align 1-to-1.
inline std::vector<RichBlock> buildRichBlocks(std::string_view formattedSrc, std::string& outCleanText) {
    outCleanText.clear();
    outCleanText.reserve(formattedSrc.size());
    std::vector<RichBlock> blocks;

    auto appendBlock = [&](RichBlockKind kind, FontRole role, std::string_view content, std::string lang = {}) {
        if (!outCleanText.empty()) {
            outCleanText.append("\n\n");
        }
        size_t s = outCleanText.size();
        outCleanText.append(content);
        size_t e = outCleanText.size();
        blocks.push_back(RichBlock{kind, role, std::move(lang), s, e});
    };

    size_t pos = 0;
    const size_t n = formattedSrc.size();

    auto parseProseLines = [&](std::string_view chunk) {
        size_t lp = 0;
        std::string paraAccum;
        auto flushPara = [&]() {
            if (!paraAccum.empty()) {
                appendBlock(RichBlockKind::Paragraph, FontRole::Body, paraAccum);
                paraAccum.clear();
            }
        };

        while (lp <= chunk.size()) {
            size_t nl = chunk.find('\n', lp);
            std::string_view line = (nl == std::string_view::npos)
                ? chunk.substr(lp)
                : chunk.substr(lp, nl - lp);

            // Trim leading spaces check
            size_t firstNonSpace = line.find_first_not_of(' ');
            std::string_view trimmed = (firstNonSpace == std::string_view::npos)
                ? std::string_view{}
                : line.substr(firstNonSpace);

            if (trimmed.empty()) {
                flushPara();
            } else if (trimmed.rfind("### ", 0) == 0) {
                flushPara();
                appendBlock(RichBlockKind::Heading, FontRole::BodyBold, trimmed.substr(4));
            } else if (trimmed.rfind("## ", 0) == 0) {
                flushPara();
                appendBlock(RichBlockKind::Heading, FontRole::Heading, trimmed.substr(3));
            } else if (trimmed.rfind("# ", 0) == 0) {
                flushPara();
                appendBlock(RichBlockKind::Heading, FontRole::Heading, trimmed.substr(2));
            } else if (trimmed.rfind("- ", 0) == 0 || trimmed.rfind("* ", 0) == 0) {
                flushPara();
                std::string bullet = "\xE2\x80\xA2 ";
                bullet.append(trimmed.substr(2));
                appendBlock(RichBlockKind::Bullet, FontRole::Body, bullet);
            } else {
                // Check numbered list item e.g. "1. "
                size_t d = 0;
                while (d < trimmed.size() && d < 3 && std::isdigit(static_cast<unsigned char>(trimmed[d]))) ++d;
                if (d > 0 && d + 1 < trimmed.size() && trimmed[d] == '.' && trimmed[d + 1] == ' ') {
                    flushPara();
                    appendBlock(RichBlockKind::Bullet, FontRole::Body, trimmed);
                } else {
                    if (!paraAccum.empty()) paraAccum.push_back('\n');
                    paraAccum.append(line);
                }
            }

            if (nl == std::string_view::npos) break;
            lp = nl + 1;
        }
        flushPara();
    };

    while (pos < n) {
        size_t fence = formattedSrc.find("```", pos);
        if (fence == std::string_view::npos) {
            parseProseLines(formattedSrc.substr(pos));
            break;
        }
        if (fence > pos) {
            parseProseLines(formattedSrc.substr(pos, fence - pos));
        }

        size_t langEnd = formattedSrc.find('\n', fence + 3);
        std::string lang;
        size_t codeStart = fence + 3;
        if (langEnd != std::string_view::npos) {
            std::string_view rawLang = formattedSrc.substr(fence + 3, langEnd - (fence + 3));
            size_t ls = rawLang.find_first_not_of(" \t");
            size_t le = rawLang.find_last_not_of(" \t");
            if (ls != std::string_view::npos && (le - ls) < 24) {
                lang.assign(rawLang.substr(ls, le - ls + 1));
            }
            codeStart = langEnd + 1;
        }

        size_t closeFence = formattedSrc.find("```", codeStart);
        std::string_view codeBody;
        if (closeFence == std::string_view::npos) {
            codeBody = formattedSrc.substr(codeStart);
            pos = n;
        } else {
            size_t bodyLen = closeFence - codeStart;
            if (bodyLen > 0 && formattedSrc[codeStart + bodyLen - 1] == '\n') {
                --bodyLen;
            }
            codeBody = formattedSrc.substr(codeStart, bodyLen);
            pos = closeFence + 3;
        }
        appendBlock(RichBlockKind::CodeBlock, FontRole::Mono, codeBody, std::move(lang));
    }

    if (blocks.empty() && !formattedSrc.empty()) {
        outCleanText.assign(formattedSrc);
        blocks.push_back(RichBlock{RichBlockKind::Paragraph, FontRole::Body, {}, 0, outCleanText.size()});
    }
    return blocks;
}

inline bool icontains(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            unsigned char b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

} // namespace medai
