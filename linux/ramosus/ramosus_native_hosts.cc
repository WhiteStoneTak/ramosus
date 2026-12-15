// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_native_hosts.h"

#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/path_service.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/common/chrome_paths.h"

namespace mori {
namespace {

constexpr char kICloudHost[] = "com.apple.passwordmanager";
constexpr char kICloudHelper[] =
    "/System/Cryptexes/App/System/Library/CoreServices/"
    "PasswordManagerBrowserExtensionHelper.app/Contents/MacOS/"
    "PasswordManagerBrowserExtensionHelper";
constexpr char kICloudExtension[] =
    "chrome-extension://pejdijmoenmkgeppbflobdenhhabjlaj/";

void WriteHosts(base::FilePath hosts_dir) {
  const base::FilePath helper(kICloudHelper);
  const base::FilePath manifest =
      hosts_dir.AppendASCII(std::string(kICloudHost) + ".json");
  if (!base::PathExists(helper) || base::PathExists(manifest)) {
    return;
  }
  base::DictValue value;
  value.Set("name", kICloudHost);
  value.Set("description", "PasswordManagerBrowserExtensionHelper");
  value.Set("path", kICloudHelper);
  value.Set("type", "stdio");
  value.Set("allowed_origins", base::ListValue().Append(kICloudExtension));
  std::optional<std::string> json = base::WriteJsonWithOptions(
      value, base::JSONWriter::OPTIONS_PRETTY_PRINT);
  if (!json || !base::CreateDirectory(hosts_dir)) {
    return;
  }
  base::WriteFile(manifest, *json);
}

}  // namespace

void EnsureNativeMessagingHosts() {
#if BUILDFLAG(IS_MAC)
  static bool done = false;
  if (done) {
    return;
  }
  done = true;
  base::FilePath hosts_dir;
  if (!base::PathService::Get(chrome::DIR_USER_NATIVE_MESSAGING, &hosts_dir)) {
    return;
  }
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&WriteHosts, hosts_dir));
#endif
}

}  // namespace mori
