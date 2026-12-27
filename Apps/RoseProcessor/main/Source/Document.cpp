// SPDX-License-Identifier: Apache-2.0
#include "Document.h"

#include <cctype>
#include <cstddef>

namespace wordprocessor {

namespace {

bool startsWith(const std::string& value, const char* prefix) {
    const std::size_t length = std::string(prefix).size();
    return value.size() >= length && value.compare(0, length, prefix) == 0;
}

bool isNumberedPrefix(const std::string& value, std::size_t* end) {
    std::size_t i = 0;
    while (i < value.size() && std::isdigit(static_cast<unsigned char>(value[i])) != 0) {
        i++;
    }
    if (i > 0 && i + 1 < value.size() && value[i] == '.' && value[i + 1] == ' ') {
        *end = i + 2;
        return true;
    }
    return false;
}

void replaceAll(std::string& text, const char* marker, const char* replacement) {
    const std::string needle(marker);
    const std::string value(replacement);
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        text.replace(pos, needle.size(), value);
        pos += value.size();
    }
}

/**
 * Strips inline Markdown markers. The editor applies formatting to a whole block, so a marker
 * anywhere in the line sets the flag for that block; no raw marker is ever shown to the user.
 */
Block parseInline(std::string text) {
    Block block;

    // First link wins: keep its label in the text and remember the destination.
    const std::size_t linkStart = text.find('[');
    const std::size_t labelEnd = linkStart == std::string::npos ? std::string::npos : text.find("](", linkStart);
    if (labelEnd != std::string::npos) {
        const std::size_t urlEnd = text.find(')', labelEnd + 2);
        if (urlEnd != std::string::npos) {
            block.link = true;
            block.url = text.substr(labelEnd + 2, urlEnd - labelEnd - 2);
            text = text.substr(0, linkStart) + text.substr(linkStart + 1, labelEnd - linkStart - 1) + text.substr(urlEnd + 1);
        }
    }

    if (text.find("**") != std::string::npos) {
        block.bold = true;
        replaceAll(text, "**", "");
    }
    if (text.find("``") != std::string::npos) {
        block.mono = true;
        replaceAll(text, "``", "");
    }
    if (text.find('*') != std::string::npos) {
        block.italic = true;
        replaceAll(text, "*", "");
    }
    if (text.find('_') != std::string::npos) {
        block.italic = true;
        replaceAll(text, "_", "");
    }

    block.text = text;
    return block;
}

Block parseLine(const std::string& line, bool insideCode) {
    if (insideCode) {
        Block block;
        block.type = BlockType::Code;
        block.text = line;
        return block;
    }

    std::size_t offset = 0;
    BlockType type = BlockType::Paragraph;
    if (startsWith(line, "### ")) {
        type = BlockType::Heading3;
        offset = 4;
    } else if (startsWith(line, "## ")) {
        type = BlockType::Heading2;
        offset = 3;
    } else if (startsWith(line, "# ")) {
        type = BlockType::Heading1;
        offset = 2;
    } else if (startsWith(line, "- ") || startsWith(line, "* ")) {
        type = BlockType::Bullet;
        offset = 2;
    } else if (startsWith(line, "> ")) {
        type = BlockType::Quote;
        offset = 2;
    } else if (isNumberedPrefix(line, &offset)) {
        type = BlockType::Numbered;
    }

    Block block = parseInline(line.substr(offset));
    block.type = type;
    return block;
}

const char* prefixFor(BlockType type) {
    switch (type) {
        case BlockType::Heading1:
            return "# ";
        case BlockType::Heading2:
            return "## ";
        case BlockType::Heading3:
            return "### ";
        case BlockType::Bullet:
            return "- ";
        case BlockType::Numbered:
            return "1. ";
        case BlockType::Quote:
            return "> ";
        case BlockType::Paragraph:
        case BlockType::Code:
        default:
            return "";
    }
}

void writeInline(std::string& out, const Block& block) {
    if (block.link) {
        out += '[';
        out += block.text;
        out += "](";
        out += block.url;
        out += ')';
        return;
    }
    if (block.bold) {
        if (block.italic) {
            out += "***";
            out += block.text;
            out += "***";
        } else {
            out += "**";
            out += block.text;
            out += "**";
        }
        return;
    }
    if (block.mono) {
        out += "``";
        out += block.text;
        out += "``";
        return;
    }
    if (block.italic) {
        out += '*';
        out += block.text;
        out += '*';
        return;
    }
    out += block.text;
}

} // namespace

void Document::reset() {
    blocks.clear();
    blocks.push_back(Block {});
}

bool Document::parse(const std::string& markdown) {
    blocks.clear();
    if (markdown.empty()) {
        blocks.push_back(Block {});
        return true;
    }
    bool insideCode = false;
    std::size_t start = 0;
    while (start < markdown.size()) {
        const std::size_t end = markdown.find('\n', start);
        const std::string line = markdown.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (line == "```") {
            insideCode = !insideCode;
        } else {
            blocks.push_back(parseLine(line, insideCode));
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    if (blocks.empty()) {
        blocks.push_back(Block {});
    }
    return true;
}

std::string Document::toMarkdown() const {
    std::string out;
    bool insideCode = false;
    for (std::size_t i = 0; i < blocks.size(); i++) {
        const Block& block = blocks[i];
        if (block.type == BlockType::Code && !insideCode) {
            out += "```\n";
            insideCode = true;
        } else if (block.type != BlockType::Code && insideCode) {
            out += "```\n";
            insideCode = false;
        }
        out += prefixFor(block.type);
        writeInline(out, block);
        out += '\n';
    }
    if (insideCode) {
        out += "```\n";
    }
    return out;
}

} // namespace wordprocessor
