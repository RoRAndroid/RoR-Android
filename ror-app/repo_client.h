/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2025-2026 RoR Android Contributors

    RoR Android is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    RoR Android is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with RoR Android. If not, see <https://www.gnu.org/licenses/>.
*/

// repo_client.h — встроенный браузер и загрузчик модов из официального репозитория RoR (без внешних библиотек).
#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>
#include <deque>
#include <fstream>
#include <sstream>

bool PlatformHttpGet(const std::string& url, std::string& outBody, std::string& outErr);
bool PlatformHttpDownload(const std::string& url, const std::string& destPath, std::string& outErr);
void PlatformHttpProgress(long long& outCur, long long& outTotal);
void PlatformOpenUrl(const std::string& url);

namespace repo {

static const char* kDefaultApiUrl = "https://v2.api.rigsofrods.org";

struct JsonVal
{
    enum Type { J_NULL = 0, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
    Type type = J_NULL;
    bool bval = false;
    double nval = 0.0;
    std::string sval;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    const JsonVal* get(const char* k) const
    {
        if (type != J_OBJ) return nullptr;
        auto it = obj.find(k);
        return (it == obj.end()) ? nullptr : &it->second;
    }
    std::string str(const char* k) const
    {
        const JsonVal* v = get(k);
        return (v && v->type == J_STR) ? v->sval : "";
    }
    long long i64(const char* k, long long def = 0) const
    {
        const JsonVal* v = get(k);
        return (v && v->type == J_NUM) ? (long long)v->nval : def;
    }
    float flt(const char* k, float def = 0.0f) const
    {
        const JsonVal* v = get(k);
        return (v && v->type == J_NUM) ? (float)v->nval : def;
    }
};

namespace json {
struct Parser
{
    const char* p = nullptr;
    const char* end = nullptr;
    int depth = 0;

    void skipWs() { while (p < end && (unsigned char)*p <= ' ') p++; }

    bool parseStr(std::string& out)
    {
        if (p >= end || *p != '"') return false;
        p++;
        out.clear();
        while (p < end)
        {
            char c = *p++;
            if (c == '"') return true;
            if (c == '\\')
            {
                if (p >= end) return false;
                char e = *p++;
                switch (e)
                {
                case '"': case '\\': case '/': out.push_back(e); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    if (p + 4 <= end)
                    {
                        unsigned cp = 0;
                        for (int i = 0; i < 4; i++)
                        {
                            char h = p[i];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                        }
                        p += 4;
                        if (cp >= 32 && cp <= 126) out.push_back((char)cp);
                        else if (cp >= 0x80) out.push_back('?');
                    }
                    break;
                default: out.push_back(e); break;
                }
            }
            else out.push_back(c);
        }
        return false;
    }

    bool parseVal(JsonVal& out)
    {
        if (depth > 48) return false;
        skipWs();
        if (p >= end) return false;
        char c = *p;
        if (c == '"')
        {
            out.type = JsonVal::J_STR;
            return parseStr(out.sval);
        }
        if (c == '{')
        {
            p++; depth++;
            out.type = JsonVal::J_OBJ;
            skipWs();
            if (p < end && *p == '}') { p++; depth--; return true; }
            while (p < end)
            {
                skipWs();
                std::string k;
                if (!parseStr(k)) { depth--; return false; }
                skipWs();
                if (p >= end || *p != ':') { depth--; return false; }
                p++;
                JsonVal v;
                if (!parseVal(v)) { depth--; return false; }
                out.obj.emplace(std::move(k), std::move(v));
                skipWs();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') { p++; depth--; return true; }
                depth--; return false;
            }
            depth--; return false;
        }
        if (c == '[')
        {
            p++; depth++;
            out.type = JsonVal::J_ARR;
            skipWs();
            if (p < end && *p == ']') { p++; depth--; return true; }
            while (p < end)
            {
                JsonVal v;
                if (!parseVal(v)) { depth--; return false; }
                out.arr.push_back(std::move(v));
                skipWs();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') { p++; depth--; return true; }
                depth--; return false;
            }
            depth--; return false;
        }
        if (end - p >= 4 && std::memcmp(p, "true", 4) == 0) { p += 4; out.type = JsonVal::J_BOOL; out.bval = true; return true; }
        if (end - p >= 5 && std::memcmp(p, "false", 5) == 0) { p += 5; out.type = JsonVal::J_BOOL; out.bval = false; return true; }
        if (end - p >= 4 && std::memcmp(p, "null", 4) == 0) { p += 4; out.type = JsonVal::J_NULL; return true; }
        if (c == '-' || (c >= '0' && c <= '9'))
        {
            char* ep = nullptr;
            out.nval = std::strtod(p, &ep);
            if (ep == p) return false;
            p = ep;
            out.type = JsonVal::J_NUM;
            return true;
        }
        return false;
    }
};

inline bool Parse(const std::string& src, JsonVal& out)
{
    Parser ps;
    ps.p = src.data();
    ps.end = src.data() + src.size();
    return ps.parseVal(out);
}
} // namespace json

struct Category
{
    int id = 1;
    std::string title;
    int count = 0;
};

struct RepoFile
{
    int id = 0;
    std::string filename;
    long long size = 0;
    bool installed = false;
};

struct RepoItem
{
    int id = 0;
    std::string title;
    std::string tagLine;
    std::string authors;
    std::string version;
    std::string iconUrl;
    int categoryId = 0;
    int downloads = 0;
    long long lastUpdate = 0;
    float ratingAvg = 0.0f;
    int ratingCount = 0;
    int viewCount = 0;
    std::string description, categoryName;
};

enum SortMode { SORT_UPDATE = 0, SORT_DOWNLOADS = 1, SORT_RATING = 2, SORT_TITLE = 3 };

inline std::string Lower(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

class RepoClient
{
public:
    ~RepoClient() { stopThumbs(); joinAll(); }

    void setThumbCacheDir(const std::string& d) { thumbDir_ = d; }

    void stopThumbs()
    {
        thumbStop_.store(true);
        if (thumbThread_.joinable()) thumbThread_.join();
    }

    void requestThumb(int itemId, const std::string& url)
    {
        if (itemId <= 0 || url.empty()) return;
        {
            std::lock_guard<std::mutex> lk(thumbMtx_);
            if (thumbDoneIds_.count(itemId)) return;
            for (const auto& q : thumbQueue_) if (q.first == itemId) return;
            if (thumbQueue_.size() > 24) thumbQueue_.pop_back();
            thumbQueue_.push_front({itemId, url});
        }
        if (!thumbRunning_.exchange(true))
        {
            if (thumbThread_.joinable()) thumbThread_.join();
            thumbStop_.store(false);
            thumbThread_ = std::thread([this]() { thumbWorker(); });
        }
    }

    bool popReadyThumb(int& outId, std::string& outBytes)
    {
        std::lock_guard<std::mutex> lk(thumbMtx_);
        if (thumbReady_.empty()) return false;
        outId = thumbReady_.front().first;
        outBytes = std::move(thumbReady_.front().second);
        thumbReady_.pop_front();
        return true;
    }

    void joinAll()
    {
        if (listThread_.joinable()) listThread_.join();
        if (detailThread_.joinable()) detailThread_.join();
        if (dlThread_.joinable()) dlThread_.join();
    }

    void refreshList()
    {
        if (busyList_.load()) return;
        if (listThread_.joinable()) listThread_.join();
        listDone_.store(false);
        busyList_.store(true);
        status_ = "Loading repository list...";
        listThread_ = std::thread([this]() {
            std::string body, err;
            std::string url = std::string(kDefaultApiUrl) + "/resources";
            auto resItems = std::make_unique<std::vector<RepoItem>>();
            auto resCats  = std::make_unique<std::vector<Category>>();
            bool ok = PlatformHttpGet(url, body, err);
            if (ok)
            {
                JsonVal doc;
                const JsonVal* arr = nullptr;
                if (!json::Parse(body, doc) || !(arr = doc.get("resources")) || arr->type != JsonVal::J_ARR)
                {
                    ok = false;
                    err = "Invalid repository JSON";
                }
                else
                {
                    resItems->reserve(arr->arr.size());
                    for (const auto& r : arr->arr)
                    {
                        if (r.type != JsonVal::J_OBJ) continue;
                        int catId = (int)r.i64("resource_category_id");
                        if (catId == 11 || catId == 12 || catId == 13 || catId == 17 || catId == 19) continue;
                        RepoItem it;
                        it.id = (int)r.i64("resource_id");
                        it.title = r.str("title");
                        it.tagLine = r.str("tag_line");
                        it.version = r.str("version");
                        it.iconUrl = r.str("icon_url");
                        it.categoryId = catId;
                        it.downloads = (int)r.i64("download_count");
                        it.lastUpdate = r.i64("last_update");
                        it.ratingAvg = r.flt("rating_avg");
                        it.ratingCount = (int)r.i64("rating_count");
                        it.viewCount = (int)r.i64("view_count");
                        if (const JsonVal* cf = r.get("custom_fields"))
                            it.authors = cf->str("authors");
                        resItems->push_back(std::move(it));
                    }
                    std::string cbody, cerr;
                    if (PlatformHttpGet(std::string(kDefaultApiUrl) + "/resource-categories", cbody, cerr))
                    {
                        JsonVal cdoc;
                        const JsonVal* carr = nullptr;
                        if (json::Parse(cbody, cdoc) && (carr = cdoc.get("categories")) && carr->type == JsonVal::J_ARR)
                        {
                            for (const auto& c : carr->arr)
                            {
                                int cid = (int)c.i64("resource_category_id");
                                if (cid >= 8 && cid <= 13) continue;
                                resCats->push_back({cid, c.str("title"), (int)c.i64("resource_count")});
                            }
                        }
                    }
                }
            }
            {
                std::lock_guard<std::mutex> lk(mtx_);
                pendingItems_ = std::move(resItems);
                pendingCats_  = std::move(resCats);
                pendingListOk_ = ok;
                pendingListErr_ = err;
            }
            listDone_.store(true, std::memory_order_release);
        });
    }

    void openResource(int itemIdx, const std::vector<std::string>& modDirs)
    {
        if (itemIdx < 0 || itemIdx >= (int)items_.size() || busyDetail_.load()) return;
        if (detailThread_.joinable()) detailThread_.join();
        selectedItemIdx_ = itemIdx;
        files_.clear();
        detailDone_.store(false);
        busyDetail_.store(true);
        int resId = items_[itemIdx].id;
        status_ = "Loading files for " + items_[itemIdx].title + "...";
        detailThread_ = std::thread([this, resId, modDirs]() {
            std::string body, err;
            auto resFiles = std::make_unique<std::vector<RepoFile>>();
            bool ok = PlatformHttpGet(std::string(kDefaultApiUrl) + "/resources/" + std::to_string(resId), body, err);
            if (ok)
            {
                JsonVal doc;
                const JsonVal* res = nullptr;
                const JsonVal* arr = nullptr;
                if (json::Parse(body, doc) && (res = doc.get("resource")) &&
                    (arr = res->get("current_files")) && arr->type == JsonVal::J_ARR)
                {
                    std::string rawDesc = res->str("description");
                    if (rawDesc.empty()) rawDesc = res->str("tag_line");
                    std::string cleanDesc; bool inB = false, inH = false;
                    for (char ch : rawDesc) {
                        if (ch == '[') { inB = true; continue; }
                        if (ch == ']' && inB) { inB = false; continue; }
                        if (ch == '<') { inH = true; continue; }
                        if (ch == '>' && inH) { inH = false; continue; }
                        if (!inB && !inH) cleanDesc.push_back(ch == '\r' ? ' ' : ch);
                    }
                    { std::lock_guard<std::mutex> lk(mtx_); pendingDetailDesc_ = std::move(cleanDesc); }
                    for (const auto& f : arr->arr)
                    {
                        RepoFile rf;
                        rf.id = (int)f.i64("id");
                        rf.filename = f.str("filename");
                        rf.size = f.i64("size");
                        if (!rf.filename.empty())
                        {
                            for (const auto& d : modDirs)
                            {
                                struct stat st;
                                if (stat((d + "/" + rf.filename).c_str(), &st) == 0) { rf.installed = true; break; }
                            }
                            resFiles->push_back(std::move(rf));
                        }
                    }
                    std::sort(resFiles->begin(), resFiles->end(), [](const RepoFile& a, const RepoFile& b){ return a.id > b.id; });
                }
                else { ok = false; err = "Invalid resource details"; }
            }
            {
                std::lock_guard<std::mutex> lk(mtx_);
                pendingFiles_ = std::move(resFiles);
                pendingDetailOk_ = ok;
                pendingDetailErr_ = err;
            }
            detailDone_.store(true, std::memory_order_release);
        });
    }

    void startDownload(int fileIdx, const std::string& destDir)
    {
        if (busyDl_.load() || selectedItemIdx_ < 0 || selectedItemIdx_ >= (int)items_.size()) return;
        if (fileIdx < 0 || fileIdx >= (int)files_.size()) return;
        if (dlThread_.joinable()) dlThread_.join();
        const RepoItem& item = items_[selectedItemIdx_];
        const RepoFile& rf   = files_[fileIdx];
        std::string url = "https://forum.rigsofrods.org/resources/" + std::to_string(item.id) + "/download?file=" + std::to_string(rf.id);
        std::string dest = destDir + "/" + rf.filename;
        dlFileIdx_ = fileIdx;
        dlName_ = rf.filename;
        dlDone_.store(false);
        busyDl_.store(true);
        status_ = "Downloading " + rf.filename + "...";
        dlThread_ = std::thread([this, url, dest]() {
            std::string err;
            bool ok = PlatformHttpDownload(url, dest, err);
            {
                std::lock_guard<std::mutex> lk(mtx_);
                pendingDlOk_ = ok;
                pendingDlErr_ = err;
            }
            dlDone_.store(true, std::memory_order_release);
        });
    }

    bool poll(bool& outInstalledNew)
    {
        outInstalledNew = false;
        if (busyList_.load() && listDone_.load(std::memory_order_acquire))
        {
            if (listThread_.joinable()) listThread_.join();
            busyList_.store(false); listDone_.store(false);
            std::lock_guard<std::mutex> lk(mtx_);
            if (pendingListOk_ && pendingItems_)
            {
                items_ = std::move(*pendingItems_);
                cats_  = pendingCats_ ? std::move(*pendingCats_) : std::vector<Category>();
                catPos_ = -1;
                applyFilterAndSort();
                char b[96]; std::snprintf(b, sizeof(b), "Repo loaded: %zu mods", items_.size());
                status_ = b;
            }
            else status_ = "Repo error: " + pendingListErr_;
            pendingItems_.reset(); pendingCats_.reset();
            return true;
        }
        if (busyDetail_.load() && detailDone_.load(std::memory_order_acquire))
        {
            if (detailThread_.joinable()) detailThread_.join();
            busyDetail_.store(false); detailDone_.store(false);
            std::lock_guard<std::mutex> lk(mtx_);
            if (pendingDetailOk_ && pendingFiles_)
            {
                files_ = std::move(*pendingFiles_);
                if (selectedItemIdx_ >= 0 && selectedItemIdx_ < (int)items_.size() && !pendingDetailDesc_.empty())
                    items_[selectedItemIdx_].description = pendingDetailDesc_;
                status_ = files_.empty() ? "No downloadable files" : "Select a file to install";
            }
            else status_ = "Details error: " + pendingDetailErr_;
            pendingFiles_.reset();
            return true;
        }
        if (busyDl_.load() && dlDone_.load(std::memory_order_acquire))
        {
            if (dlThread_.joinable()) dlThread_.join();
            busyDl_.store(false); dlDone_.store(false);
            std::lock_guard<std::mutex> lk(mtx_);
            if (pendingDlOk_)
            {
                if (dlFileIdx_ >= 0 && dlFileIdx_ < (int)files_.size()) files_[dlFileIdx_].installed = true;
                status_ = "Installed: " + dlName_;
                outInstalledNew = true;
            }
            else status_ = "Download failed: " + pendingDlErr_;
            return true;
        }
        return false;
    }

    void applyFilterAndSort()
    {
        filtered_.clear();
        std::string q = Lower(search_);
        int activeCatId = (catPos_ >= 0 && catPos_ < (int)cats_.size()) ? cats_[catPos_].id : -1;
        for (int i = 0; i < (int)items_.size(); i++)
        {
            const auto& it = items_[i];
            if (activeCatId >= 0 && it.categoryId != activeCatId) continue;
            if (!q.empty())
            {
                if (Lower(it.title).find(q) == std::string::npos && Lower(it.authors).find(q) == std::string::npos)
                    continue;
            }
            filtered_.push_back(i);
        }
        std::sort(filtered_.begin(), filtered_.end(), [&](int a, int b) {
            const auto& A = items_[a]; const auto& B = items_[b];
            if (sort_ == SORT_DOWNLOADS) return A.downloads > B.downloads;
            if (sort_ == SORT_RATING)    return A.ratingAvg > B.ratingAvg;
            if (sort_ == SORT_TITLE)     return Lower(A.title) < Lower(B.title);
            return A.lastUpdate > B.lastUpdate;
        });
    }

    void cycleCategory()
    {
        if (cats_.empty()) { catPos_ = -1; return; }
        catPos_++;
        if (catPos_ >= (int)cats_.size()) catPos_ = -1;
        applyFilterAndSort();
    }
    void cycleSort()
    {
        sort_ = (SortMode)(((int)sort_ + 1) % 4);
        applyFilterAndSort();
    }
    bool isSelectedTerrain() const
    {
        if (selectedItemIdx_ < 0 || selectedItemIdx_ >= (int)items_.size()) return false;
        int cid = items_[selectedItemIdx_].categoryId;
        for (const auto& c : cats_)
            if (c.id == cid)
            {
                std::string lc = Lower(c.title);
                return lc.find("terrain") != std::string::npos || lc.find("map") != std::string::npos;
            }
        return false;
    }

    bool loaded() const { return !items_.empty(); }
    bool busy() const { return busyList_.load() || busyDetail_.load() || busyDl_.load(); }
    bool downloading() const { return busyDl_.load(); }
    bool inDetail() const { return selectedItemIdx_ >= 0 && selectedItemIdx_ < (int)items_.size(); }
    void closeDetail() { if (!busyDl_.load() && !busyDetail_.load()) { selectedItemIdx_ = -1; files_.clear(); } }

    std::string categoryLabel() const
    {
        if (catPos_ < 0 || catPos_ >= (int)cats_.size()) return "CAT: ALL";
        return "CAT: " + cats_[catPos_].title;
    }
    const char* sortLabel() const
    {
        return sort_ == SORT_DOWNLOADS ? "SORT: DL" : (sort_ == SORT_RATING ? "SORT: RATE" : (sort_ == SORT_TITLE ? "SORT: A-Z" : "SORT: NEW"));
    }

    std::string search_;
    std::string status_ = "Tap REFRESH to browse RoR repository";
    std::vector<RepoItem> items_;
    std::vector<Category> cats_;
    std::vector<int> filtered_;
    std::vector<RepoFile> files_;
    int selectedItemIdx_ = -1;
    int catPos_ = -1;
    SortMode sort_ = SORT_UPDATE;

private:
    void thumbWorker()
    {
        while (!thumbStop_.load())
        {
            std::pair<int, std::string> job{0, ""};
            {
                std::lock_guard<std::mutex> lk(thumbMtx_);
                if (thumbQueue_.empty()) { thumbRunning_.store(false); return; }
                job = std::move(thumbQueue_.front());
                thumbQueue_.pop_front();
                thumbDoneIds_[job.first] = true;
            }
            std::string cachePath;
            if (!thumbDir_.empty())
            {
                mkdir(thumbDir_.c_str(), 0777);
                cachePath = thumbDir_ + "/t_" + std::to_string(job.first) + ".bin";
                std::ifstream cf(cachePath, std::ios::binary);
                if (cf)
                {
                    std::stringstream ss; ss << cf.rdbuf();
                    std::string b = ss.str();
                    if (!b.empty())
                    {
                        std::lock_guard<std::mutex> lk(thumbMtx_);
                        thumbReady_.push_back({job.first, std::move(b)});
                        continue;
                    }
                }
            }
            if (cachePath.empty()) continue;
            std::string tmpPath = cachePath + ".tmp";
            std::string err;
            if (PlatformHttpDownload(job.second, tmpPath, err))
            {
                std::rename(tmpPath.c_str(), cachePath.c_str());
                std::ifstream cf(cachePath, std::ios::binary);
                if (cf)
                {
                    std::stringstream ss; ss << cf.rdbuf();
                    std::string b = ss.str();
                    if (!b.empty())
                    {
                        std::lock_guard<std::mutex> lk(thumbMtx_);
                        thumbReady_.push_back({job.first, std::move(b)});
                    }
                }
            }
        }
        thumbRunning_.store(false);
    }

    std::string thumbDir_, pendingDetailDesc_;
    std::mutex thumbMtx_;
    std::atomic<bool> thumbRunning_{false}, thumbStop_{false};
    std::thread thumbThread_;
    std::deque<std::pair<int, std::string>> thumbQueue_;
    std::deque<std::pair<int, std::string>> thumbReady_;
    std::map<int, bool> thumbDoneIds_;

    std::mutex mtx_;
    std::atomic<bool> busyList_{false}, listDone_{false};
    std::atomic<bool> busyDetail_{false}, detailDone_{false};
    std::atomic<bool> busyDl_{false}, dlDone_{false};
    std::thread listThread_, detailThread_, dlThread_;
    std::unique_ptr<std::vector<RepoItem>> pendingItems_;
    std::unique_ptr<std::vector<Category>> pendingCats_;
    bool pendingListOk_ = false; std::string pendingListErr_;
    std::unique_ptr<std::vector<RepoFile>> pendingFiles_;
    bool pendingDetailOk_ = false; std::string pendingDetailErr_;
    bool pendingDlOk_ = false; std::string pendingDlErr_;
    int dlFileIdx_ = -1; std::string dlName_;
};

} // namespace repo
