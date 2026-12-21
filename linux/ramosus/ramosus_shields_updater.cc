// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_shields_updater.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_engine.h"
#include "crypto/sha2.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/rust/ramosus_shields/ffi/src/lib.rs.h"
#include "url/gurl.h"

namespace mori {

namespace {

using shields::ShieldsEngine;

constexpr base::TimeDelta kFirstCheckDelay = base::Minutes(2);
// For tests (mac/tests/shields/shields_check.py): seconds before the first
// check instead.
constexpr char kFirstCheckSwitch[] = "ramosus-shields-first-check";
constexpr base::TimeDelta kCheckInterval = base::Hours(24);
constexpr base::TimeDelta kRequestTimeout = base::Minutes(2);
constexpr char kLastCheckName[] = "last_check";

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("ramosus_shields_lists", R"(
      semantics {
        sender: "Ramosus Shields"
        description:
          "Downloads the public filter lists Shields blocks ads and trackers "
          "with (uBlock Origin's lists, EasyList, EasyPrivacy, URLhaus) so "
          "they stay current."
        trigger: "Once a day while Shields is on."
        data: "None: plain GET requests for public files, without cookies."
        destination: OTHER
        destination_other:
          "The lists' publishers: ublockorigin.github.io, easylist.to, "
          "malware-filter.gitlab.io."
      }
      policy {
        cookies_allowed: NO
        setting: "Settings > Privacy > Shields > Block ads and trackers."
        policy_exception_justification: "Public data, no user data sent."
      })");

struct ListSource {
  std::string id;
  std::string title;
  std::string url;
  std::string file;
  std::string license;
  bool trusted = false;
  size_t rules = 0;
  bool includes = false;
  std::string etag;
  std::string last_modified;
};

struct Plan {
  base::FilePath from;
  std::vector<ListSource> lists;
  bool due = false;
};

struct Fetched {
  ListSource source;
  // Set when the list changed and passed its checks.
  std::optional<std::string> text;
};

base::FilePath DataDir() {
  return ShieldsEngine::UserListsDirectory().DirName();
}

std::string IsoNow() {
  base::Time::Exploded t;
  base::Time::Now().UTCExplode(&t);
  return base::StringPrintf("%04d-%02d-%02dT%02d:%02d:%02dZ", t.year, t.month,
                            t.day_of_month, t.hour, t.minute, t.second);
}

// On the engine's sequence: the lists to refresh, and whether a day has
// passed since the last check.
Plan ReadPlan() {
  Plan plan;
  const std::optional<base::FilePath> dir = ShieldsEngine::ListsDirectory();
  if (!dir || DataDir().empty()) {
    return plan;
  }
  std::string text;
  if (!base::ReadFileToStringWithMaxSize(dir->AppendASCII("shields.json"),
                                         &text, 1024 * 1024)) {
    return plan;
  }
  std::optional<base::DictValue> manifest =
      base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  if (!manifest || !manifest->FindList("lists")) {
    return plan;
  }
  plan.from = *dir;
  for (const base::Value& value : *manifest->FindList("lists")) {
    if (!value.is_dict()) {
      continue;
    }
    const base::DictValue& entry = value.GetDict();
    ListSource source;
    auto str = [&](const char* key) {
      const std::string* s = entry.FindString(key);
      return s ? *s : std::string();
    };
    source.id = str("id");
    source.title = str("title");
    source.url = str("url");
    source.file = str("file");
    source.license = str("license");
    source.etag = str("etag");
    source.last_modified = str("last_modified");
    source.trusted = entry.FindBool("trusted").value_or(false);
    source.includes = entry.FindBool("includes").value_or(false);
    source.rules = static_cast<size_t>(entry.FindInt("rules").value_or(0));
    if (source.file.empty() || source.file.find('/') != std::string::npos ||
        !GURL(source.url).SchemeIs("https")) {
      continue;
    }
    plan.lists.push_back(std::move(source));
  }
  std::string last;
  double seconds = 0;
  plan.due = !base::ReadFileToStringWithMaxSize(
                 DataDir().AppendASCII(kLastCheckName), &last, 64) ||
             !base::StringToDouble(last, &seconds) ||
             base::Time::Now() - base::Time::FromSecondsSinceUnixEpoch(seconds) >=
                 kCheckInterval;
  return plan;
}

void WriteLastCheck() {
  base::CreateDirectory(DataDir());
  base::ImportantFileWriter::WriteFileAtomically(
      DataDir().AppendASCII(kLastCheckName),
      base::NumberToString(base::Time::Now().InSecondsFSinceUnixEpoch()));
}

// Still blocks a known ad and passes the page's own script.
bool Sane(const ramosus_shields::Engine& engine) {
  return engine
             .check("https://securepubads.g.doubleclick.net/tag/js/gpt.js",
                    "securepubads.g.doubleclick.net", "news.example", "script",
                    true, "GET")
             .block &&
         !engine
              .check("https://news.example/assets/app.js", "news.example",
                     "news.example", "script", false, "GET")
              .block;
}

// On the engine's sequence: stages the new set beside the current one,
// proves it, and swaps it in. True when a new set is installed.
bool StageAndInstall(const base::FilePath& from, std::vector<Fetched> fetched) {
  WriteLastCheck();
  bool changed = false;
  for (const Fetched& f : fetched) {
    changed |= f.text.has_value();
  }
  if (!changed) {
    return false;
  }
  const base::FilePath data = DataDir();
  const base::FilePath staged = data.Append(FILE_PATH_LITERAL("lists.new"));
  base::DeletePathRecursively(staged);
  if (!base::CreateDirectory(staged)) {
    return false;
  }
  base::ListValue entries;
  std::vector<ramosus_shields::FilterList> lists;
  for (Fetched& f : fetched) {
    std::string text;
    if (f.text) {
      text = std::move(*f.text);
    } else if (!base::ReadFileToStringWithMaxSize(
                   from.AppendASCII(f.source.file), &text,
                   shields::kMaxListBytes)) {
      continue;
    }
    if (!base::WriteFile(staged.AppendASCII(f.source.file), text)) {
      base::DeletePathRecursively(staged);
      return false;
    }
    base::DictValue entry;
    entry.Set("id", f.source.id);
    entry.Set("title", f.source.title);
    entry.Set("file", f.source.file);
    entry.Set("trusted", f.source.trusted);
    entry.Set("url", f.source.url);
    entry.Set("license", f.source.license);
    entry.Set("rules", static_cast<int>(shields::RuleCount(text)));
    entry.Set("sha256",
              base::HexEncodeLower(crypto::SHA256Hash(base::as_byte_span(text))));
    if (f.source.includes) {
      entry.Set("includes", true);
    }
    if (!f.source.etag.empty()) {
      entry.Set("etag", f.source.etag);
    }
    if (!f.source.last_modified.empty()) {
      entry.Set("last_modified", f.source.last_modified);
    }
    entries.Append(std::move(entry));
    lists.push_back(
        ramosus_shields::FilterList{rust::String::lossy(text), f.source.trusted});
  }
  auto engine = ramosus_shields::new_engine(
      rust::Slice<const ramosus_shields::FilterList>(lists.data(), lists.size()));
  if (!Sane(*engine)) {
    LOG(WARNING) << "Shields: downloaded lists failed the sanity check; "
                    "keeping the current ones.";
    base::DeletePathRecursively(staged);
    return false;
  }
  base::DictValue manifest;
  manifest.Set("version", IsoNow());
  manifest.Set("lists", std::move(entries));
  manifest.Set("resources", "resources.json");
  std::optional<std::string> json = base::WriteJsonWithOptions(
      manifest, base::JSONWriter::OPTIONS_PRETTY_PRINT);
  // The manifest last: a staged set with one is complete.
  if (!json || !base::WriteFile(staged.AppendASCII("shields.json"), *json)) {
    base::DeletePathRecursively(staged);
    return false;
  }
  const base::FilePath lists_dir = ShieldsEngine::UserListsDirectory();
  const base::FilePath previous = data.Append(FILE_PATH_LITERAL("lists.prev"));
  base::DeletePathRecursively(previous);
  if (base::PathExists(lists_dir) && !base::Move(lists_dir, previous)) {
    base::DeletePathRecursively(staged);
    return false;
  }
  if (!base::Move(staged, lists_dir)) {
    base::Move(previous, lists_dir);
    return false;
  }
  base::WriteFile(lists_dir.AppendASCII("trial"), "0");
  return true;
}

class Updater {
 public:
  static Updater& Get() {
    static base::NoDestructor<Updater> updater;
    return *updater;
  }

  void Start() {
    if (started_) {
      return;
    }
    started_ = true;
    base::TimeDelta delay = kFirstCheckDelay;
    int seconds = 0;
    if (base::StringToInt(base::CommandLine::ForCurrentProcess()
                              ->GetSwitchValueASCII(kFirstCheckSwitch),
                          &seconds) &&
        seconds >= 0) {
      delay = base::Seconds(seconds);
    }
    timer_.Start(FROM_HERE, delay,
                 base::BindOnce(&Updater::Check, base::Unretained(this)));
  }

 private:
  friend class base::NoDestructor<Updater>;
  Updater() = default;

  void ScheduleNext() {
    timer_.Start(FROM_HERE, kCheckInterval,
                 base::BindOnce(&Updater::Check, base::Unretained(this)));
  }

  void Check() {
    ShieldsEngine::Get().runner()->PostTaskAndReplyWithResult(
        FROM_HERE, base::BindOnce(&ReadPlan),
        base::BindOnce(&Updater::OnPlan, weak_factory_.GetWeakPtr()));
  }

  void OnPlan(Plan plan) {
    if (!plan.due || plan.lists.empty()) {
      ScheduleNext();
      return;
    }
    from_ = plan.from;
    pending_ = std::move(plan.lists);
    fetched_.clear();
    FetchNext();
  }

  void FetchNext() {
    if (fetched_.size() == pending_.size()) {
      ShieldsEngine::Get().runner()->PostTaskAndReplyWithResult(
          FROM_HERE, base::BindOnce(&StageAndInstall, from_, std::move(fetched_)),
          base::BindOnce(&Updater::OnInstalled, weak_factory_.GetWeakPtr()));
      return;
    }
    const ListSource& source = pending_[fetched_.size()];
    Fetch(GURL(source.url), !source.includes,
          base::BindOnce(&Updater::OnList, weak_factory_.GetWeakPtr()));
  }

  using FetchCallback =
      base::OnceCallback<void(int status, std::optional<std::string> body,
                              std::string etag, std::string last_modified)>;

  void Fetch(const GURL& url, bool conditional, FetchCallback callback) {
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = url;
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    if (conditional) {
      const ListSource& source = pending_[fetched_.size()];
      if (!source.etag.empty()) {
        request->headers.SetHeader("If-None-Match", source.etag);
      }
      if (!source.last_modified.empty()) {
        request->headers.SetHeader("If-Modified-Since", source.last_modified);
      }
    }
    loader_ = network::SimpleURLLoader::Create(std::move(request),
                                               kTrafficAnnotation);
    loader_->SetAllowHttpErrorResults(true);
    loader_->SetTimeoutDuration(kRequestTimeout);
    loader_->DownloadToString(
        g_browser_process->shared_url_loader_factory().get(),
        base::BindOnce(
            [](network::SimpleURLLoader* loader, FetchCallback callback,
               std::optional<std::string> body) {
              int status = 0;
              std::string etag;
              std::string last_modified;
              if (loader->ResponseInfo() && loader->ResponseInfo()->headers) {
                const auto& headers = loader->ResponseInfo()->headers;
                status = headers->response_code();
                etag = headers->GetNormalizedHeader("ETag").value_or("");
                last_modified =
                    headers->GetNormalizedHeader("Last-Modified").value_or("");
              }
              std::move(callback).Run(status, std::move(body), etag,
                                      last_modified);
            },
            loader_.get(), std::move(callback)),
        shields::kMaxListBytes);
  }

  void OnList(int status,
              std::optional<std::string> body,
              std::string etag,
              std::string last_modified) {
    Fetched f;
    f.source = pending_[fetched_.size()];
    if (status == 304 || status != 200 || !body) {
      if (status != 304) {
        LOG(WARNING) << "Shields: " << f.source.id << ": HTTP " << status
                     << "; keeping the current list.";
      }
      fetched_.push_back(std::move(f));
      FetchNext();
      return;
    }
    f.source.etag = etag;
    f.source.last_modified = last_modified;
    parts_ = shields::ListIncludes(*body);
    f.source.includes = !parts_.empty();
    part_texts_.clear();
    current_ = std::move(f);
    main_text_ = std::move(*body);
    FetchPart();
  }

  void FetchPart() {
    const GURL base(current_.source.url);
    if (part_texts_.size() == parts_.size()) {
      FinishList();
      return;
    }
    const GURL part = base.Resolve(parts_[part_texts_.size()]);
    // Parts come from the list's own host, over HTTPS.
    if (!part.is_valid() || !part.SchemeIs("https") ||
        part.host() != base.host()) {
      part_failed_ = true;
      FinishList();
      return;
    }
    Fetch(part, /*conditional=*/false,
          base::BindOnce(&Updater::OnPart, weak_factory_.GetWeakPtr()));
  }

  void OnPart(int status,
              std::optional<std::string> body,
              std::string etag,
              std::string last_modified) {
    if (status != 200 || !body) {
      part_failed_ = true;
      FinishList();
      return;
    }
    part_texts_.push_back(std::move(*body));
    FetchPart();
  }

  void FinishList() {
    Fetched f = std::move(current_);
    if (!part_failed_) {
      std::string text = shields::InlineIncludes(main_text_, part_texts_);
      if (std::optional<std::string> error =
              shields::CheckDownloadedList(text, f.source.rules)) {
        LOG(WARNING) << "Shields: " << f.source.id << ": " << *error
                     << "; keeping the current list.";
      } else {
        f.text = std::move(text);
      }
    } else {
      LOG(WARNING) << "Shields: " << f.source.id
                   << ": a part did not download; keeping the current list.";
    }
    if (!f.text) {
      // Keep the old validators: the list did not change here.
      f.source = pending_[fetched_.size()];
    }
    part_failed_ = false;
    main_text_.clear();
    part_texts_.clear();
    fetched_.push_back(std::move(f));
    FetchNext();
  }

  void OnInstalled(bool installed) {
    loader_.reset();
    if (installed) {
      VLOG(1) << "Shields: new lists installed.";
      ShieldsEngine::Get().Reload();
    }
    ScheduleNext();
  }

  bool started_ = false;
  base::OneShotTimer timer_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::FilePath from_;
  std::vector<ListSource> pending_;
  std::vector<Fetched> fetched_;
  Fetched current_;
  std::string main_text_;
  std::vector<std::string> parts_;
  std::vector<std::string> part_texts_;
  bool part_failed_ = false;
  base::WeakPtrFactory<Updater> weak_factory_{this};
};

}  // namespace

void StartShieldsListUpdates() {
  Updater::Get().Start();
}

}  // namespace mori
