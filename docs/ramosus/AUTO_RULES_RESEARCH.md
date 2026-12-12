# 自動の規則（NEXT_GEN_SPEC §6.8）— オーナーに調べてほしい API

2026-12-12 作成。第 1 段階（S14a）の実装と並行して、オーナーが調べる項目。

## 調べ方の前提

- 対象のソースは Chromium **157.0.8103.78**。次のどちらかで見る。
  - 手元の検証ツリー `/Volumes/Development/ramosus-verify/root78/build/src`。`grep -rn` や `rg` が速い。
  - https://source.chromium.org/chromium/chromium/src （右上でタグ `157.0.8103.78` を選ぶ）。
- 欲しい答えは「ファイル:行」と、その関数の宣言とコメントの写し。挙動の推測ではなく、ソースの記述がほしい。見つからなければ「見つからなかった」で十分です（その場合は代わりの方法を考えます）。
- 待っているあいだの扱い: 各項目の「答えが来るまで」に書いた控えめな方法で実装を進めます。答えが来たら差し替えます。

## 優先度 高（第 1 段階で使う）

### Q1. 「ウィンドウを 1 つ閉じた」と「アプリを終了した」の区別（AU-03 一時停止）

**背景**: AU-03 は、Activity を表示しているウィンドウが閉じられたら、その Activity を一時停止（保存して棚へ）します。いまの `linux/ramosus/ramosus_page_binding.cc:425` は、`TabStripModel::closing_all()` が真なら何もしません（「セッションがタブを持っているから」）。でもこれは、終了（次回の起動でセッション復元される）と、ウィンドウを 1 つだけ閉じる場合（復元されない）を区別していません。後者で Activity が宙に浮くのを防ぎたいです。

**知りたいこと**:
1. ウィンドウが閉じる途中の時点（タブがまだ残っている時点）で、「アプリ全体が終了しようとしている」かどうかを判定する関数。候補は `browser_shutdown::IsTryingToQuit()`、`BrowserCloseManager`、`chrome::...AttemptingToQuit` 系。macOS で ⌘Q のときと、最後のウィンドウを閉じたとき（アプリは残る）で返り値がどうなるか。
2. 閉じるときの通知の順序: `BrowserWindowInterface::RegisterBrowserDidClose`（いま使っている）、`BrowserListObserver::OnBrowserClosing`、`TabStripModelObserver` の `kRemoved`（`closing_all()` が真）のどれが、タブがまだ取れる時点で先に来るか。
3. macOS で最後のウィンドウを閉じた後、Dock から開き直したとき、閉じたウィンドウのタブはセッション復元されるか（「起動時に前回のタブを開く」設定のとき）。関係しそうなのは `chrome/browser/sessions/session_service.cc` の「最後のウィンドウを閉じたとき」の扱い（`ShouldRestoreWindowOfType`、`has_open_trackable_browsers_` など）。

**答えが来るまで**: ウィンドウを閉じるときは一時停止しません（いまの挙動のまま）。4 時間触れていないときの一時停止だけを実装します。

### Q2. 「ユーザーが URL を開いた」をどこで、どの種類として拾うか（AU-04 再開）

**背景**: AU-04 は、アドレスバー・コマンドバー・リンクで開いた URL が、一時停止中の Activity の保存済みページと同じなら、その Activity を再開します。誤って発火しないように、リダイレクトや、ページが自分で動いたもの（自動の遷移）は除きたいです。

**知りたいこと**:
1. ナビゲーションの種類の判定。`content::NavigationHandle::GetPageTransition()` と `ui::PageTransitionCoreTypeIs(..., ui::PAGE_TRANSITION_TYPED / LINK / GENERATED / AUTO_BOOKMARK)`、`ui::PAGE_TRANSITION_FROM_ADDRESS_BAR`、`PageTransitionIsRedirect()`。アドレスバーで候補を選んだとき、ブックマークから開いたとき、新しいタブにリンクを開いたとき、それぞれどの値になるか（`ui/base/page_transition_types.h` のコメント）。
2. omnibox の「タブに切り替え」（Switch to tab）が、開いているタブと URL を同じとみなす比較の規則。どこで URL を正規化しているか（フラグメント、`http`/`https`、末尾の `/`、`www.` の扱い）。候補は `components/omnibox/browser/tab_matcher.*`、`chrome/browser/autocomplete/tab_matcher_desktop.*`。同じ規則を使いたいです。
3. 判定する時点: `WebContentsObserver::DidFinishNavigation`（コミット後）で十分か、それとも `DidStartNavigation` で早く拾える利点があるか。

**答えが来るまで**: `DidFinishNavigation` でコミットを確認したうえで、TYPED / AUTO_BOOKMARK / LINK だけを対象にし、リダイレクトとサブフレームは除きます。URL はフラグメントだけを除いて完全一致で比べます。

### Q3. 「背景で開いたまま一度も表示していない」の判定（AU-05 Later へ）

**背景**: 24 時間の自動アーカイブのときに、一度も表示していないタブは Archive ではなく Later に送ります。今回の起動中のことは、こちらで選択の記録を持つので分かります。分からないのは、**再起動をまたいだとき**です（セッション復元されたタブは、前回表示されたことがあるかどうか分かりません）。

**知りたいこと**:
1. セッション復元で、タブの「最後に表示された時刻」が戻るか。`sessions::SessionTab::last_active_time`、`WebContents::CreateParams::last_active_time`、`WebContents::GetLastActiveTime()` のコメント（作られてから一度も表示されていなければ「作られた時刻」を返す、とある）。復元されたタブで、一度も表示されなかったものと表示されたものを区別できるか。
2. Chromium が「一度も前面に出ていないタブ」を表す既存の値を持っているか。候補は performance_manager の `PageNode`（`GetTimeSinceLastVisibilityChange`、`IsVisible`）、`resource_coordinator` の TabLifecycleUnit、`tabs::TabInterface` / `tabs::TabModel`。

**答えが来るまで**: 今回の起動中に挿入され、一度も選ばれていないタブだけを Later に送ります。再起動をまたいだものは分からないので、これまでどおり Archive に送ります。

### Q4. スリープ中の時間の数え方（AU-03 の「4 時間触れていない」）

**背景**: 「4 時間どのタブも選ばれていない」を判定します。Mac がスリープしていた夜の時間も数えるべきか、数え方で挙動が変わります（壁時計なら、朝に開いたとき昨日の Activity がまとめて一時停止されます）。

**知りたいこと**:
1. macOS の `base::TimeTicks` はスリープ中に進むか（`base/time/time_mac.mm` のコメント。`mach_absolute_time` と `mach_continuous_time` のどちらを使っているか）。
2. スリープと復帰の通知 `base::PowerMonitor` の `PowerSuspendObserver::OnSuspend()` / `OnResume()` が 157 でも使えるか（`base/power_monitor/power_observer.h`）。
3. 利用者が席を外している時間の取得 `ui::CalculateIdleTime()`（`ui/base/idle/idle.h`）が macOS で使えるか。

**答えが来るまで**: 壁時計（`base::Time`）で数え、判定はウィンドウが前面にあるときだけにします（朝に開いた瞬間ではなく、操作を始めてから一時停止を考えます）。

## 優先度 中（第 2 段階で使う）

### Q5. ドラッグ中の判定（並べ替えを待たせる `SidebarBusy()`）

**背景**: 自動で行の位置が変わる規則（AU-01 まとめる、AU-04 再開）は、利用者がサイドバーを操作している間は待たせます。いまの `SidebarBusy()`（`linux/ramosus/ramosus_recent_order.cc:103`）が見ているのは、ポインタがサイドバーの上にあることと、フォーカスがサイドバーの中にあることだけです。ポインタがサイドバーの外に出ているドラッグ中を判定できません。

**知りたいこと**:
1. タブのドラッグ中を判定する関数（`chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h` の `TabDragController::IsActive()` などの static 関数）。縦のタブ列でも当てはまるか。
2. OS のドラッグ＆ドロップ（リンクやファイルのドラッグ）が、そのウィンドウで進行中かどうかを判定する方法。macOS の Views では `ui/views/widget/` の `Widget::dragged_view()`、`DragDropClientMac`（`ui/views/cocoa/drag_drop_client_mac.*`）あたり。

**答えが来るまで**: 第 1 段階では、行の位置を変える規則は AU-04 だけです。いまの `SidebarBusy()` に加えて、マウスボタンが押されている間も待たせます。

## 優先度 低（分かれば助かる）

### Q6. 既定の検索エンジンと検索語の取り出し（AU-02 名前）

**背景**: 自動で付ける Activity の名前は、元のページが検索結果なら検索語にします。`TemplateURL::ExtractSearchTermsFromURL()` と `TemplateURLService::search_terms_data()` があることは確認済みです（`components/search_engines/template_url.h:432`、`template_url_service.h:607`）。

**知りたいこと**:
1. Ramosus（ungoogled ベース）の既定の検索エンジンが何で、そのテンプレートで検索語が取り出せるか。
2. 既定以外の検索エンジンの結果ページ（例: 既定が DuckDuckGo のとき Google の結果ページ）でも、検索語を取り出せる関数があるか（`TemplateURLService::GetTemplateURLForHost` など）。

**答えが来るまで**: 既定の検索エンジンだけを使います。取り出せなければ、元のページのタイトルを名前にします。

## 答えの返し方

チャットに貼ってください。項目番号（Q1 など）と「ファイル:行」があれば十分です。受け取った内容は、ソースで照合してから仕様書の付録B（確認記録）に入れます。

## 回答と反映（2026-12-12）

オーナーが 157.0.8103.78 の検証ツリーで調べた結果を受け取り、主要な宣言をソースで照合してから反映した（照合: `browser_shutdown.h:122` `IsTryingToQuit()`、`tab_strip_model_observer.h:603-605` `WillCloseAllTabs` / `CloseAllTabsStopped`、`:509-513` `kCloseAllCanceled`、`tab_drag_controller.h:153` `IsActive()`、`template_url_service.h:238-239` `GetTemplateURLForHost`、`navigation_handle.h:375` `StartedWithTransientActivation()`・`:489` `IsHistory()`、`idle_mac.mm` の `CalculateIdleTime()` が `CGEventSourceSecondsSinceLastEventType` を直接読み、idle monitor を使わないこと）。

| 項目 | 分かったこと | 反映 |
| --- | --- | --- |
| Q1 | 終了は `browser_shutdown::IsTryingToQuit()`（⌘Q で、ウィンドウを閉じ始める前に真）。`WillCloseAllTabs()` はタブがまだモデルにある時点で来る。取り消しは `CloseAllTabsStopped(kCloseAllCanceled)`。Dock から開き直しても閉じたタブは自動では復元されない | `WindowRules::WillCloseAllTabs` で、終了中でなければ開いている Activity を一時停止として保存する（タブは閉じない、トーストなし）。取り消されたら開き直す（`PauseActivitiesForClosingWindow` / `ReopenActivitiesAfterCancelledClose`） |
| Q2 | omnibox の候補は `TYPED｜FROM_ADDRESS_BAR`、ブックマークは `AUTO_BOOKMARK`、リンクは `LINK`。switch-to-tab の比較は `GURLToStrippedGURL`（`www.` を外す、https を http にそろえる、フラグメントを外す）。`IsHistory()` は戻る・進むとセッション復元で真 | `IsHistory()` を除外。レンダラー起点の LINK は `StartedWithTransientActivation()` で判定。URL の比較を `PageKey()`（フラグメント・`www.`・http/https を無視、パスとクエリは完全一致）にし、ユニットテストを追加 |
| Q3 | `SessionTab::last_active_time` は戻るが、「生成」と「表示」が同じ値に入るので区別できない | 変更なし（今回の起動中の `UnseenTag` だけ。再起動をまたいだものは Archive） |
| Q4 | macOS の `TimeTicks` はスリープ中に進まない。`ui::CalculateIdleTime()` は最後の入力からの秒数 | 壁時計のまま。判定は、前面にあって、直近 60 秒に入力があるときだけにする（トーストを見る人がいるときに動く） |
| Q5 | `TabDragController::IsActive()` は縦のタブ列にも効く。外部からの OS ドラッグをウィンドウ単位で問い合わせる公開 API はない | `SidebarBusy()` に `TabDragController::IsActive()` を追加。OS ドラッグは未対応のまま（§6.8.5） |
| Q6 | 組み込みの既定は DuckDuckGo（`q`）。登録済みなら `GetTemplateURLForHost()` で既定以外も取れる | 既定のあと、ホストで見つかったエンジンでも検索語を取り出す（表記はそのまま） |
