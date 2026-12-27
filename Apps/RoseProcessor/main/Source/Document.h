// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <vector>

namespace wordprocessor {

enum class BlockType {
    Paragraph,
    Heading1,
    Heading2,
    Heading3,
    Bullet,
    Numbered,
    Quote,
    Code,
};

/** One visual line of the document. Text never contains Markdown markers. */
struct Block {
    BlockType type = BlockType::Paragraph;
    std::string text;
    bool bold = false;
    bool italic = false;
    bool mono = false;
    bool link = false;
    std::string url;
};

/** Ordered blocks, stored on disk as Markdown. */
class Document {
public:
    std::vector<Block> blocks;

    void reset();
    bool parse(const std::string& markdown);
    std::string toMarkdown() const;
};

} // namespace wordprocessor
