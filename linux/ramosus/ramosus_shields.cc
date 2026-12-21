// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_shields.h"

#include <memory>
#include <string>
#include <utility>

#include "base/byte_size.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_engine.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_updater.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/ramosus_shields/mojom/shields.mojom.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "net/base/data_url.h"
#include "net/base/isolation_info.h"
#include "net/base/net_errors.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace mori {
namespace {

namespace rcd = net::registry_controlled_domains;
using shields::ShieldsEngine;

std::string RegistrableDomain(std::string_view host) {
  return rcd::GetDomainAndRegistry(host, rcd::INCLUDE_PRIVATE_REGISTRIES);
}

std::string SiteKeyFor(const GURL& url) {
  return shields::SiteKey(url.host(), RegistrableDomain(url.host()));
}

PrefService* PrefsOf(content::BrowserContext* context) {
  return context ? Profile::FromBrowserContext(context)->GetPrefs() : nullptr;
}

// Per tab: what its current page had blocked, and each document's cosmetic
// rules, sent as it commits.
class ShieldsTabHelper
    : public content::WebContentsObserver,
      public content::WebContentsUserData<ShieldsTabHelper>,
      public ramosus_shields::mojom::ShieldsHost {
 public:
  explicit ShieldsTabHelper(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<ShieldsTabHelper>(*contents) {}

  void Blocked(const GURL& url) {
    log_.Add(url.possibly_invalid_spec());
    changed_.Notify();
  }
  const shields::BlockedLog& log() const { return log_; }
  base::CallbackListSubscription OnChanged(base::RepeatingClosure callback) {
    return changed_.Add(std::move(callback));
  }

  // content::WebContentsObserver:
  void ReadyToCommitNavigation(content::NavigationHandle* navigation) override {
    if (navigation->IsSameDocument() || !navigation->GetRenderFrameHost()) {
      return;
    }
    const GURL& url = navigation->GetURL();
    if (!shields::IsCheckedScheme(url.scheme()) ||
        !ShieldsEngine::Get().ready()) {
      return;
    }
    // The site the user sees decides, as for requests.
    content::RenderFrameHost* parent =
        navigation->GetParentFrameOrOuterDocument();
    const GURL top =
        parent ? parent->GetOutermostMainFrame()->GetLastCommittedURL() : url;
    if (!ShieldsOnForSite(web_contents()->GetBrowserContext(), top)) {
      return;
    }
    shields::PageResources page = ShieldsEngine::Get().ResourcesFor(url.spec());
    VLOG(1) << "Shields: rules for " << url.host() << ": "
            << page.hide_selectors.size() << " selectors, "
            << page.injected_script.size() << " bytes of scriptlets"
            << (page.generichide ? ", generichide" : "");
    auto rules = ramosus_shields::mojom::PageRules::New(
        url, std::move(page.hide_selectors), std::move(page.injected_script),
        std::move(page.exceptions), page.generichide);
    mojo::AssociatedRemote<ramosus_shields::mojom::ShieldsAgent> agent;
    navigation->GetRenderFrameHost()
        ->GetRemoteAssociatedInterfaces()
        ->GetInterface(&agent);
    mojo::PendingRemote<ramosus_shields::mojom::ShieldsHost> host;
    hosts_.Add(this, host.InitWithNewPipeAndPassReceiver());
    agent->SetPageRules(std::move(rules), std::move(host));
  }

  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (navigation->IsInPrimaryMainFrame() && navigation->HasCommitted() &&
        !navigation->IsSameDocument()) {
      log_.Clear();
      changed_.Notify();
    }
  }

  // ramosus_shields::mojom::ShieldsHost:
  void HiddenClassIdSelectors(
      const std::vector<std::string>& classes,
      const std::vector<std::string>& ids,
      const std::vector<std::string>& exceptions,
      HiddenClassIdSelectorsCallback callback) override {
    std::move(callback).Run(
        ShieldsEngine::Get().GenericSelectors(classes, ids, exceptions));
  }

 private:
  friend class content::WebContentsUserData<ShieldsTabHelper>;
  shields::BlockedLog log_;
  base::RepeatingClosureList changed_;
  mojo::ReceiverSet<ramosus_shields::mojom::ShieldsHost> hosts_;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ShieldsTabHelper);

void CountBlocked(content::GlobalRenderFrameHostId frame_id, const GURL& url) {
  content::RenderFrameHost* frame = content::RenderFrameHost::FromID(frame_id);
  content::WebContents* contents =
      frame ? content::WebContents::FromRenderFrameHost(frame) : nullptr;
  if (auto* helper =
          contents ? ShieldsTabHelper::FromWebContents(contents) : nullptr) {
    helper->Blocked(url);
  }
}

// Answers a request with a $redirect resource (a data: URL from the engine)
// instead of the network: a harmless script, a 1x1 image, an empty file.
// The loader end of a request Shields answered itself: kept until the
// renderer is done with it, since a loader that disconnects before the
// client has read the answer reads as a failed request. Owns itself.
class AnsweredURLLoader : public network::mojom::URLLoader {
 public:
  static void Bind(mojo::PendingReceiver<network::mojom::URLLoader> loader,
                   mojo::Remote<network::mojom::URLLoaderClient> client) {
    new AnsweredURLLoader(std::move(loader), std::move(client));
  }

  // network::mojom::URLLoader:
  void FollowRedirect(network::HttpRequestHeadersUpdateParams headers_update,
                      const std::optional<GURL>& new_url) override {}
  void SetPriority(net::RequestPriority priority,
                   int32_t intra_priority_value) override {}

 private:
  AnsweredURLLoader(mojo::PendingReceiver<network::mojom::URLLoader> loader,
                    mojo::Remote<network::mojom::URLLoaderClient> client)
      : receiver_(this, std::move(loader)), client_(std::move(client)) {
    receiver_.set_disconnect_handler(base::BindOnce(
        &AnsweredURLLoader::Done, base::Unretained(this)));
    client_.set_disconnect_handler(base::BindOnce(
        &AnsweredURLLoader::Done, base::Unretained(this)));
  }
  void Done() { delete this; }

  mojo::Receiver<network::mojom::URLLoader> receiver_;
  mojo::Remote<network::mojom::URLLoaderClient> client_;
};

bool ServeStub(const std::string& data_url,
               mojo::PendingReceiver<network::mojom::URLLoader>& loader,
               mojo::PendingRemote<network::mojom::URLLoaderClient>& client) {
  std::string mime, charset, body;
  if (!net::DataURL::Parse(GURL(data_url), &mime, &charset, &body)) {
    VLOG(1) << "Shields: stub not a data: URL";
    return false;
  }
  mojo::ScopedDataPipeProducerHandle producer;
  mojo::ScopedDataPipeConsumerHandle consumer;
  if (mojo::CreateDataPipe(std::max<size_t>(body.size(), 1), producer,
                           consumer) != MOJO_RESULT_OK) {
    return false;
  }
  if (!body.empty() &&
      producer->WriteAllData(base::as_byte_span(body)) != MOJO_RESULT_OK) {
    return false;
  }
  producer.reset();
  auto head = network::mojom::URLResponseHead::New();
  std::string raw = "HTTP/1.1 200 OK\nContent-Type: " + mime +
                    (charset.empty() ? "" : "; charset=" + charset) +
                    "\nAccess-Control-Allow-Origin: *\nCache-Control: no-store\n";
  head->headers = net::HttpResponseHeaders::TryToCreate(raw);
  if (!head->headers) {
    return false;
  }
  head->mime_type = mime;
  head->charset = charset;
  head->content_length = body.size();
  mojo::Remote<network::mojom::URLLoaderClient> remote(std::move(client));
  remote->OnReceiveResponse(std::move(head), std::move(consumer), std::nullopt);
  network::URLLoaderCompletionStatus status(net::OK);
  status.decoded_body_length = base::ByteSize(body.size());
  status.encoded_body_length = base::ByteSize(body.size());
  remote->OnComplete(status);
  if (loader) {
    AnsweredURLLoader::Bind(std::move(loader), std::move(remote));
  }
  return true;
}

// Sits between a document (or worker) and the network: every subresource
// request is checked against the engine first. Owns itself; goes away when
// the renderer's end or the network's end does.
class ShieldsURLLoaderFactory : public network::mojom::URLLoaderFactory {
 public:
  ShieldsURLLoaderFactory(
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver,
      mojo::PendingRemote<network::mojom::URLLoaderFactory> target,
      content::GlobalRenderFrameHostId frame_id,
      std::string page_host)
      : frame_id_(frame_id), page_host_(std::move(page_host)) {
    target_.Bind(std::move(target));
    target_.set_disconnect_handler(base::BindOnce(
        &ShieldsURLLoaderFactory::Destroy, base::Unretained(this)));
    receivers_.Add(this, std::move(receiver));
    receivers_.set_disconnect_handler(base::BindRepeating(
        &ShieldsURLLoaderFactory::OnReceiverGone, base::Unretained(this)));
  }
  ShieldsURLLoaderFactory(const ShieldsURLLoaderFactory&) = delete;
  ShieldsURLLoaderFactory& operator=(const ShieldsURLLoaderFactory&) = delete;
  ~ShieldsURLLoaderFactory() override = default;

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& annotation) override {
    const std::string_view type =
        shields::RequestTypeName(request.resource_type);
    if (type.empty() || !shields::IsCheckedScheme(request.url.scheme()) ||
        !ShieldsEngine::Get().ready()) {
      target_->CreateLoaderAndStart(std::move(loader), request_id, options,
                                    request, std::move(client), annotation);
      return;
    }
    shields::RequestInfo info;
    info.url = request.url.spec();
    info.hostname = request.url.host();
    info.source_hostname = request.request_initiator &&
                                   !request.request_initiator->opaque()
                               ? request.request_initiator->host()
                               : page_host_;
    std::string target_site = RegistrableDomain(info.hostname);
    std::string source_site = RegistrableDomain(info.source_hostname);
    info.third_party =
        (target_site.empty() ? info.hostname : target_site) !=
        (source_site.empty() ? info.source_hostname : source_site);
    info.type = std::string(type);
    info.method = request.method;
    ShieldsEngine::Get().Check(
        std::move(info),
        base::BindOnce(&ShieldsURLLoaderFactory::OnVerdict,
                       weak_factory_.GetWeakPtr(), std::move(loader),
                       request_id, options, request, std::move(client),
                       annotation));
  }

  void Clone(
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> receiver) override {
    receivers_.Add(this, std::move(receiver));
  }

 private:
  void OnVerdict(mojo::PendingReceiver<network::mojom::URLLoader> loader,
                 int32_t request_id,
                 uint32_t options,
                 network::ResourceRequest request,
                 mojo::PendingRemote<network::mojom::URLLoaderClient> client,
                 net::MutableNetworkTrafficAnnotationTag annotation,
                 shields::Verdict verdict) {
    if (verdict.block) {
      VLOG(1) << "Shields: blocked " << request.url.host()
              << (verdict.redirect.empty() ? "" : " (stub)");
      CountBlocked(frame_id_, request.url);
      if (!verdict.redirect.empty() &&
          ServeStub(verdict.redirect, loader, client)) {
        return;
      }
      if (client) {
        network::URLLoaderCompletionStatus status(net::ERR_BLOCKED_BY_CLIENT);
        // An <img>/<iframe> that loaded nothing takes no space.
        status.should_collapse_initiator = true;
        mojo::Remote<network::mojom::URLLoaderClient> remote(std::move(client));
        remote->OnComplete(status);
        if (loader) {
          AnsweredURLLoader::Bind(std::move(loader), std::move(remote));
        }
      }
      return;
    }
    if (!verdict.rewritten_url.empty() &&
        (request.method == "GET" || request.method == "HEAD" ||
         request.method == "OPTIONS")) {
      GURL rewritten(verdict.rewritten_url);
      if (rewritten.is_valid() &&
          url::IsSameOriginWith(rewritten, request.url)) {
        request.url = rewritten;
      }
    }
    target_->CreateLoaderAndStart(std::move(loader), request_id, options,
                                  request, std::move(client), annotation);
  }

  void OnReceiverGone() {
    if (receivers_.empty()) {
      Destroy();
    }
  }
  void Destroy() { delete this; }

  const content::GlobalRenderFrameHostId frame_id_;
  const std::string page_host_;
  mojo::ReceiverSet<network::mojom::URLLoaderFactory> receivers_;
  mojo::Remote<network::mojom::URLLoaderFactory> target_;
  base::WeakPtrFactory<ShieldsURLLoaderFactory> weak_factory_{this};
};

}  // namespace

void RegisterShieldsPrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kShieldsEnabled, true);
  registry->RegisterListPref(kShieldsOffSites);
}

bool ShieldsOnForSite(content::BrowserContext* context, const GURL& url) {
  PrefService* prefs = PrefsOf(context);
  if (!prefs || !prefs->GetBoolean(kShieldsEnabled)) {
    return false;
  }
  const std::string key = SiteKeyFor(url);
  return key.empty() ||
         !prefs->GetList(kShieldsOffSites).contains(std::string_view(key));
}

void SetShieldsForSite(content::BrowserContext* context,
                       const GURL& url,
                       bool on) {
  PrefService* prefs = PrefsOf(context);
  const std::string key = SiteKeyFor(url);
  if (!prefs || key.empty()) {
    return;
  }
  ScopedListPrefUpdate update(prefs, kShieldsOffSites);
  update->EraseValue(base::Value(key));
  if (!on) {
    update->Append(key);
  }
}

void MaybeProxyForShields(
    content::BrowserContext* context,
    content::RenderFrameHost* frame,
    int render_process_id,
    content::ContentBrowserClient::URLLoaderFactoryType type,
    const url::Origin& request_initiator,
    const net::IsolationInfo& isolation_info,
    network::URLLoaderFactoryBuilder& factory_builder) {
  using Type = content::ContentBrowserClient::URLLoaderFactoryType;
  if (type != Type::kDocumentSubResource && type != Type::kWorkerSubResource &&
      type != Type::kServiceWorkerSubResource) {
    return;
  }
  // Pages of the browser and of extensions are not filtered.
  if (request_initiator.opaque() ||
      !shields::IsCheckedScheme(request_initiator.scheme())) {
    return;
  }
  // The site the user sees decides: an ad iframe on a site with Shields off
  // loads its ads too.
  const url::Origin top = isolation_info.top_frame_origin().value_or(
      request_initiator);
  if (!ShieldsOnForSite(context, top.GetURL())) {
    return;
  }
  ShieldsEngine::Get().Start();
  auto [receiver, target] = factory_builder.Append();
  new ShieldsURLLoaderFactory(
      std::move(receiver), std::move(target),
      frame ? frame->GetGlobalId() : content::GlobalRenderFrameHostId(),
      request_initiator.host());
}

void AttachShields(content::WebContents* contents) {
  ShieldsTabHelper::CreateForWebContents(contents);
  // Nothing loads or downloads while Shields is off (MaybeProxyForShields
  // starts the engine if it is turned on later).
  PrefService* prefs = PrefsOf(contents->GetBrowserContext());
  if (prefs && prefs->GetBoolean(kShieldsEnabled)) {
    ShieldsEngine::Get().Start();
    StartShieldsListUpdates();
  }
}

size_t ShieldsBlockedCount(content::WebContents* contents) {
  auto* helper = ShieldsTabHelper::FromWebContents(contents);
  return helper ? helper->log().count() : 0;
}

std::vector<std::string> ShieldsBlockedUrls(content::WebContents* contents) {
  auto* helper = ShieldsTabHelper::FromWebContents(contents);
  return helper ? helper->log().entries() : std::vector<std::string>();
}

bool ShieldsOnForTab(content::WebContents* contents) {
  return contents && ShieldsOnForSite(contents->GetBrowserContext(),
                                      contents->GetLastCommittedURL());
}

std::u16string ShieldsToggleLabel(content::WebContents* contents) {
  if (!contents) {
    return std::u16string();
  }
  const GURL& url = contents->GetLastCommittedURL();
  PrefService* prefs = PrefsOf(contents->GetBrowserContext());
  const std::string key = SiteKeyFor(url);
  if (!prefs || !prefs->GetBoolean(kShieldsEnabled) || key.empty() ||
      !shields::IsCheckedScheme(url.scheme())) {
    return std::u16string();
  }
  const std::u16string site = base::UTF8ToUTF16(key);
  if (!ShieldsOnForTab(contents)) {
    return u"Turn On Shields for " + site;
  }
  const size_t blocked = ShieldsBlockedCount(contents);
  return u"Turn Off Shields for " + site +
         (blocked ? u" (" + base::NumberToString16(blocked) + u" blocked)"
                  : std::u16string());
}

void ToggleShieldsForTab(content::WebContents* contents) {
  if (!contents || ShieldsToggleLabel(contents).empty()) {
    return;
  }
  SetShieldsForSite(contents->GetBrowserContext(),
                    contents->GetLastCommittedURL(),
                    !ShieldsOnForTab(contents));
  // Takes effect on the next load: reload now, as Brave does.
  contents->GetController().Reload(content::ReloadType::NORMAL, true);
}

std::vector<std::string> ShieldsOffSites(content::BrowserContext* context) {
  std::vector<std::string> sites;
  if (PrefService* prefs = PrefsOf(context)) {
    for (const base::Value& site : prefs->GetList(kShieldsOffSites)) {
      if (site.is_string()) {
        sites.push_back(site.GetString());
      }
    }
  }
  return sites;
}

void TurnShieldsBackOn(content::BrowserContext* context,
                       const std::string& site) {
  if (PrefService* prefs = PrefsOf(context)) {
    ScopedListPrefUpdate update(prefs, kShieldsOffSites);
    update->EraseValue(base::Value(site));
  }
}

}  // namespace mori
