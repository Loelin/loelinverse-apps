#include "PlannerCaldavParsing.h"

#include "ColorMath.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

struct XmlNode {
    std::string name;
    std::string text;
    std::vector<XmlNode> children;
};

std::string lower(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

std::string trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

/** Removes a namespace prefix: "D:href" -> "href". */
std::string localName(const std::string& name) {
    const size_t colon = name.find(':');
    return colon == std::string::npos ? name : name.substr(colon + 1);
}

std::string decodeEntities(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    size_t position = 0;
    while (position < text.size()) {
        const size_t amp = text.find('&', position);
        if (amp == std::string::npos) {
            out.append(text, position, std::string::npos);
            break;
        }
        out.append(text, position, amp - position);
        const size_t semicolon = text.find(';', amp);
        if (semicolon == std::string::npos) {
            out.append(text, amp, std::string::npos);
            break;
        }
        const std::string entity = text.substr(amp + 1, semicolon - amp - 1);
        if (entity == "amp") out += '&';
        else if (entity == "lt") out += '<';
        else if (entity == "gt") out += '>';
        else if (entity == "quot") out += '"';
        else if (entity == "apos") out += '\'';
        else if (entity.size() > 1 && entity[0] == '#') {
            const unsigned long code = (entity[1] == 'x' || entity[1] == 'X')
                ? std::strtoul(entity.c_str() + 2, nullptr, 16)
                : std::strtoul(entity.c_str() + 1, nullptr, 10);
            if (code > 0 && code <= 0x10FFFF) {
                if (code < 0x80) out += static_cast<char>(code);
                else if (code < 0x800) {
                    out += static_cast<char>(0xC0 | (code >> 6));
                    out += static_cast<char>(0x80 | (code & 0x3F));
                } else if (code < 0x10000) {
                    out += static_cast<char>(0xE0 | (code >> 12));
                    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (code & 0x3F));
                } else {
                    out += static_cast<char>(0xF0 | (code >> 18));
                    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
                    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (code & 0x3F));
                }
            } else {
                out.append(text, amp, semicolon - amp + 1);
            }
        } else {
            out.append(text, amp, semicolon - amp + 1);
        }
        position = semicolon + 1;
    }
    return out;
}

void skipSpace(const std::string& xml, size_t& position) {
    while (position < xml.size() && std::isspace(static_cast<unsigned char>(xml[position]))) ++position;
}

void skipUntil(const std::string& xml, size_t& position, const char* marker) {
    const size_t end = xml.find(marker, position);
    position = end == std::string::npos ? xml.size() : end + std::strlen(marker);
}

/** Reads a start/end tag name starting after '<'; position lands after '>'. */
bool readTag(const std::string& xml, size_t& position, std::string& name, bool& closing, bool& empty) {
    if (position >= xml.size() || xml[position] != '<') return false;
    position++;
    closing = position < xml.size() && xml[position] == '/';
    if (closing) position++;
    const size_t start = position;
    while (position < xml.size() && !std::isspace(static_cast<unsigned char>(xml[position])) &&
           xml[position] != '>' && xml[position] != '/') {
        ++position;
    }
    name = localName(xml.substr(start, position - start));
    while (position < xml.size() && xml[position] != '>') {
        if (xml[position] == '"' || xml[position] == '\'') {
            const char quote = xml[position++];
            while (position < xml.size() && xml[position] != quote) ++position;
        }
        if (position < xml.size()) ++position;
    }
    empty = position > 0 && xml[position - 1] == '/';
    if (position < xml.size() && xml[position] == '>') ++position;
    return !name.empty();
}

bool parseElement(const std::string& xml, size_t& position, XmlNode& node) {
    skipSpace(xml, position);
    if (position >= xml.size() || xml[position] != '<') return false;
    bool closing = false;
    bool empty = false;
    if (!readTag(xml, position, node.name, closing, empty) || closing) return false;
    if (empty) return true;

    while (position < xml.size()) {
        if (xml[position] == '<') {
            if (xml.compare(position, 4, "<!--") == 0) {
                skipUntil(xml, position, "-->");
                continue;
            }
            if (xml.compare(position, 9, "<![CDATA[") == 0) {
                const size_t end = xml.find("]]>", position + 9);
                if (end == std::string::npos) {
                    node.text.append(xml, position + 9, std::string::npos);
                    position = xml.size();
                } else {
                    node.text.append(xml, position + 9, end - position - 9);
                    position = end + 3;
                }
                continue;
            }
            if (xml.compare(position, 2, "<?") == 0) {
                skipUntil(xml, position, "?>");
                continue;
            }
            if (xml.compare(position, 9, "<!DOCTYPE") == 0) {
                skipUntil(xml, position, ">");
                continue;
            }
            if (xml.compare(position, 2, "</") == 0) {
                std::string name;
                bool closeFlag = false;
                bool emptyFlag = false;
                readTag(xml, position, name, closeFlag, emptyFlag);
                return true;
            }
            XmlNode child;
            if (!parseElement(xml, position, child)) return true;
            node.children.push_back(std::move(child));
        } else {
            const size_t next = xml.find('<', position);
            const size_t end = next == std::string::npos ? xml.size() : next;
            node.text += decodeEntities(xml.substr(position, end - position));
            position = end;
        }
    }
    return true;
}

bool parseDocument(const std::string& xml, XmlNode& root) {
    size_t position = 0;
    while (position < xml.size()) {
        skipSpace(xml, position);
        if (position >= xml.size()) break;
        if (xml.compare(position, 5, "<?xml") == 0 || xml.compare(position, 2, "<?") == 0) {
            skipUntil(xml, position, "?>");
            continue;
        }
        if (xml.compare(position, 4, "<!--") == 0) {
            skipUntil(xml, position, "-->");
            continue;
        }
        if (xml[position] == '<') return parseElement(xml, position, root);
        break;
    }
    return false;
}

const XmlNode* child(const XmlNode& node, const char* name) {
    for (const XmlNode& candidate : node.children) {
        if (candidate.name == name) return &candidate;
    }
    return nullptr;
}

std::string childText(const XmlNode& node, const char* name) {
    const XmlNode* found = child(node, name);
    return found == nullptr ? std::string() : trim(found->text);
}

void visit(const XmlNode& node, const char* name, std::vector<const XmlNode*>& out) {
    for (const XmlNode& candidate : node.children) {
        if (candidate.name == name) out.push_back(&candidate);
        visit(candidate, name, out);
    }
}

std::vector<const XmlNode*> descendants(const XmlNode& node, const char* name) {
    std::vector<const XmlNode*> out;
    visit(node, name, out);
    return out;
}

/** Properties inside all successful propstat blocks of a response. */
std::vector<const XmlNode*> propertyBlocks(const XmlNode& response) {
    std::vector<const XmlNode*> blocks;
    for (const XmlNode& propstat : response.children) {
        if (propstat.name != "propstat") continue;
        const std::string status = lower(childText(propstat, "status"));
        if (status.find(" 404 ") != std::string::npos || status.find(" 403 ") != std::string::npos) continue;
        for (const XmlNode& prop : propstat.children) {
            if (prop.name == "prop") blocks.push_back(&prop);
        }
    }
    return blocks;
}

std::string hexToLower(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (std::isxdigit(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

} // namespace

std::vector<CaldavReportResource> parseCaldavReport(const std::string& xml) {
    std::vector<CaldavReportResource> result;
    XmlNode document;
    if (!parseDocument(xml, document)) return result;
    std::vector<const XmlNode*> responses = descendants(document, "response");
    for (const XmlNode* response : responses) {
        CaldavReportResource resource;
        resource.href = childText(*response, "href");
        for (const XmlNode* prop : propertyBlocks(*response)) {
            if (resource.etag.empty()) resource.etag = childText(*prop, "getetag");
            if (resource.calendarData.empty()) resource.calendarData = childText(*prop, "calendar-data");
        }
        if (resource.calendarData.empty()) continue;
        result.push_back(std::move(resource));
    }
    return result;
}

CaldavPropfindResult parseCaldavPropfind(const std::string& xml) {
    CaldavPropfindResult result;
    XmlNode document;
    if (!parseDocument(xml, document)) return result;
    std::vector<const XmlNode*> responses = descendants(document, "response");
    for (const XmlNode* response : responses) {
        const std::string href = childText(*response, "href");
        bool isCalendar = false;
        std::string displayName;
        std::string colorHex;
        bool hasRead = false;
        bool hasWrite = false;
        bool sawPrivileges = false;

        for (const XmlNode* prop : propertyBlocks(*response)) {
            if (result.currentUserPrincipalHref.empty()) {
                if (const XmlNode* principal = child(*prop, "current-user-principal")) {
                    result.currentUserPrincipalHref = childText(*principal, "href");
                }
            }
            if (result.calendarHomeSetHref.empty()) {
                if (const XmlNode* home = child(*prop, "calendar-home-set")) {
                    result.calendarHomeSetHref = childText(*home, "href");
                }
            }
            if (const XmlNode* resourceType = child(*prop, "resourcetype")) {
                for (const XmlNode& type : resourceType->children) {
                    if (type.name == "calendar") isCalendar = true;
                }
            }
            if (displayName.empty()) displayName = childText(*prop, "displayname");
            if (colorHex.empty()) colorHex = childText(*prop, "calendar-color");
            if (const XmlNode* privileges = child(*prop, "current-user-privilege-set")) {
                for (const XmlNode& entry : privileges->children) {
                    if (entry.name != "privilege") continue;
                    for (const XmlNode& right : entry.children) {
                        sawPrivileges = true;
                        if (right.name == "read") hasRead = true;
                        if (right.name == "write" || right.name == "write-content" || right.name == "bind" ||
                            right.name == "unbind") {
                            hasWrite = true;
                        }
                    }
                }
            }
        }
        if (isCalendar) {
            CaldavDiscoveredCollection collection;
            collection.href = href;
            collection.displayName = displayName;
            collection.colorHex = colorHex;
            collection.readOnly = sawPrivileges && hasRead && !hasWrite;
            result.collections.push_back(std::move(collection));
        }
    }
    return result;
}

std::string resolveCaldavUrl(const std::string& baseUrl, const std::string& rawHref) {
    const std::string href = trim(rawHref);
    if (href.empty()) return {};
    if (lower(href).rfind("http://", 0) == 0 || lower(href).rfind("https://", 0) == 0) return href;
    const size_t schemeEnd = baseUrl.find("://");
    if (schemeEnd == std::string::npos) return href;
    const size_t pathStart = baseUrl.find('/', schemeEnd + 3);
    const std::string origin = pathStart == std::string::npos ? baseUrl : baseUrl.substr(0, pathStart);
    if (href[0] == '/') return origin + href;
    std::string directory = baseUrl;
    if (pathStart == std::string::npos) directory += '/';
    else if (directory.back() != '/') {
        const size_t slash = directory.find_last_of('/');
        directory.resize(slash == std::string::npos ? directory.size() : slash + 1);
    }
    return directory + href;
}

bool normalizeCaldavServerUrl(const std::string& input, std::string& out) {
    std::string url = trim(input);
    while (!url.empty() && url.back() == '/') url.pop_back();
    const std::string prefix = lower(url);
    if (prefix.rfind("https://", 0) != 0 && prefix.rfind("http://", 0) != 0) return false;
    if (url.size() <= (prefix.rfind("https://", 0) == 0 ? 8u : 7u)) return false;
    if (url.find_first_of(" \t\r\n") != std::string::npos) return false;
    out = url;
    return true;
}

std::string caldavCollectionNameFromHref(const std::string& rawHref) {
    std::string href = rawHref;
    while (!href.empty() && href.back() == '/') href.pop_back();
    const size_t slash = href.find_last_of('/');
    std::string name = slash == std::string::npos ? href : href.substr(slash + 1);
    std::string out;
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '%' && i + 2 < name.size()) {
            const std::string hex = name.substr(i + 1, 2);
            char* end = nullptr;
            const long value = std::strtol(hex.c_str(), &end, 16);
            if (end != nullptr && *end == '\0' && value > 0 && value < 128) {
                out += static_cast<char>(value);
                i += 2;
                continue;
            }
        }
        out += name[i] == '+' ? ' ' : name[i];
    }
    return out.empty() ? "Calendar" : out;
}

uint8_t caldavPaletteIndexFromColor(const std::string& colorHex, uint8_t fallback) {
    std::string hex = colorHex;
    const size_t hash = hex.find('#');
    if (hash != std::string::npos) hex = hex.substr(hash + 1);
    hex = hexToLower(hex);
    if (hex.size() < 6) return fallback;
    const uint32_t rgbValue = static_cast<uint32_t>(std::strtoul(hex.substr(0, 6).c_str(), nullptr, 16));
    const Rgb target = rgbFromHex(rgbValue);
    int best = fallback;
    double bestDistance = 1e18;
    for (int index = 0; index < ROSE_SWATCH_COUNT; ++index) {
        const Rgb swatch = swatchRgb(index);
        const double dr = target.r - swatch.r;
        const double dg = target.g - swatch.g;
        const double db = target.b - swatch.b;
        const double distance = dr * dr + dg * dg + db * db;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = index;
        }
    }
    return static_cast<uint8_t>(best);
}

