#include "PlannerCaldav.h"

#include "PlannerIcs.h"

#include <http/client.h>
#include <tactility/log.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>

namespace {

constexpr auto* TAG = "RoseCaldav";
constexpr size_t MAX_RESPONSE_BYTES = 4 * 1024 * 1024;

#if defined(ESP_PLATFORM)
constexpr size_t STACK_SIZE = 24 * 1024;
#else
constexpr size_t STACK_SIZE = 128 * 1024;
#endif

const char BASE64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64(const std::string& input) {
    std::string out;
    out.reserve((input.size() + 2) / 3 * 4);
    size_t i = 0;
    while (i + 3 <= input.size()) {
        const unsigned value = (static_cast<unsigned char>(input[i]) << 16) |
            (static_cast<unsigned char>(input[i + 1]) << 8) | static_cast<unsigned char>(input[i + 2]);
        out += BASE64[(value >> 18) & 63];
        out += BASE64[(value >> 12) & 63];
        out += BASE64[(value >> 6) & 63];
        out += BASE64[value & 63];
        i += 3;
    }
    const size_t remaining = input.size() - i;
    if (remaining == 1) {
        const unsigned value = static_cast<unsigned char>(input[i]) << 16;
        out += BASE64[(value >> 18) & 63];
        out += BASE64[(value >> 12) & 63];
        out += "==";
    } else if (remaining == 2) {
        const unsigned value = (static_cast<unsigned char>(input[i]) << 16) |
            (static_cast<unsigned char>(input[i + 1]) << 8);
        out += BASE64[(value >> 18) & 63];
        out += BASE64[(value >> 12) & 63];
        out += BASE64[(value >> 6) & 63];
        out += '=';
    }
    return out;
}

std::string trim(const std::string& text) {
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string urlEncodePath(const std::string& text) {
    static const char* HEX = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '@' || c == '+') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += HEX[(c >> 4) & 15];
            out += HEX[c & 15];
        }
    }
    return out;
}

std::string withTrailingSlash(std::string url) {
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url + "/";
}

struct HttpResponse {
    int status = 0;
    std::string body;
    std::string etag;
    bool tooLarge = false;
};

std::string describeFailure(HttpClientFailure failure) {
    switch (failure) {
        case HTTP_CLIENT_FAILURE_URL: return "Invalid server address";
        case HTTP_CLIENT_FAILURE_CONNECT: return "Can't connect to the server";
        case HTTP_CLIENT_FAILURE_CERTIFICATE: return "HTTPS certificate not trusted";
        case HTTP_CLIENT_FAILURE_PROTOCOL: return "Invalid server response";
        case HTTP_CLIENT_FAILURE_TIMEOUT: return "Server timed out";
        case HTTP_CLIENT_FAILURE_CANCELLED: return "Sync cancelled";
        case HTTP_CLIENT_FAILURE_MEMORY: return "Out of memory";
        case HTTP_CLIENT_FAILURE_REDIRECT: return "Bad redirect";
        case HTTP_CLIENT_FAILURE_REQUEST: return "Request failed";
        default: return "Network request failed";
    }
}

std::string httpStatusError(int status) {
    if (status == 401 || status == 403) return "Authentication failed";
    if (status == 404) return "Address not found (HTTP 404)";
    return "Server returned HTTP " + std::to_string(status);
}

bool httpRequest(const std::string& method, const std::string& url, const std::string& body,
                 const std::map<std::string, std::string>& headers, const std::string& username,
                 const std::string& password, HttpResponse& response, std::string& error) {
    response = HttpResponse {};
    HttpClient* client = http_client_alloc();
    if (client == nullptr) {
        error = "Out of memory";
        return false;
    }
    http_client_set_max_redirects(client, 3);
    http_client_set_header(client, "User-Agent", "Tactility RosePlanner");
    http_client_set_header(client, "Accept-Encoding", "identity");
    if (!username.empty()) {
        const std::string auth = "Basic " + base64(username + ":" + password);
        http_client_set_header(client, "Authorization", auth.c_str());
    }
    for (const auto& header : headers) {
        if (http_client_set_header(client, header.first.c_str(), header.second.c_str()) != ERROR_NONE) {
            http_client_free(client);
            error = "Invalid request header";
            return false;
        }
    }
    const error_t result = http_client_send(client, method.c_str(), url.c_str(),
                                            body.empty() ? nullptr : body.data(), body.size());
    if (result != ERROR_NONE) {
        error = describeFailure(http_client_get_failure(client));
        LOG_W(TAG, "%s %s failed: %s", method.c_str(), url.c_str(), error.c_str());
        http_client_free(client);
        return false;
    }
    response.status = http_client_get_status_code(client);
    const char* etag = http_client_get_header(client, "etag");
    if (etag != nullptr) response.etag = etag;
    if (response.status >= 200 && response.status < 300) {
        char buffer[2048];
        int count = 0;
        while ((count = http_client_read(client, buffer, sizeof(buffer))) > 0) {
            if (response.body.size() + static_cast<size_t>(count) > MAX_RESPONSE_BYTES) {
                response.tooLarge = true;
                break;
            }
            response.body.append(buffer, static_cast<size_t>(count));
        }
        if (count < 0 && !response.tooLarge) {
            error = describeFailure(http_client_get_failure(client));
            http_client_close(client);
            http_client_free(client);
            return false;
        }
    }
    http_client_close(client);
    http_client_free(client);
    if (response.tooLarge) {
        error = "Server response is too large";
        return false;
    }
    return true;
}

bool fetchIcsFeed(const std::string& url, std::string& body, std::string& error) {
    HttpResponse response;
    const std::map<std::string, std::string> headers = {
        {"Accept", "text/calendar, text/plain;q=0.9, */*;q=0.8"},
    };
    if (!httpRequest("GET", url, {}, headers, "", "", response, error)) return false;
    if (response.status != 200) {
        error = httpStatusError(response.status);
        return false;
    }
    body = std::move(response.body);
    return true;
}

bool verifyCollection(const std::string& url, const std::string& username, const std::string& password,
                      std::string& error) {
    static const char* QUERY_BODY =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<C:calendar-query xmlns:D=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\">"
        "<D:prop><D:getetag/></D:prop>"
        "<C:filter><C:comp-filter name=\"VCALENDAR\"/></C:filter>"
        "</C:calendar-query>";
    HttpResponse response;
    const std::map<std::string, std::string> headers = {
        {"Depth", "1"},
        {"Content-Type", "application/xml; charset=utf-8"},
        {"Accept", "application/xml"},
    };
    if (!httpRequest("REPORT", url, QUERY_BODY, headers, username, password, response, error)) return false;
    if (response.status != 207) {
        error = httpStatusError(response.status);
        return false;
    }
    return true;
}

bool reportCollection(const std::string& url, const std::string& username, const std::string& password,
                      std::vector<CaldavReportResource>& resources, std::string& error) {
    static const char* QUERY_BODY =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<C:calendar-query xmlns:D=\"DAV:\" xmlns:C=\"urn:ietf:params:xml:ns:caldav\">"
        "<D:prop><D:getetag/><C:calendar-data/></D:prop>"
        "<C:filter><C:comp-filter name=\"VCALENDAR\"/></C:filter>"
        "</C:calendar-query>";
    HttpResponse response;
    const std::map<std::string, std::string> headers = {
        {"Depth", "1"},
        {"Content-Type", "application/xml; charset=utf-8"},
        {"Accept", "application/xml"},
    };
    if (!httpRequest("REPORT", url, QUERY_BODY, headers, username, password, response, error)) return false;
    if (response.status != 207) {
        error = httpStatusError(response.status);
        return false;
    }
    resources = parseCaldavReport(response.body);
    return true;
}

bool deleteResource(const std::string& url, const std::string& etag, const std::string& username,
                    const std::string& password, std::string& error) {
    std::map<std::string, std::string> headers;
    if (!etag.empty()) headers["If-Match"] = etag;
    HttpResponse response;
    if (!httpRequest("DELETE", url, {}, headers, username, password, response, error)) return false;
    if (response.status == 200 || response.status == 204 || response.status == 404 || response.status == 410) return true;
    if (response.status == 412) {
        error = "The server changed; sync again";
        return false;
    }
    error = httpStatusError(response.status);
    return false;
}

bool putResource(const std::string& url, const std::string& ics, const std::string& baseEtag,
                 const std::string& username, const std::string& password, std::string& newEtag,
                 std::string& error) {
    std::map<std::string, std::string> headers = {{"Content-Type", "text/calendar; charset=utf-8"}};
    if (baseEtag.empty()) headers["If-None-Match"] = "*";
    else headers["If-Match"] = baseEtag;
    HttpResponse response;
    if (!httpRequest("PUT", url, ics, headers, username, password, response, error)) return false;
    if (response.status == 200 || response.status == 201 || response.status == 204) {
        newEtag = trim(response.etag);
        return true;
    }
    if (response.status == 412) error = "The server changed; sync again";
    else if (response.status == 401 || response.status == 403) error = "Authentication failed";
    else error = "Upload failed (HTTP " + std::to_string(response.status) + ")";
    return false;
}

void syncOneCalendar(CaldavSyncJob& job, CaldavSyncOutcome& outcome, std::atomic<bool>& cancelled) {
    outcome.calendarId = job.calendarId;
    std::string error;
    if (job.icsFeed) {
        std::string body;
        if (!fetchIcsFeed(job.url, body, error)) {
            outcome.error = error;
            return;
        }
        if (cancelled.load()) return;
        std::vector<PlannerRemoteItem> remoteItems;
        int recurring = 0;
        const std::string prefix = "feed-" + std::to_string(job.calendarId) + "-";
        if (!decodePlannerIcsFeed(body, prefix, job.fallbackColor, remoteItems, &recurring, nullptr)) {
            outcome.error = "Not an iCalendar feed";
            return;
        }
        uint32_t nextId = job.nextId == 0 ? 1 : job.nextId;
        PlannerSyncPlan plan = planCalendarSync(job.calendarId, job.local, job.tombstones, remoteItems, job.now, true, nextId);
        outcome.nextId = nextId;
        outcome.downloaded = plan.downloaded;
        outcome.uploaded = 0;
        outcome.conflicts = plan.conflicts;
        outcome.recurrenceSkipped = recurring;
        outcome.plan = std::move(plan);
        outcome.ok = true;
        return;
    }
    std::vector<CaldavReportResource> resources;
    if (!reportCollection(withTrailingSlash(job.url), job.username, job.password, resources, error)) {
        outcome.error = error;
        return;
    }
    if (cancelled.load()) return;

    std::vector<PlannerRemoteItem> remoteItems;
    std::map<std::string, std::string> hrefByUid;
    for (const CaldavReportResource& resource : resources) {
        const std::string etag = trim(resource.etag);
        const std::string fallbackUid = plannerIcsUidFromHref(resource.href);
        PlannerRemoteItem remote;
        bool recurring = false;
        if (!decodePlannerIcs(resource.calendarData, etag, fallbackUid, job.fallbackColor, remote, &recurring)) continue;
        if (recurring) outcome.recurrenceSkipped++;
        hrefByUid[remote.uid] = resolveCaldavUrl(withTrailingSlash(job.url), resource.href);
        remoteItems.push_back(std::move(remote));
    }

    uint32_t nextId = job.nextId == 0 ? 1 : job.nextId;
    PlannerSyncPlan plan = planCalendarSync(job.calendarId, job.local, job.tombstones, remoteItems, job.now, job.readOnly, nextId);
    outcome.nextId = nextId;
    outcome.downloaded = plan.downloaded;
    outcome.uploaded = plan.uploaded;
    outcome.conflicts = plan.conflicts;

    std::string firstError;

    // Deletes from tombstones. Failed deletes stay pending for the next sync.
    if (!job.readOnly) {
        for (const PlannerTombstone& tombstone : plan.deletes) {
            if (cancelled.load()) return;
            std::string url;
            const auto href = hrefByUid.find(tombstone.uid);
            if (href != hrefByUid.end()) url = href->second;
            else url = withTrailingSlash(job.url) + urlEncodePath(tombstone.uid) + ".ics";
            std::string deleteError;
            if (!deleteResource(url, tombstone.etag, job.username, job.password, deleteError)) {
                if (firstError.empty()) firstError = deleteError;
                plan.pendingDeletes.push_back(tombstone);
            }
        }
    }

    // Uploads: new and dirty local items. Update the local copy with the ETag
    // returned by the server; failed uploads stay dirty for the next pass.
    if (!job.readOnly) {
        for (const PlannerDatedItem& upload : plan.uploads) {
            if (cancelled.load()) return;
            std::string url;
            const auto href = hrefByUid.find(upload.item.uid);
            if (href != hrefByUid.end()) url = href->second;
            else url = withTrailingSlash(job.url) + urlEncodePath(upload.item.uid) + ".ics";
            const std::string ics = encodePlannerIcs(upload, job.now);
            std::string newEtag;
            std::string uploadError;
            if (!putResource(url, ics, upload.item.etag, job.username, job.password, newEtag, uploadError)) {
                if (firstError.empty()) firstError = uploadError;
                continue;
            }
            for (PlannerDatedItem& local : plan.local) {
                if (local.item.uid == upload.item.uid) {
                    local.item.etag = newEtag;
                    local.item.dirty = false;
                    local.item.syncedModified = local.item.modified;
                    local.item.remoteModified = local.item.modified;
                    break;
                }
            }
        }
    }

    outcome.plan = std::move(plan);
    outcome.error = firstError;
    outcome.ok = true;
}

} // namespace

PlannerCaldavWorker::~PlannerCaldavWorker() {
    cancel();
}

void PlannerCaldavWorker::init(TaskEventGroup* group, uint32_t bit) {
    eventGroup = group;
    eventBit = bit;
}

bool PlannerCaldavWorker::startConnect(const std::string& serverUrl, const std::string& username,
                                       const std::string& password,
                                       std::vector<CaldavDiscoveredCollection> candidates, int provider) {
    if (thread != nullptr) return false;
    pendingVerify = true;
    pendingResult = CaldavJobResult {};
    pendingResult.type = CaldavJobResult::Type::Verify;
    pendingResult.accountUrl = serverUrl;
    pendingResult.accountUser = username;
    pendingResult.accountPassword = password;
    pendingResult.provider = provider;
    pendingResult.collections = std::move(candidates);
    cancelled = false;
    done = false;
    thread = thread_alloc_full("rose_caldav", STACK_SIZE, threadMain, this, tskNO_AFFINITY);
    if (thread == nullptr || thread_start(thread) != ERROR_NONE) {
        if (thread != nullptr) thread_free(thread);
        thread = nullptr;
        pendingResult.type = CaldavJobResult::Type::None;
        pendingResult.error = "Can't start network task";
        done = true;
        if (eventGroup != nullptr) task_event_group_signal(eventGroup, eventBit);
        return false;
    }
    return true;
}

bool PlannerCaldavWorker::startSync(std::vector<CaldavSyncJob> jobs) {
    if (thread != nullptr) return false;
    pendingVerify = false;
    pendingJobs = std::move(jobs);
    pendingResult = CaldavJobResult {};
    pendingResult.type = CaldavJobResult::Type::Sync;
    cancelled = false;
    done = false;
    thread = thread_alloc_full("rose_caldav", STACK_SIZE, threadMain, this, tskNO_AFFINITY);
    if (thread == nullptr || thread_start(thread) != ERROR_NONE) {
        if (thread != nullptr) thread_free(thread);
        thread = nullptr;
        pendingResult.type = CaldavJobResult::Type::None;
        pendingResult.error = "Can't start network task";
        done = true;
        if (eventGroup != nullptr) task_event_group_signal(eventGroup, eventBit);
        return false;
    }
    return true;
}

void PlannerCaldavWorker::join() {
    if (thread != nullptr) {
        thread_join(thread, portMAX_DELAY, pdMS_TO_TICKS(20));
        thread_free(thread);
        thread = nullptr;
    }
}

void PlannerCaldavWorker::cancel() {
    cancelled = true;
    join();
}

CaldavJobResult PlannerCaldavWorker::finish() {
    join();
    done = false;
    CaldavJobResult result = std::move(pendingResult);
    pendingResult = CaldavJobResult {};
    pendingJobs.clear();
    return result;
}

int32_t PlannerCaldavWorker::threadMain(void* context) {
    auto* worker = static_cast<PlannerCaldavWorker*>(context);
    worker->run();
    worker->done = true;
    if (worker->eventGroup != nullptr) task_event_group_signal(worker->eventGroup, worker->eventBit);
    return 0;
}

void PlannerCaldavWorker::run() {
    if (pendingVerify) {
        std::vector<CaldavDiscoveredCollection> verified;
        std::string error;
        if (pendingResult.provider == 2) {
            for (CaldavDiscoveredCollection candidate : pendingResult.collections) {
                if (cancelled.load()) {
                    pendingResult.error = "Cancelled";
                    pendingResult.collections.clear();
                    return;
                }
                std::string body;
                std::string verifyError;
                std::vector<PlannerRemoteItem> items;
                std::string feedName;
                if (!fetchIcsFeed(candidate.href, body, verifyError) ||
                    !decodePlannerIcsFeed(body, "verify-", 0, items, nullptr, &feedName)) {
                    if (verifyError.empty()) verifyError = "Not an iCalendar feed";
                    error = candidate.displayName.empty() ? candidate.href : candidate.displayName;
                    error += ": " + verifyError;
                    break;
                }
                if (!feedName.empty()) candidate.displayName = feedName;
                candidate.readOnly = true;
                verified.push_back(std::move(candidate));
            }
            if (error.empty()) {
                pendingResult.collections = std::move(verified);
                pendingResult.ok = true;
            } else {
                pendingResult.error = error;
                pendingResult.collections.clear();
            }
            LOG_I(TAG, "verify ICS: ok=%d calendars=%u error=%s", pendingResult.ok ? 1 : 0,
                  static_cast<unsigned>(pendingResult.collections.size()), pendingResult.error.c_str());
            return;
        }
        for (const CaldavDiscoveredCollection& candidate : pendingResult.collections) {
            if (cancelled.load()) {
                pendingResult.error = "Cancelled";
                pendingResult.collections.clear();
                return;
            }
            std::string verifyError;
            if (!verifyCollection(candidate.href, pendingResult.accountUser, pendingResult.accountPassword, verifyError)) {
                error = candidate.displayName.empty() ? candidate.href : candidate.displayName;
                error += ": " + verifyError;
                break;
            }
            verified.push_back(candidate);
        }
        if (error.empty()) {
            pendingResult.collections = std::move(verified);
            pendingResult.ok = true;
        } else {
            pendingResult.error = error;
            pendingResult.collections.clear();
        }
        LOG_I(TAG, "verify: ok=%d calendars=%u error=%s", pendingResult.ok ? 1 : 0,
              static_cast<unsigned>(pendingResult.collections.size()), pendingResult.error.c_str());
        return;
    }

    uint32_t runningNextId = pendingJobs.empty() ? 1 : pendingJobs.front().nextId;
    if (runningNextId == 0) runningNextId = 1;
    int succeeded = 0;
    std::string firstError;
    for (CaldavSyncJob& job : pendingJobs) {
        if (cancelled.load()) break;
        job.nextId = runningNextId;
        CaldavSyncOutcome outcome;
        syncOneCalendar(job, outcome, cancelled);
        if (outcome.nextId > runningNextId) runningNextId = outcome.nextId;
        if (outcome.ok) {
            ++succeeded;
        } else if (firstError.empty()) {
            firstError = outcome.error;
        }
        LOG_I(TAG, "calendar %u: ok=%d downloaded=%d uploaded=%d conflicts=%d recurring=%d error=%s",
              static_cast<unsigned>(outcome.calendarId), outcome.ok ? 1 : 0, outcome.downloaded, outcome.uploaded,
              outcome.conflicts, outcome.recurrenceSkipped, outcome.error.c_str());
        pendingResult.calendars.push_back(std::move(outcome));
    }
    pendingResult.ok = succeeded > 0;
    pendingResult.error = firstError;
}
