// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPONENTS_RAMOSUS_SHIELDS_RENDERER_SHIELDS_FRAME_H_
#define COMPONENTS_RAMOSUS_SHIELDS_RENDERER_SHIELDS_FRAME_H_

#include <set>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "components/ramosus_shields/mojom/shields.mojom.h"
#include "content/public/renderer/render_frame_observer.h"
#include "content/public/renderer/render_frame_observer_tracker.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace ramosus_shields {

// Shields' cosmetic filtering in one frame. The browser sends the rules for
// the document about to commit; at document start (once its root element
// exists, before any of its scripts run: ContentRendererClient::
// RunScriptsAtDocumentStart, where scripts may run, unlike in
// DidCreateDocumentElement) the scriptlets run in the page and the site's
// hiding rules go in as a user stylesheet (it outranks the page's own
// `!important`). Generic rules follow from the classes and ids the page
// actually uses, surveyed when it has loaded and a few times after.
// Owns itself; goes with the frame.
class ShieldsFrame : public content::RenderFrameObserver,
                     public content::RenderFrameObserverTracker<ShieldsFrame>,
                     public mojom::ShieldsAgent {
 public:
  // From ChromeContentRendererClient::RunScriptsAtDocumentStart.
  static void RunScriptsAtDocumentStart(content::RenderFrame* render_frame);

  explicit ShieldsFrame(content::RenderFrame* render_frame);
  ShieldsFrame(const ShieldsFrame&) = delete;
  ShieldsFrame& operator=(const ShieldsFrame&) = delete;
  ~ShieldsFrame() override;

  // mojom::ShieldsAgent:
  void SetPageRules(mojom::PageRulesPtr rules,
                    mojo::PendingRemote<mojom::ShieldsHost> host) override;

  // content::RenderFrameObserver:
  void DidDispatchDOMContentLoadedEvent() override;
  void DidFinishLoad() override;
  void OnDestruct() override;

 private:
  void Bind(mojo::PendingAssociatedReceiver<mojom::ShieldsAgent> receiver);
  void DocumentStart();
  void HideSelectors(const std::vector<std::string>& selectors);
  void SurveyClassesAndIds();
  void ScheduleSurvey();
  void OnGenericSelectors(const std::vector<std::string>& selectors);

  mojo::AssociatedReceiver<mojom::ShieldsAgent> receiver_{this};
  // The rules for the document about to commit, and for the current one.
  mojom::PageRulesPtr pending_;
  mojom::PageRulesPtr active_;
  mojo::Remote<mojom::ShieldsHost> pending_host_;
  mojo::Remote<mojom::ShieldsHost> host_;
  std::set<std::string> seen_classes_;
  std::set<std::string> seen_ids_;
  std::set<std::string> hidden_;
  int surveys_ = 0;
  base::OneShotTimer survey_timer_;
  base::WeakPtrFactory<ShieldsFrame> weak_factory_{this};
};

}  // namespace ramosus_shields

#endif  // COMPONENTS_RAMOSUS_SHIELDS_RENDERER_SHIELDS_FRAME_H_
