#pragma once

#include <string>
#include <vector>

// Pure WebDAV/CalDAV XML parsing helpers. No HTTP or LVGL dependencies, so
// discovery and REPORT parsing are covered by the host tests.

struct CaldavReportResource {
    std::string href;
    std::string etag;
    std::string calendarData;
};

/** One <D:response> of a REPORT/calendar-query multistatus reply that has calendar-data. */
std::vector<CaldavReportResource> parseCaldavReport(const std::string& xml);

struct CaldavDiscoveredCollection {
    std::string href;
    std::string displayName;
    std::string colorHex;
    bool readOnly = false;
};

struct CaldavPropfindResult {
    std::string currentUserPrincipalHref;
    std::string calendarHomeSetHref;
    std::vector<CaldavDiscoveredCollection> collections;
};

/**
 * Parses a PROPFIND multistatus reply: principal / calendar-home links and
 * responses whose resourcetype contains <C:calendar/>.
 */
CaldavPropfindResult parseCaldavPropfind(const std::string& xml);

/** Resolves an href from a CalDAV reply against the request base URL. */
std::string resolveCaldavUrl(const std::string& baseUrl, const std::string& href);

/** Trims whitespace; returns false when the URL is not http:// or https://. */
bool normalizeCaldavServerUrl(const std::string& input, std::string& out);

/** Last path segment of a collection href, percent-decoded where simple. */
std::string caldavCollectionNameFromHref(const std::string& href);

/** Maps a #RRGGBB[AA] calendar-color to the nearest RosePlanner swatch index. */
uint8_t caldavPaletteIndexFromColor(const std::string& colorHex, uint8_t fallback);

