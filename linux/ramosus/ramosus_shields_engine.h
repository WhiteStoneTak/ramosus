// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The process's one Shields engine: loaded off the UI thread from the cached
// compiled engine, or compiled from the filter lists when the cache is
// missing or stale, then shared by every profile.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_ENGINE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_ENGINE_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/sequence_checker.h"
#include "base/synchronization/lock.h"
#include "base/task/sequenced_task_runner.h"
#include "base/thread_annotations.h"

namespace mori::shields {

struct RequestInfo {
  std::string url;
  std::string hostname;
  std::string source_hostname;
  std::string type;
  bool third_party = false;
  std::string method;
};

struct Verdict {
  bool block = false;
  // A data: URL to answer with instead (a $redirect resource), or empty.
  std::string redirect;
  // The URL with tracking parameters removed, or empty.
  std::string rewritten_url;
};

struct PageResources {
  std::vector<std::string> hide_selectors;
  std::vector<std::string> procedural_actions;
  std::vector<std::string> exceptions;
  std::string injected_script;
  bool generichide = false;
};


// Thread-safe: checks take a lock for the microseconds a match needs; a new
// engine is built outside it and swapped in.
class ShieldsEngine {
 public:
  static ShieldsEngine& Get();

  // Loads the engine once (later calls do nothing). Until it is loaded every
  // request is allowed and pages get no cosmetic rules.
  void Start();
  bool ready() const;

  // Runs `check` on the engine's own sequence and replies on the calling one.
  void Check(RequestInfo request, base::OnceCallback<void(Verdict)> reply);
  // Synchronous, for the page's own rules at navigation commit.
  PageResources ResourcesFor(const std::string& url);
  std::vector<std::string> GenericSelectors(
      const std::vector<std::string>& classes,
      const std::vector<std::string>& ids,
      const std::vector<std::string>& exceptions);

  // Where the lists come from: the newer of the lists downloaded into the
  // user data directory (when complete) and the snapshot shipped in the app.
  static std::optional<base::FilePath> ListsDirectory();
  static base::FilePath UserListsDirectory();
  static base::FilePath ShippedListsDirectory();

  // Loads the lists again (after an update), replacing the engine when done.
  void Reload();
  // A newly installed list set ran fine: stop counting its start-ups.
  // Blocking; on runner().
  static void ConfirmLists();
  // The loaded lists' version (their manifest's), or empty.
  std::string lists_version() const;
  // The engine's sequence, for the updater's file work (so it never moves
  // lists while they load).
  scoped_refptr<base::SequencedTaskRunner> runner() const { return runner_; }

 private:
  friend class base::NoDestructor<ShieldsEngine>;
  ShieldsEngine();
  ~ShieldsEngine();

  struct Loaded;
  static std::unique_ptr<Loaded> Load();
  void Install(std::unique_ptr<Loaded> loaded);
  Verdict CheckNow(const RequestInfo& request);

  scoped_refptr<base::SequencedTaskRunner> runner_;
  mutable base::Lock lock_;
  std::unique_ptr<Loaded> engine_ GUARDED_BY(lock_);
  bool started_ = false;
};

}  // namespace mori::shields

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_ENGINE_H_
