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

// updater.h — проверка и установка обновлений APK из GitHub Releases (RoRAndroid/RoR-Android).
#pragma once

#include "repo_client.h"
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

#ifndef APP_VER_CODE
#define APP_VER_CODE 1001
#endif
#ifndef APP_VER_NAME
#define APP_VER_NAME "0.1001"
#endif

std::string PlatformUpdateCacheDir();
std::string PlatformInstallApk(const std::string& path);

namespace upd {

static constexpr const char* kReleasesUrl = "https://api.github.com/repos/RoRAndroid/RoR-Android/releases?per_page=6";

inline int ParseVerCodeFromStr(const std::string& s)
{
    for (size_t i = 0; i + 2 < s.size(); i++)
    {
        if (s[i] == '0' && s[i + 1] == '.' && std::isdigit((unsigned char)s[i + 2]))
        {
            size_t j = i + 2;
            while (j < s.size() && std::isdigit((unsigned char)s[j])) j++;
            if (j - (i + 2) >= 4)
            {
                int v = std::atoi(s.substr(i + 2, j - (i + 2)).c_str());
                if (v >= 1000) return v;
            }
        }
    }
    return 0;
}

class AppUpdater
{
public:
    enum State { ST_IDLE = 0, ST_CHECKING, ST_UP_TO_DATE, ST_AVAILABLE, ST_DOWNLOADING, ST_READY, ST_ERROR };

    ~AppUpdater() { join(); }
    void join()
    {
        if (chkThread_.joinable()) chkThread_.join();
        if (dlThread_.joinable()) dlThread_.join();
    }

    void checkNow()
    {
        State cur = state_.load();
        if (cur == ST_CHECKING || cur == ST_DOWNLOADING) return;
        if (chkThread_.joinable()) chkThread_.join();
        chkDone_.store(false);
        state_.store(ST_CHECKING);
        chkThread_ = std::thread([this]() {
            std::string body, err;
            bool ok = PlatformHttpGet(kReleasesUrl, body, err);
            int bestCode = 0;
            std::string bestVer, bestUrl, bestApkName;
            if (ok)
            {
                repo::JsonVal arr;
                if (!repo::json::Parse(body, arr) || arr.type != repo::JsonVal::J_ARR)
                {
                    ok = false; err = "Bad GitHub JSON";
                }
                else
                {
                    for (const auto& rel : arr.arr)
                    {
                        if (rel.type != repo::JsonVal::J_OBJ) continue;
                        const auto* dr = rel.get("draft");
                        if (dr && dr->type == repo::JsonVal::J_BOOL && dr->bval) continue;
                        const auto* assets = rel.get("assets");
                        if (!assets || assets->type != repo::JsonVal::J_ARR) continue;
                        std::string rUrl, rApk;
                        int rCode = 0;
                        for (const auto& a : assets->arr)
                        {
                            std::string aname = a.str("name");
                            std::string aurl  = a.str("browser_download_url");
                            if (aname.size() >= 4 && aname.compare(aname.size() - 4, 4, ".apk") == 0 && !aurl.empty())
                            {
                                rUrl = aurl; rApk = aname;
                                int c = ParseVerCodeFromStr(aname);
                                if (c > rCode) rCode = c;
                                break;
                            }
                        }
                        if (rUrl.empty()) continue;
                        for (const std::string& cand : {rel.str("name"), rel.str("tag_name"), rel.str("body")})
                        {
                            int c = ParseVerCodeFromStr(cand);
                            if (c > rCode) rCode = c;
                        }
                        if (rCode > bestCode || (bestUrl.empty() && !rUrl.empty()))
                        {
                            bestCode = rCode; bestUrl = rUrl; bestApkName = rApk;
                            if (rCode >= 1000)
                            {
                                char vb[32]; std::snprintf(vb, sizeof(vb), "0.%d", rCode);
                                bestVer = vb;
                            }
                            else bestVer = rel.str("tag_name");
                        }
                    }
                }
            }
            if (!ok || bestUrl.empty() || bestCode == 0)
            {
                std::string html, herr;
                if (PlatformHttpGet("https://github.com/RoRAndroid/RoR-Android/releases/tag/latest", html, herr))
                {
                    int hc = ParseVerCodeFromStr(html);
                    if (hc == 0) {
                        std::string exHtml, exErr;
                        if (PlatformHttpGet("https://github.com/RoRAndroid/RoR-Android/releases/expanded_assets/latest", exHtml, exErr))
                            hc = ParseVerCodeFromStr(exHtml);
                    }
                    if (hc > bestCode || bestUrl.empty()) {
                        ok = true; err.clear();
                        bestCode = std::max(bestCode, hc);
                        bestUrl = "https://github.com/RoRAndroid/RoR-Android/releases/download/latest/ror-android.apk";
                        bestApkName = "ror-android.apk";
                        if (bestCode >= 1000) { char vb[32]; std::snprintf(vb, sizeof(vb), "0.%d", bestCode); bestVer = vb; }
                        else bestVer = "latest";
                    }
                }
            }
            {
                std::lock_guard<std::mutex> lk(mtx_);
                pendOk_ = ok; pendErr_ = err;
                pendCode_ = bestCode; pendVer_ = bestVer; pendUrl_ = bestUrl; pendApkName_ = bestApkName;
            }
            chkDone_.store(true, std::memory_order_release);
        });
    }

    void startDownload()
    {
        if (state_.load() != ST_AVAILABLE && state_.load() != ST_ERROR) return;
        std::string url = dlUrl_;
        if (url.empty()) return;
        std::string dir = PlatformUpdateCacheDir();
        if (dir.empty()) { msg_ = "No cache dir"; state_.store(ST_ERROR); return; }
        std::string dest = dir + "/ror-android-update.apk";
        if (dlThread_.joinable()) dlThread_.join();
        dlDone_.store(false);
        state_.store(ST_DOWNLOADING);
        apkPath_ = dest;
        dlThread_ = std::thread([this, url, dest]() {
            std::string err;
            bool ok = PlatformHttpDownload(url, dest, err);
            {
                std::lock_guard<std::mutex> lk(mtx_);
                dlOk_ = ok; dlErr_ = err;
            }
            dlDone_.store(true, std::memory_order_release);
        });
    }

    void poll()
    {
        if (state_.load() == ST_CHECKING && chkDone_.load(std::memory_order_acquire))
        {
            if (chkThread_.joinable()) chkThread_.join();
            chkDone_.store(false);
            std::lock_guard<std::mutex> lk(mtx_);
            if (!pendOk_) { state_.store(ST_ERROR); msg_ = pendErr_; }
            else if (pendUrl_.empty()) { state_.store(ST_UP_TO_DATE); msg_ = "No APK in releases"; }
            else if (pendCode_ > APP_VER_CODE)
            {
                remoteCode_ = pendCode_; remoteVer_ = pendVer_; dlUrl_ = pendUrl_;
                state_.store(ST_AVAILABLE);
                msg_ = "Update available: v" + remoteVer_;
            }
            else
            {
                remoteCode_ = pendCode_; remoteVer_ = pendVer_;
                state_.store(ST_UP_TO_DATE);
                msg_ = std::string("Up to date (v") + APP_VER_NAME + ")";
            }
        }
        if (state_.load() == ST_DOWNLOADING && dlDone_.load(std::memory_order_acquire))
        {
            if (dlThread_.joinable()) dlThread_.join();
            dlDone_.store(false);
            std::lock_guard<std::mutex> lk(mtx_);
            if (dlOk_)
            {
                state_.store(ST_READY);
                msg_ = "Ready to install v" + remoteVer_;
                std::string r = PlatformInstallApk(apkPath_);
                if (r == "PERM") msg_ = "Allow Unknown Sources, then tap INSTALL";
                else if (r.rfind("ERR:", 0) == 0) msg_ = r;
            }
            else
            {
                state_.store(ST_ERROR);
                msg_ = "Download failed: " + dlErr_;
            }
        }
    }

    void installReady()
    {
        if (apkPath_.empty()) return;
        std::string r = PlatformInstallApk(apkPath_);
        if (r == "PERM") msg_ = "Allow Unknown Sources, then tap INSTALL";
        else if (r.rfind("ERR:", 0) == 0) msg_ = r;
    }

    State state() const { return state_.load(); }
    const std::string& remoteVer() const { return remoteVer_; }
    const std::string& msg() const { return msg_; }

private:
    std::atomic<State> state_{ST_IDLE};
    std::atomic<bool> chkDone_{false}, dlDone_{false};
    std::thread chkThread_, dlThread_;
    std::mutex mtx_;
    bool pendOk_ = false, dlOk_ = false;
    int pendCode_ = 0, remoteCode_ = 0;
    std::string pendErr_, pendVer_, pendUrl_, pendApkName_, dlErr_;
    std::string remoteVer_, dlUrl_, apkPath_, msg_;
};

} // namespace upd
