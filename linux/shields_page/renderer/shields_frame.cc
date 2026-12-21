// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/ramosus_shields/renderer/shields_frame.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_registry.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_element.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "url/gurl.h"

namespace ramosus_shields {

namespace {

// Selectors per stylesheet rule: one bad selector drops only its own group.
constexpr size_t kSelectorsPerRule = 32;
// New classes and ids sent per survey; a page with more is surveyed again.
constexpr size_t kMaxNewPerSurvey = 4000;
// Surveys after the page has loaded, for content that arrives later.
constexpr base::TimeDelta kSurveyDelays[] = {base::Seconds(1), base::Seconds(3),
                                             base::Seconds(8)};

bool SameDocument(const GURL& a, const GURL& b) {
  GURL::Replacements no_ref;
  no_ref.ClearRef();
  return a.ReplaceComponents(no_ref) == b.ReplaceComponents(no_ref);
}

}  // namespace

ShieldsFrame::ShieldsFrame(content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame),
      content::RenderFrameObserverTracker<ShieldsFrame>(render_frame) {
  render_frame->GetAssociatedInterfaceRegistry()
      ->AddInterface<mojom::ShieldsAgent>(base::BindRepeating(
          &ShieldsFrame::Bind, weak_factory_.GetWeakPtr()));
}

ShieldsFrame::~ShieldsFrame() = default;

void ShieldsFrame::Bind(
    mojo::PendingAssociatedReceiver<mojom::ShieldsAgent> receiver) {
  receiver_.reset();
  receiver_.Bind(std::move(receiver));
}

void ShieldsFrame::SetPageRules(mojom::PageRulesPtr rules,
                                mojo::PendingRemote<mojom::ShieldsHost> host) {
  pending_ = std::move(rules);
  pending_host_.reset();
  if (host) {
    pending_host_.Bind(std::move(host));
  }
}

// static
void ShieldsFrame::RunScriptsAtDocumentStart(
    content::RenderFrame* render_frame) {
  if (ShieldsFrame* frame = Get(render_frame)) {
    frame->DocumentStart();
  }
}

void ShieldsFrame::DocumentStart() {
  survey_timer_.Stop();
  surveys_ = 0;
  seen_classes_.clear();
  seen_ids_.clear();
  hidden_.clear();
  active_.reset();
  host_.reset();
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  const GURL url = frame->GetDocument().Url();
  VLOG(1) << "Shields: document " << url.host() << ", rules "
          << (pending_ ? pending_->url.host() : std::string("none"));
  if (!pending_ || !SameDocument(pending_->url, url)) {
    pending_.reset();
    pending_host_.reset();
    return;
  }
  active_ = std::move(pending_);
  host_ = std::move(pending_host_);
  // Scriptlets first: they must run before the page's own scripts.
  if (!active_->injected_script.empty()) {
    frame->ExecuteScript(blink::WebScriptSource(
        blink::WebString::FromUtf8(active_->injected_script)));
  }
  HideSelectors(active_->hide_selectors);
}

void ShieldsFrame::HideSelectors(const std::vector<std::string>& selectors) {
  std::string css;
  size_t in_rule = 0;
  for (const std::string& selector : selectors) {
    // A selector must not close the rule or start another block.
    if (selector.empty() || selector.find_first_of("{}") != std::string::npos ||
        !hidden_.insert(selector).second) {
      continue;
    }
    css += in_rule ? "," : "";
    css += selector;
    if (++in_rule == kSelectorsPerRule) {
      css += "{display:none!important}\n";
      in_rule = 0;
    }
  }
  if (in_rule) {
    css += "{display:none!important}\n";
  }
  if (css.empty()) {
    return;
  }
  render_frame()->GetWebFrame()->GetDocument().InsertStyleSheet(
      blink::WebString::FromUtf8(css), nullptr, blink::WebCssOrigin::kUser);
}

void ShieldsFrame::DidDispatchDOMContentLoadedEvent() {
  SurveyClassesAndIds();
}

void ShieldsFrame::DidFinishLoad() {
  SurveyClassesAndIds();
  ScheduleSurvey();
}

void ShieldsFrame::ScheduleSurvey() {
  if (surveys_ >= static_cast<int>(std::size(kSurveyDelays))) {
    return;
  }
  survey_timer_.Start(FROM_HERE, kSurveyDelays[surveys_++],
                      base::BindOnce(&ShieldsFrame::SurveyClassesAndIds,
                                     weak_factory_.GetWeakPtr()));
  // The next survey is scheduled when this one runs.
}

void ShieldsFrame::SurveyClassesAndIds() {
  if (!active_ || active_->generichide || !host_.is_bound()) {
    return;
  }
  if (surveys_ > 0 && !survey_timer_.IsRunning()) {
    ScheduleSurvey();
  }
  blink::WebDocument document = render_frame()->GetWebFrame()->GetDocument();
  std::vector<std::string> classes;
  std::vector<std::string> ids;
  const blink::WebString class_name = blink::WebString::FromAscii("class");
  const blink::WebString id_name = blink::WebString::FromAscii("id");
  for (const blink::WebElement& element :
       document.QuerySelectorAll(blink::WebString::FromAscii("[id],[class]"))) {
    if (classes.size() + ids.size() >= kMaxNewPerSurvey) {
      break;
    }
    const std::string id = element.GetAttribute(id_name).Utf8();
    if (!id.empty() && seen_ids_.insert(id).second) {
      ids.push_back(id);
    }
    const std::string class_list = element.GetAttribute(class_name).Utf8();
    for (const std::string& name : base::SplitString(
             class_list, base::kWhitespaceASCII, base::TRIM_WHITESPACE,
             base::SPLIT_WANT_NONEMPTY)) {
      if (seen_classes_.insert(name).second) {
        classes.push_back(name);
      }
    }
  }
  if (classes.empty() && ids.empty()) {
    return;
  }
  host_->HiddenClassIdSelectors(
      std::move(classes), std::move(ids), active_->exceptions,
      base::BindOnce(&ShieldsFrame::OnGenericSelectors,
                     weak_factory_.GetWeakPtr()));
}

void ShieldsFrame::OnGenericSelectors(
    const std::vector<std::string>& selectors) {
  if (active_) {
    HideSelectors(selectors);
  }
}

void ShieldsFrame::OnDestruct() {
  delete this;
}

}  // namespace ramosus_shields
