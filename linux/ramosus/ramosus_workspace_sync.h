// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_SYNC_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_SYNC_H_

#include <memory>
#include <vector>

class Profile;

namespace mori {

class SyncSource;

// Workspace Sync (docs/ramosus/NEXT_GEN_SPEC.md 10.1): Spaces, Activities,
// paths, Activity and Later pages, Scenes (and, if chosen, Evidence) as Mori
// Sync collections. Only with the RamosusWorkspaceSync feature, the
// workspace on and Settings → Sync → "Sync Activities, Later and Scenes".
bool WorkspaceSyncOn(Profile* profile);
// Adds the ws_* sources (called by CreateSyncSources).
void AddWorkspaceSyncSources(Profile* profile,
                             std::vector<std::unique_ptr<SyncSource>>& sources);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_SYNC_H_
