# Identity・Context・Mode — Profile と Space の設計 v0.5（2026-12-13、全プロフィールの読み込みと起動時のピッカーの停止を追記）

オーナーの分析（Arc の Profile と Space、Dia の変化、Firefox Containers）を受けて、Ramosus では次の 3 つを独立した軸として扱う。

| 軸 | 問い | Ramosus での実体 | 境界になるもの |
|---|---|---|---|
| **Identity** | 誰としてアクセスするか | Chromium のプロフィール | Cookie、ログイン、履歴、パスワード、拡張機能 |
| **Context** | 何をしているか | Space（とその中の Activity） | タブ、フォルダ、Today と Later、テーマ（光） |
| **Mode** | どう作業するか | Studio（開発）、Focus など | 道具と UI の密度 |

- 各 Space は 1 つの Identity に属し、1 つの Identity は複数の Space を持てる（Arc と同じ）。
- Mode は Space の種類ではなく、どの Space でも切り替えられる（`STUDIO_SPEC.md`）。

## 1. 言葉: 「プロフィール」を先に覚えさせない

Arc の問題①（Profile と Space の違いが分かりにくい）を避けるため、作成時に聞くのは目的にする。

- **Same accounts as 〈いまのプロフィール〉**: 既定。ログインはそのままで、履歴と拡張機能を共有する。
- **Accounts of 〈別のプロフィール〉**: 既存のプロフィールがあるときだけ表示する。
- **Separate accounts**: 新しいプロフィールを作る。サインイン、履歴、パスワード、拡張機能は別になる。名前は Space と同じ。

「プロフィール」という語が出るのは説明文と Settings › Profiles だけ。高度な管理はそこで行う。

## 2. いま作ったもの（P1）

- **Create Space シート**（`ramosus_space_editor.cc`）: Chromium の標準ダイアログをやめ、Settings と同じ層（ページカードの上の glass パネル）に置いた。
  - 中身: 名前（大きめの欄）、そのチップの見た目のプレビュー、アイコン、光、Accounts、Create Space。
  - 余白は `SPACING.md` に従う（パネルの内側 24、キャプション→操作 8、グループ間 24）。
  - Return で作成、Esc で閉じる。
- **他のプロフィールの Space**:
  - 既存のプロフィール: `ProfileManager::LoadProfileByPath` で読み込み、`profiles::OpenBrowserWindowForProfile` でそのウィンドウを開く。Spaces の読み込みを待ってから Space を作り、表示する。
  - 新しいプロフィール: `CreateMultiProfileAsync` で作り、空の最初の Space をこの Space にする（Home と 2 つにならない）。
- **制約（正直に）**: Chromium ではウィンドウのプロフィールは生涯変わらない。そのため P1 では、別の Identity の Space はそのプロフィールのウィンドウに開く（Chrome に近い）。Arc のように 1 つのウィンドウで Identity をまたぐのは P2。

## 3. 次の段階

| 段階 | 内容 | 要点 |
|---|---|---|
| **P2** 1 つのウィンドウの体験 | Spaces バーに全 Identity の Space を並べる（Identity ごとに小さな印）。別 Identity の Space を選ぶと、そのプロフィールのウィンドウを今のウィンドウと同じ位置と大きさで前に出し、今のウィンドウは隠す（ウィンドウの引き継ぎ） | **P2a として実装済み（`kRamosusIdentities`、release 2 から既定でオン）**。下の 3.1。オーナーの実機確認が残る: Dock とアプリスイッチャーでの見え方、フルスクリーンとステージマネージャ |
| P2 | Space の一覧と検索 | Arc の問題②（Space が増えると探せない）。⌘K のコマンドバーと、名前付きの縦の一覧。**P2b として実装済み（`kRamosusIdentities`、release 2 から既定でオン）**。下の 3.2。見た目とキーボード操作はオーナーの実機確認が残る |
| P3 リンクの振り分け | 外部から開いたリンクを、ルール（ドメイン、送り元のアプリ）で Identity と Space へ送る（Air Traffic Control） | 既存の「他のアプリからのリンク」（Little）を拡張する。**ドメインのルールを実装済み（`kRamosusIdentities`、release 2 から既定でオン）**。送り元のアプリのルールは保存できるが使わない（下の 3.3） |
| P3 共有の選択 | Favorites をプロフィール間で共有するかを選べるようにする | Chromium は Cookie を共有できない。共有するのは Ramosus 側のデータ（Favorites、Spaces の設定）だけ。**設定と、プロフィールを開いたときの統合を実装済み（`kRamosusIdentities`）**。変更をその場で他のプロフィールへ送ることと、削除を伝えることはまだ（3.3） |
| P4 タブ単位の Identity | 1 つの Space の中で、管理者・一般・未ログインのタブを並べる | **見送り**（3.4）。Studio の Responsive Canvas（ST4）で扱う |
| P4 作業状態の復元 | Space に「どこまでやったか」「次にやること」「使っていたローカルサーバ」を持たせる | **見送り**（3.4）。Activity と Rewind との統合が先 |

### 3.0 1 つのウィンドウ（2026-12-15、オーナーの決定）

- **決定**: オーナーの実機試用で「Space を変えると画面ががたつく（ウィンドウの入れ替えのため）」。Chromium ではウィンドウ 1 つにプロフィール 1 つで、別のプロフィールのタブを同じウィンドウに入れると、ログインと履歴の分離（セキュリティの境界）が崩れる。オーナーは「1 つのプロフィール」を選んだ（ログインを分けたい Space だけ別にする案、入れ替えを滑らかにする案は選ばれなかった）。
- **既定（`kRamosusSpacesFromOtherProfiles` オフ）**: Spaces バー、Space の一覧、⌘K には、そのウィンドウのプロフィールの Space だけが並ぶ（`IdentityBarFor`）。Space の切り替えはいつも同じウィンドウの中で、ウィンドウは入れ替わらない。他のプロフィールを起動時に読み込むこともしない。下の P2a の引き継ぎは、フラグをオンにしたときだけ動く。
- **Arc の取り込み**: 選んだ Arc プロフィールの Space をすべて今のプロフィールへ入れる（`PlanArcImportIntoOneProfile`）。新しいプロフィールは作らない。選んだ別の Arc プロフィールでも使われている名前の Space は「名前 (Arc のプロフィール名)」になる（Arc の Default は元の名前のまま）。Cookie とログインは取り込まない。
- **他のブラウザから（2026-12-15）**: Firefox と Zen は、`profiles.ini` に並ぶプロフィールのうち持ってくるものがあるものが 2 つ以上なら、Arc と同じシートでプロフィールごとのカードにし、すべて今のプロフィールへ入れる（使っているプロフィールが先頭。名前がぶつかる Space は「名前 (プロフィール名)」）。1 つならこれまでどおり。Chrome は、システムのダイアログをやめて同じシートにし、ブックマークのある Chrome プロフィールごとのカードにした。1 つ選べばそのまま、複数なら最初のもの（最後に使ったもの）がブックマークバーを持ち、ほかはそれぞれの名前のフォルダに入る（`MergeChromeProfiles`）。同じアドレスは足さない。Safari は Chromium の取り込みのまま。
- **すでにあるプロフィールから**: ⌘K の「Copy Spaces from Other Profiles」で、他のプロフィールの Space を今のプロフィールの後ろへ写す（`CopySpacesFromOtherProfiles`、純粋な部分は `spaces::CopySpacesFrom`）。名前、アイコン、光、タブ、選んでいたタブを写す。Developer Mode は写さない。そのプロフィールのウィンドウに出ている Space は、そのウィンドウの今のタブを写す。写したものは記録し、もう一度実行しても増えない。元のプロフィールは何も変えない（Space もプロフィールも消さない）。Spaces のファイルがないプロフィールは読まない（読むと、そのフォルダへ初期ファイルを書いてしまうため）。ピン留めのタブ（Favorites）は写さない。
- **確かめたこと**: 単体テスト（`CopyFromAnotherProfile`、`ArcImportIntoOneProfile`）と契約テスト、ビルド。実機は未確認（`mac/tests/workspace/check_import_sheet.py` の `switch_in_place` などで確かめる）。

### 3.1 P2a で作ったもの（`kRamosusIdentities`、release 2 から既定でオン）

フラグがオフのときは何も変わらない（Spaces バーは新しいコードを通らず、監視も登録しない）。

- **コード**: 純粋なロジックは `ramosus_identity_core.h`（`MergeBarOrder`、`PlanHandoff`、`MoveBarKey`、`OwnSpaceAfter`、`PickTargetWindow`、`ShouldReshowHidden`）。実行時の部分は `ramosus_identities.{h,cc}`、バーは `ramosus_spaces.cc` の `SpaceSwitcher`。
- **バーに出る Identity**（2026-12-13 に Arc と同じにした）: 起動時に、プロフィールの一覧（`ProfileAttributesStorage`）にある通常のプロフィールをすべて、ウィンドウを開かずに読み込む（`ProfileManager::LoadProfileByPath`）。ピッカーから外したもの（`IsOmitted`）、パスワードが要るもの（`IsSigninRequired`、読み込むとロックを迂回する）、一時的なもの（`IsEphemeral`）は読み込まない。読み込んだプロフィールは `ScopedProfileKeepAlive`（`kBackgroundMode`、ウィンドウなしで生かす汎用の理由。Chromium 自身のテストも同じ使い方）で、アプリが動いている間は保つ。これで、最後のウィンドウを閉じてもその Space はバーに残る（`kDestroyProfileOnBrowserClose` は macOS で既定オン）。削除（`OnProfileMarkedForPermanentDeletion`、`DeleteProfileHelper` が手放す前に通知される）と終了時に手放す。代わりに、すべてのプロフィールのメモリと、その拡張機能のバックグラウンドの動作がかかる（Arc と同じ）。シークレット、ゲスト、システムのプロフィールは出さない。
- **印**: 他の Identity のチップの右下に、名前の頭文字を載せた 12px の色付きの点。色はプロフィールのディレクトリ名から決まる（`MarkHue`、どのウィンドウでも、次の起動でも同じ）。ツールチップと読み上げは「Space · Identity」。他の Identity のチップには Edit／Delete のメニューを付けない（このウィンドウから別のプロフィールの Space を変えない）。
- **他の Identity が 1 つもないとき**はフラグがオンでも従来どおりのバー（自分の順番、自分のドラッグ）。
- **並び順の保存先**: 今のプロフィールの `Ramosus Settings.json` の `identity_bar_order`（`"プロフィール/Space"` のキーの列、最大 1000）。理由: Local State の pref は Chromium の `RegisterLocalState` への登録（新しいパッチ）が要る。Ramosus Settings はすでにあるローカルのファイルで、Mori Sync は名前を決めた設定だけを送る（`ramosus_sync_sources.cc`）ので同期されない。他のプロフィールのファイルには書かない（ユーザーが選んでいないプロフィール間の書き込みをしない）。そのため並び順は Identity ごとに覚え、引き継いだ先のウィンドウはその Identity の並び順で表示する。自分の Space を動かしたときは、自分の Spaces の順番も同じに保つ（⌘1–9 と次／前の Space がバーと一致する）。ファイルを読み終える前の書き込みは無視する（既定値での上書きを防ぐ）。
- **引き継ぎ**（`SwitchToIdentitySpace`）: 相手のウィンドウは、その Space を表示しているもの → 引き継ぎで隠したもの → 最後に使ったもの、の順に選ぶ。なければ `profiles::OpenBrowserWindowForProfile` で開く（同じ Identity への二重クリックは待つ）。`PlanHandoff` に従って、相手に今の枠を与え（ディスプレイが残っている場合だけ）、`SwitchSpace` し、`Show` と `Activate` で前に出してから、今のウィンドウを隠す。この順番なので、アプリに見えるウィンドウがない瞬間はない。
- **隠し方**: `BaseWindow::Hide` → `views::Widget::Hide` → `NativeWidgetMac::Hide` → `-orderOut:`（Chromium 157 のソースで確認）。閉じない理由: プロフィールの最後のウィンドウを閉じると Chromium がプロフィールを解放し、その Identity がバーから消える。最小化しない理由: Dock へ吸い込まれるアニメーションで「同じウィンドウ」に見えなくなる。シート（ウィンドウやタブのモーダルダイアログ）があるウィンドウは隠さない（AppKit で `orderOut:` するとシートが失われる、`native_widget_ns_window_bridge.mm`）。
- **フルスクリーン**: 今のウィンドウか相手がフルスクリーンなら隠さず、相手を普通に前に出すだけ（`PlanHandoff` のフォールバック）。今のウィンドウが最小化されているときは、元に戻る位置に相手を置き、最小化されたものはそのまま。
- **隠したウィンドウへの戻り道**: どのウィンドウからでも、そのウィンドウの Space を選べば前に出る（同じプロフィールの Space でも、隠れたウィンドウがその Space を表示していれば「Move Here」ではなくそのウィンドウを戻す）。隠したウィンドウは、その場所に出ているウィンドウ（`stands_in`）と 1 つの組になる（A → B → C と切り替えたら、A と B はどちらも C の組）。**2026-12-15 から**、ユーザーが出ているウィンドウを閉じると、その組の隠れたウィンドウも一緒に閉じる（オーナー: 「ウィンドウを一つ閉じても他のスペースのウィンドウが表示されちゃう」）。タブはそのプロフィールのセッションに残り（プロフィールの最後のウィンドウを閉じても、次のウィンドウで復元される。`SessionService::WindowClosing`／`RestoreIfNecessary`）、Favorites は `PinnedTabService` に残り、プロフィールは読み込まれたままなので Space はバーに残る。「Leave site?」が出るページの窓は、閉じる前に前へ出す。どの組にも属さない隠れたウィンドウだけが残ったときは、これまでどおり最後に隠したものをもう一度表示する。終了中は何もしない。
- **終了と次の起動（2026-12-15）**: 終了の始まり（`OnClosingAllBrowsers(true)`）で、隠れたウィンドウは「Leave site?」が出るものだけ前へ出す（以前はすべて出していたので、終了のときに全部が一瞬並び、次の起動でも全部が並んで復元されていた）。そのあと `profile.last_active_profiles`（ProfileManager が直前に保存し、終了中は書き換えない）を、画面に出ていたウィンドウのプロフィールだけに絞る。隠れたウィンドウしかなかったプロフィールは起動時に開かず、その Space を初めて選んだときに、そのプロフィールのセッションから窓とタブが戻る。終了を取り消すと ProfileManager が一覧を元どおり保存する。実機では未確認。
- **新しく開くウィンドウ（2026-12-15）**: 以前は Chromium の位置決め（最後のウィンドウから少しずらす、`WindowSizer`）で一瞬出てから今の枠へ移っていた。今は開く前に今の枠を覚え（`ExpectWindow`）、`Browser::Create` が observer に知らせた時点（呼び出し元が表示する前）で枠を当てる（`OnBrowserCreated`）。実機では未確認。Identity の表示名の変更は、どれかの Spaces が変わるまでバーに反映されない。⌘K のコマンドバーからの切り替えは P2b（3.2）で全 Identity に広げた。

- **起動時のプロフィール選択画面**（`mac/patches/after-linux/0016-ramosus-identities-no-startup-profile-picker.patch`。`linux/patches/0016`（Little のフック）とは別、`profile_picker.cc` の `ProfilePicker::GetStartupMode`）: フラグがオンなら、プロフィールが複数あっても選択画面を出さず、前回の Space で開く（ポリシーで選択画面を強制している場合と、無効にしている場合はポリシーが優先）。選ぶのはプロフィールではなく Space だから。
- **Arc からの取り込み**（`ramosus_import.cc` の `ArcMultiProfileImport`、2026-12-15 改訂）:
  - 取り込み先: Arc の Default プロフィールは、取り込みを始めたウィンドウのプロフィールへ入る。ほかの Arc プロフィールは、前回の取り込み先（`Ramosus Settings` の `arc_import_targets` に記録）、なければ同じ名前（旧版の「Arc — 名前」も含む）の Ramosus プロフィールへ入る。どれもなければ新しいプロフィールを作り、Arc での表示名を付ける。表示名は Arc の `User Data/Local State` の `profile.info_cache.<folder>.name` から読む。再取り込みでプロフィールは増えない（`PlanArcProfileImports`）。
  - プロフィールの同一性: フォルダ名（`directoryBasename`）で判定し、`machineID` は見ない。別の Mac から同期された Space は同じプロフィールに入る。読むのはメインウィンドウのサイドバー（`{"global":{}}` の次）で、Little Arc は読まない。
  - Space の取り込み: 並びは Arc の表示順（`orderedSpaceIDs`）に従う。アイコン（絵文字、または Lucide にある Arc のアイコン）と色（最も近い Ramosus の光）も持ってくる。ただし新しく作った Space にだけ付け、既存の Space はユーザーの設定を残す。新しく作ったプロフィールからは、空の「Home」を取り除く（`RemoveStarterSpaces`）。
  - UI: 取り込み全体を 1 枚の取り込みシート（`ramosus_import_sheet.cc`）で行い、システムのダイアログやトーストは使わない。プロフィールのカードを選び、各カードで進み具合を見せ、最後にまとめを出す。
  - ウィンドウ: フラグがオンなら、ほかのプロフィールのウィンドウは開いた直前に隠す（`TuckAwayIdentityWindow`）。
- **Settings › Profiles**: フラグがオンなら説明を「プロフィールはアカウントのまとまり。各 Space が 1 つを使い、すべてのプロフィールの Space が 1 つのバーに並ぶ」に変え、「All Spaces…」（Space の一覧）を置く。「Manage Profiles…」（名前の変更と削除）は Chromium の画面のまま。

### 3.2 P2b で作ったもの: Space の一覧と検索（`kRamosusIdentities`、release 2 から既定でオン）

フラグがオフのときは何も変わらない（コマンドバーは従来の「Switch to 〈Space〉 Space」を出し、Spaces バーの「…」は従来のメニューを開く）。フラグがオンでも、シークレットとゲストのウィンドウ、Spaces をまだ読み終えていないウィンドウでは従来どおり（`SpaceSearchAvailable`）。

- **コード**: 純粋なロジックは `ramosus_identity_core.h` の 5 節（`NoteRecent`、`RecencyRanks`、`SearchItemsFor`、`GoToTitle`、`RowAccessibleName`、`BuildSpaceList`、`StepSelection`、`kStrongSpaceScore`）。実行時は `ramosus_identities.{h,cc}`（`SpaceSearchAvailable`、`SpaceCatalogFor`、`SwitchToIdentitySpaceSoon`）、コマンドバーは `ramosus_commands.cc` の `WithSpaceMatches` と `ramosus_command_bar.cc`、一覧のシートは新しい `ramosus_space_list.cc`。
- **対象**: P2a のバーと同じ集合（`IdentityBarFor`。すでに読み込まれた通常のプロフィールの Space だけ。検索のためにプロフィールを読み込まない）。名前とアイコンは各プロフィールの Ramosus Spaces から読むだけで、他のプロフィールのデータには書かない。
- **⌘K のコマンドバー**: 文字を打つと、全 Identity の Space を `identity::SearchSpaces` で探し、「Go to 〈Space〉 — 〈Identity〉」の行を最大 3 つ出す（Identity 名は今のウィンドウの Identity でないときだけ）。Space 名の先頭か語の先頭に一致したもの（スコア 5 以上）は名前付きのコマンドより上、それより弱い一致（Space 名の飛び飛びの一致、Identity 名の一致）はコマンドの下。このウィンドウが表示している Space は出さない。選ぶと P2a の入口 `SwitchToIdentitySpace` を、イベントが終わってから呼ぶ（`SwitchToIdentitySpaceSoon`。引き継ぎの処理は複製していない）。フラグがオンのとき、従来の「Switch to 〈Space〉 Space」の行は重複するので出さない。新しいコマンド「All Spaces」で一覧を開く。
- **一覧（All Spaces）**: Create Space シートと同じ層（ページカードの上の glass パネル、`Overlay::Layer::kPageSheet`）。開く場所は Spaces バーの「…」（チップが入りきらないとき）と、コマンド「All Spaces」。上に検索欄、その下に Identity ごとのグループ（今の Identity が先頭、ほかは表示名、次にディレクトリ名の順。打っている間もグループの順は動かない）。グループの見出しは Identity 名（今の Identity には「· this window」、ほかの Identity にはバーと同じ色の印）。行は Space のアイコンと名前、このウィンドウが表示している Space には「Current」。読み上げの名前は「〈Space〉, 〈Identity〉」。
  - キーボード: 検索欄にフォーカスを置いたまま、↑↓ で選択（端で折り返す）、Return で開く、Esc で閉じる。シートの外側（スクリム）のクリックでも閉じる。選択は、最初は「このウィンドウが表示していない最初の Space」（Return で必ずどこかへ行く）。
  - 余白（`SPACING.md`）: パネルの内側 24、タイトル→検索欄 16、検索欄→一覧 24、見出し→行 8、行の高さ 44（行の間 2）、グループの間 24。見出しの文字は行の文字と同じ位置（40）から始める。一覧はウィンドウの高さに合わせてスクロールする（パネルは最大 560）。
  - 開いている間に Identity が読み込まれる、外れる、Space が変わると、一覧は作り直す（選択していた Space がまだあれば選択を保つ）。
- **新しさの順（recency）**: 保存しない、メモリの中だけ。起動してから表示された Space（P2a の切り替えと、各プロフィールの Spaces の変化のときに表示中の Space を記録、最大 200）を新しい順に、その後に各ウィンドウが表示している Space をウィンドウの最近使った順に並べる。どちらにもない Space はバーの順。再起動すると忘れる。これは `SearchSpaces` の同点の並べ替えにだけ使う。
- **トレードオフ（正直に）**: Spaces の変化（名前の変更など）でも、そのプロフィールの表示中の Space が「最近」に上がる。「Spaces の変化で記録する表示中の Space」は `ShownSpaceId(profile)`（プロフィール単位）なので、同じプロフィールのウィンドウが 2 つあると、どちらのウィンドウの Space かは区別しない。Unicode の大文字と小文字の同一視は ASCII だけ（`identity` の検索の制約、ICU を使っていない）。チップが入りきるときは「…」がないので、一覧はコマンド「All Spaces」から開く。

### 3.3 P3 で作ったもの: リンクの振り分けと Favorites の共有（`kRamosusIdentities`、release 2 から既定でオン）

フラグがオフのときは何も変わらない。他のアプリからのリンクは従来どおり `ShouldOpenInLittle`／`OpenLittle` の古い判断（Little か、最後のウィンドウのタブ）で開き、Settings › Profiles は従来の「Manage Profiles…」だけ、共有のファイルは読みもしない。

- **コード**: 純粋なロジックは `ramosus_link_routing_core.h`（`Route`、`NormalizeHostPattern`、`MergeSharedFavorites` に加えて、この段階で `SyncProfileFavorites`、`SerializeFavorites`／`ParseFavorites`、`SerializeIdLists`／`ParseIdLists`）。単体テストは `ramosus_link_routing_tests` の `ProfileFavoritesSyncStep()`（合成データ）。実行時は新しい `ramosus_identity_links.{h,cc}`、入口は `ramosus_little.cc`、設定は `ramosus_settings.cc` の `BuildIdentities`。
- **リンクが届く場所（Chromium 157 のソースで確認）**: macOS では `-[AppController application:openURLs:]` → `openStartupTabsReplacingNTP:` → `OpenStartupTabsInBrowser` → `StartupBrowserCreatorImpl::OpenTabsInBrowser(…, IsProcessStartup::kNo, …)` → パッチ 0016 のフックが `mori::ShouldOpenInLittle` と `mori::OpenLittle` を呼ぶ。パッチは変えていない。フラグがオンでルールに一致すると `ShouldOpenInLittle` が true を返し、`OpenLittle` がルールに従う（`OpenRoutedLink`）。ルールのない Little は新しい `OpenLittleWindow`（中身は従来の `OpenLittle`）。
- **送り元のアプリ**: このフックには送り元の情報が届かない。`application:openURLs:` は URL の配列だけを受け取り、`StartupTabs` にも送り元はない。Apple Event の `keySenderPIDAttr`（`NSAppleEventManager currentAppleEvent`）なら取れる見込みだが、`openURLs:` の中で常に有効かは実機でしか確かめられず、取るには `app_controller_mac.mm` への新しいパッチと、起動途中でキューに入る URL（`_startupTabs`）への受け渡しが要る。そのため **アプリのルールは無効**: `Route` には常に空の送り元を渡すので、`app` を持つルールは一致しない。ファイルにある `app` は読み込んで保存し直すだけで、Settings にはアプリの欄を置かない（動かない欄は置かない）。行には「only from 〈アプリ〉: not used yet」と出す。
- **振り分け**（`RouteLinkFrom` → `OpenRoutedLink`）: ルールは `routing::Route` の順（ホストとアプリ → ホストだけ → アプリだけ、同じ種類の中では一覧の順）。行き先の Identity がプロフィールの一覧にない（または外されている `IsOmitted`）ときは振り分けない。
  - 読み込まれていないプロフィールは、このときだけ `ProfileManager::LoadProfileByPath(path, incognito=false, …)` で読み込む（ユーザーがそのルールを作ったため）。
  - **ロックされたプロフィール**（強制サインインのポリシーで `ProfileAttributesEntry::IsSigninRequired()` が true）には、ルールで窓を開かない。読み込む前と、Little／タブのどちらの道でも最初に確かめ、今日の動き（元のプロフィール）で開く。`OpenLittleWindow` は窓を直接作るので、`profiles::OpenBrowserWindowForProfile` の中のロックの確認（`profile_window.cc`、プロフィールの選択画面を出して nullptr で callback）を通らないため（2026-12-13 のレビューで修正）。
  - `OpenBrowserWindowForProfile` の callback には、そのプロフィールで最初に作られた窓が種類を問わず渡る（`BrowserAddedForProfileObserver`: 復元されたポップアップやアプリの窓、Little、シークレットが強制されているときのシークレットの窓）。通常のタブの窓でなければ、そのプロフィールの通常の窓を探し直し、なければ今日の動きで開く。引き継ぎも同じで、通常の窓でなければ何も隠さない。
  - Little のルールは、そのプロフィールの Little ウィンドウ。タブのルールは、その Space を表示しているウィンドウ → 最後に使ったウィンドウ、の順に選び（1 つの Space は 1 つのウィンドウだけなので「Move Here」にならないように）、Space を切り替えてから新しいタブで開き、`Show` と `Activate` で前に出す（引き継ぎで隠したウィンドウも戻る）。ウィンドウがなければ `profiles::OpenBrowserWindowForProfile` で開く。
  - Space がもうない、または Spaces をまだ読み終えていないときは、そのウィンドウが表示している Space に開く。
  - プロフィールを読み込めない、ウィンドウが開かないときは今日の動き（元のプロフィールの設定に従って Little か、最後のウィンドウのタブ）。
  - 制約（正直に）: 振り分けるのはアプリが**起動している間**に届いたリンクだけ。リンクで Ramosus が起動したとき（`IsProcessStartup::kYes`）は、従来の Little と同じくフックを通らない。ファイルを読み終える前に届いたリンクも振り分けない。ウィンドウが 1 つもないときに届いたリンクは、Chromium が先に元のプロフィールの空のウィンドウを作る（従来の Little でも同じ）。
- **Settings › Profiles**（フラグがオンのときだけ、`SPACING.md` の `kSpace…` に従う）:
  - 「Favorites」: プロフィールごとに Own／Shared（セグメント）。今のウィンドウのプロフィールには「· this window」。
  - 「Links from other apps」: 説明、ルールの行（「サイト → プロフィール · Space、Little window」と Edit・Remove。行の高さ 44、ボタンの間 8）、「Add Rule…」。編集の欄は Site（`NormalizeHostPattern` で確かめ、だめなら行の下に理由）、Open in profile、Space（Current Space と、そのプロフィールが読み込まれていればその Space。読み込まれていなければ「Open a window of this profile to choose one of its Spaces.」）、Little window、Add Rule／Save Rule と Cancel。
- **保存先**: ユーザーデータのディレクトリ（Local State の隣）の `Ramosus Identities.json`。キーは `link_rules`、`favorites_sharing`、`shared_favorites`、`favorites_published`、`favorites_declined`。どれもプロフィールをまたぐので、プロフィールのファイルには置かない。Local State を使わない理由: pref の登録には Chromium の `RegisterLocalState`（`chrome/browser/prefs/browser_prefs.cc`）へのパッチが要る。このファイルは `ramosus_json_file.h` で原子的に書き、Mori Sync は名前を決めた設定だけを送る（`ramosus_sync_sources.cc` にこれらのキーはない）ので同期されない。読み終える前の書き込みは無視する。
- **Favorites の共有**（Ramosus の Favorites = ピン留めしたタブ）: Shared を選んだプロフィールが 2 つ以上あるときだけ動く。
  - 動くとき: Shared のプロフィールのセッションの復元が終わったとき（`SessionRestore::RegisterOnSessionRestoredCallback`）、そのウィンドウが作られて 2 秒後（復元中なら復元の終わりを待つ）、共有のファイルを読み終えたとき、Settings で Shared を選んだとき（そのクリックの後で、読み込まれた Shared のプロフィール全部を 2 回まわす）。起動ごとにプロフィールあたり 1 回（読み込みが外れたらまた 1 回）。
  - すること（`SyncProfileFavorites`）: そのプロフィールの全ウィンドウのピン留めタブの「アドレスとタイトル」だけを集め（アドレスは `routing::ShareableFavoriteUrl` で整えたもの: http(s) だけ、ユーザー名・パスワード・`#` 以降を落とし、秘密に見えるクエリの引数（名前に token、auth、code、key、session、sig、state などを含むもの）を落とす。id はその SHA-1。ページの中を移動して `#` が変わっても同じお気に入りのまま。パスが変わると別のお気に入りになる。ピン留めした時のアドレスは Ramosus が覚えていないため）、共有グループと `MergeSharedFavorites` で統合し、足りないものを最後に使ったウィンドウにピン留めタブとして足す。足すタブは Space の復元と同じ `chrome::AddRestoredTab`（選択しない）で作るので、開くまで読み込まない作りのはず（実機では未確認）。Cookie、ログイン、履歴、パスワード、拡張機能は動かない。
  - 削除: どのプロフィールからもタブを閉じない。あるプロフィールで外したお気に入り（前回はあって今回はないもの）は、そのプロフィールでは「declined」として二度と足さない。他のプロフィールの分は残る。そのプロフィールが空のとき（復元されなかったとき）は何も declined にしない。Shared から Own に戻すと、そのプロフィールの記録（published、declined）を消し、**そのプロフィールだけが出したもの**（他のどのプロフィールの published にもない id、`routing::WithoutSoleContributions`）をグループから消す。後から加わるプロフィールには届かない。すでに受け取ったプロフィールの分（そのプロフィールの published にある）は残る。プロフィールを削除したとき（`OnProfileMarkedForPermanentDeletion`）も同じで、加えて Shared の選択と、そのプロフィールを行き先にするルールを消す（ファイルを読み終える前なら読み終えたとき）。
  - **まだないもの（正直に）**: 変更をその場で他のプロフィールへ送ること（TabStripModel の変化の監視はしていない。次にそのプロフィールが開いたときに届く）。削除を他のプロフィールへ伝えること（トゥームストーンは作らない）。同じプロフィールの 2 つ目以降のウィンドウへ足すこと（最後に使ったウィンドウだけ）。グループ内の並び順。名前を変えたお気に入りのタイトルを、すでに持っているプロフィールで書き換えること。

### 3.4 P4 を見送る理由（2026-12-13）

- **タブ単位の Identity**: Chromium では、タブ（`WebContents`）はそのウィンドウのプロフィールに属し、別のプロフィールのタブを同じ TabStripModel に入れることはできない。1 つの Space に「管理者・一般・未ログイン」を並べるには、独立したセッション（`OTRProfileID::CreateUnique` の一時プロフィール）が要る。これは開発者向けの機能で、Studio の ST4 Responsive Canvas（複数のビューポートを並べる）と同じ仕組みになる。Identity の側で別に作ると、セッションの寿命、Cookie の分離、保存しないことの保証を 2 か所で持つことになるため、ST4 で一度だけ作る。
- **作業状態の復元**: 「どこまでやったか」「次にやること」「使っていたローカルサーバ」は、既存の Activity（Space の中の作業の単位）と Rewind（過去の状態）がすでに一部を持っている。Space の側に別の記録を足すと、同じことを 2 か所で覚えることになる。Activity と Rewind との統合を設計してから作る。

## 4. Mode（Studio）との関係

- Mode は Space に覚えさせる。たとえば「Ramosus」の Space では、localhost 以外のタブでも Studio のツールバーを出す。

### 4.1 Space ごとの Developer Mode（実装済み、`kRamosusStudio`、既定はオフ）

**どのフラグが何を決めるか**

| 部分 | フラグ | フラグがオフのとき |
|---|---|---|
| Spaces ファイルの `developer` | なし（いつも読み書きする） | 読むが、使う人がいない。スイッチがないので true は書かれない |
| Create Space シートと Edit Space の「Developer Mode」スイッチ | `kRamosusStudio` と `kRamosusIdentities` の両方 | どちらかがオフなら出さない（動かないスイッチは置かない） |
| Studio が developer の Space のタブで動くこと | `kRamosusStudio` と `kRamosusIdentities` の両方 | Studio がオフなら Studio 自体が動かない（`StudioEnabled()`）。Identities がオフなら `InDeveloperSpace()` がいつも false で、Studio は以前と同じ |
| `StudioWindow` の Spaces の監視 | `kRamosusIdentities` | 登録しない |

決定（2026-12-13、レビューを受けて）: v0.4 では `kRamosusIdentities` は要らないとしていたが、「新しい動きはすべて `kRamosusIdentities` の後ろに置く」という作業の決まりに合わせ、両方のフラグが要るように変えた。Studio だけをオンにしたときの動きは、この段階の前と同じ。オーナーが Studio だけで Developer Mode を使いたいと決めたら、`InDeveloperSpace()`、`StudioWindow` のコンストラクタ、`ramosus_space_editor.cc` の 2 か所から `IdentitiesEnabled()` を外す。

- **保存**（`ramosus_spaces_core.h`）: `Space::developer`。オンのときだけ `"developer": true` を書く。古いファイルにはキーがないのでオフとして読む。`true` 以外の値（`"yes"`、`1`）はオフ。形式の版（`kFormatVersion = 1`）は変えないので、古いビルドもそのまま読める（知らないキーは無視される）。Workspace Sync では送らない（この端末だけの設定）。`SetDeveloper`／`IsDeveloper`。単体テストは `ramosus_spaces_tests` の `DeveloperMode()`（合成データ）。
- **実行時**（`ramosus_spaces.{h,cc}`）: `SetSpaceDeveloper`（変わったら保存して監視に知らせる）、`ShownSpaceIsDeveloper(browser)`（そのウィンドウが表示している Space）、`CreateSpaceWith(…, developer)`、`SpaceInfo::developer`。
- **スイッチ**（`ramosus_space_editor.cc` の `DeveloperModeRow`）: 「Developer Mode」と、その下に 1 行の説明「Shows Ramosus Studio on every site in this Space」、右端にスイッチ。Create Space シートでは Accounts の次に「Mode」の見出しを付けて置く（見出し→操作 8、グループの間 24）。説明は行に寄せる（上 2）、ラベル→操作 16、スイッチの当たり判定は 44（描くのは Settings と同じ 34×20）。VoiceOver にはスイッチが名前、説明、オンとオフを伝える（`Role::kSwitch`）。別のプロフィールの Space を作るときも選択を引き継ぐ。
- **Studio**（`ramosus_studio.cc`）: タブのウィンドウが developer の Space を表示していると、http(s) のタブはすべて Studio のタブになる（`routing::ShouldStudioRunFor`）。順番は、フラグ → http(s) だけ（特権スキームは対象外）→ DeveloperToolsAvailability ポリシー（`IsInspectionAllowed`）→ そのタブでその origin に手で「オフ」にしたもの → 手で「オン」にしたもの → Developer Mode か開発用の URL。シークレットとゲスト（通常のプロフィールでないもの）と通常のウィンドウ以外では、developer の Space とみなさない。
- **切り替え**: `StudioWindow` が Spaces の変更（Space の切り替え、スイッチ）を監視し、ウィンドウのすべてのタブで、developer かどうかが変わったものだけ評価し直す（Favorites は切り替えをまたいで残るので、ここでオンとオフが変わる）。タブを別のウィンドウへ移したときも、次のタブの変化で評価し直す。

## 5. 確かめたこと・確かめていないこと

- **2026-12-13 のレビューの修正**（Chromium 157.0.8103.78 のソースで確認）: `profiles::OpenBrowserWindowForProfile` はロックされたプロフィールで選択画面を出し callback を nullptr で呼ぶ（`profile_window.cc`）。`BrowserAddedForProfileObserver` は種類を問わず最初の窓で callback し、窓が通知の前に閉じたときは nullptr で呼ぶが、窓が作られないとき（選択画面、最初の起動の画面）は呼ばない。そのため Identity のチップの「開いている途中」は 5 秒で自然に終わる（`kOpeningTimeout`、トークンで後の開きを消さない）。`chrome::AddClosingAllBrowsersCallback`（`application_lifetime_desktop.h`。`app_controller_mac.mm` と `application_lifetime.cc` が窓を閉じ始める前に `OnClosingAllBrowsers(true)` を呼ぶ）で、終了や「すべて閉じる」の前に隠した窓を `ShowInactive` で戻し、beforeunload の「Leave site?」などが見えない窓の後ろで終了を止めないようにした（実機では未確認）。アプリが隠れている（⌘H、`[NSApp isHidden]`）間は隠した窓を戻さず、アプリが前面でないときは `ShowInactive` で戻す（`ramosus_window_events_mac.mm`）。`ProfileAttributesEntry::IsSigninRequired`、`GURL::Replacements::{ClearUsername, ClearPassword, ClearRef, SetQueryStr, ClearQuery}`、`views::kMarginsKey`（`BoxLayout` が読む）、`ui::BaseWindow::ShowInactive`。
- **確認していない危険（実機が要る）**: 引き継ぎで隠した窓の中のページは動き続ける。終了のときは上のとおり先に戻すが、終了以外で隠れた窓のタブに JavaScript の alert、権限の確認、ダウンロードや認証のダイアログが出ても、その窓は前に出ない（チップや Space の一覧からその Space を選ぶと戻る）。`WebContentsModalDialogManager`／`TabModalDialogManager` の監視は作っていない。Little やアプリの窓だけが見えている状態は「届く窓がある」とはみなさない（隠した窓の Space へはそれらの窓から行けないため）。

- **確認済み**（Chromium 157 のヘッダ）: `ProfileManager::LoadProfileByPath`、`CreateMultiProfileAsync`、`profiles::OpenBrowserWindowForProfile`、`ProfileAttributesStorage`、`ProfileAttributesEntry::{GetName, GetPath, IsOmitted}`。
- **確認済み（P2a、Chromium 157.0.8103.78 のヘッダとソース）**: `ProfileManager::GetLoadedProfiles`／`AddObserver`、`ProfileManagerObserver::{OnProfileAdded, OnProfileMarkedForPermanentDeletion, OnProfileManagerDestroying}`、`ProfileObserver::OnProfileWillBeDestroyed`、`Profile::IsRegularProfile`、`GlobalBrowserCollection::ForEach(…, Order::kActivation)` と `BrowserCollectionObserver::OnBrowserClosed`、`ui::BaseWindow::{Show, Hide, Activate, SetBounds, GetBounds, GetRestoredBounds, IsMinimized, IsFullscreen, IsVisible}`、`BrowserView::Hide` → `Widget::Hide` → `-orderOut:`、`profiles::OpenBrowserWindowForProfile`（`always_create=false` なら既存のウィンドウを `Activate` してから callback）、`display::Screen::{GetDisplayMatching, GetDisplayWithDisplayId}`、`views::Widget::GetAllOwnedWidgets`、`browser_shutdown::{IsTryingToQuit, HasShutdownStarted}`、Dock クリック時の `applicationShouldHandleReopen`（見えるウィンドウがないと新しいウィンドウを作る）。
- **確認済み（ビルドとテスト）**: `ramosus_identities.o`、`ramosus_spaces.o`、`ramosus_little.o` と、変えたヘッダを読む全オブジェクトのコンパイル。`ramosus_identity_tests`（純粋なロジック、合成データ）と `mac/tests` の契約テスト。ブラウザ全体のリンクと実機での動作は確認していない。
- **確認済み（P2b、Chromium 157.0.8103.78 のヘッダ）**: `views::ScrollView::{SetContents, ClipHeightTo, SetBackgroundColor, SetHorizontalScrollBarMode, SetDrawOverflowIndicator}`、`View::{ScrollViewToVisible, ConvertRectToTarget(RectF), NotifyAccessibilityEventDeprecated}`、`View::FocusBehavior::ACCESSIBLE_ONLY`、`ViewAccessibility::{SetName, SetDescription, SetRole}`、`gfx::Canvas::GetStringWidth`。ビルド: `ramosus_space_list.o`、`ramosus_identities.o`、`ramosus_commands.o`、`ramosus_command_bar.o`、`ramosus_spaces.o`、`ramosus_little.o` のコンパイル。`ramosus_identity_tests` の `SpaceListAndCommands()`（合成データ）と `mac/tests` の `SpaceListContractTest`。
- **確認していない（P2b、実機が要る）**: 一覧のシートの見た目（余白、スクロール、ダークモード）、↑↓ と Return と Esc の実際の動き、VoiceOver が「〈Space〉, 〈Identity〉」と選択の移動を読むか、コマンドバーの行の並び、一覧から別の Identity を選んだときの引き継ぎ。ブラウザ全体のリンクも未確認。
- **確認済み（P3、Chromium 157.0.8103.78 のヘッダとソース）**: `-[AppController application:openURLs:]` から `StartupBrowserCreatorImpl::OpenTabsInBrowser(…, IsProcessStartup::kNo, …)` までの経路（送り元の情報は渡らない）、`ProfileManager::{LoadProfileByPath, GetProfileByPath, user_data_dir, GetLoadedProfiles}`（`LoadProfileByPath` は一覧にないプロフィールでは callback を nullptr ですぐ呼んで false を返す）、`ProfileAttributesStorage::{GetProfileAttributesWithPath, GetAllProfilesAttributesSortedForDisplay}`、`profiles::OpenBrowserWindowForProfile`、`NavigateParams(BrowserWindowInterface*/Profile*, GURL, PageTransition)` と `WindowAction::kShowWindow`、`chrome::AddRestoredTab`（`pin` 引数）、`SessionRestore::{RegisterOnSessionRestoredCallback, IsRestoring}`、`BrowserCollectionObserver::OnBrowserCreated`、`base::SHA1HashString`、`base::TruncateUTF8ToByteSize`。ビルド: `ramosus_identity_links.o`、`ramosus_little.o`、`ramosus_identities.o`、`ramosus_settings.o` と、変えたヘッダ（`ramosus_little.h`、`ramosus_link_routing_core.h`）を読む `ramosus_*.o` と `startup_browser_creator_impl.o` のコンパイル。`ramosus_link_routing_tests`（`ProfileFavoritesSyncStep()` を含む、合成データ）と `mac/tests` の `LinkRulesAndSharingRuntimeContractTest`。
- **確認していない（P3、実機が要る）**: ブラウザ全体のリンク。他のアプリからのリンクが実際にルールの Identity と Space に開くか、読み込まれていないプロフィールの読み込みと最初のウィンドウ、隠れたウィンドウが前に出るか。Settings › Profiles の見た目（余白、ピルの折り返し、ダークモード）と編集の流れ。Favorites の統合がセッションの復元の後に正しい時に動くか（復元と重なって二重にならないか）、足したピン留めタブが本当に読み込まれないか、Ramosus の Activity／Today との関係。Apple Event から送り元のアプリが取れるか。
- **確認していない（オーナーの実機確認が要る）**: 引き継ぎが macOS で実際にどう見えるか（ちらつき、フォーカス）。隠したウィンドウが Dock のメニュー、Window メニュー、ウィンドウの切り替え（⌘ とバッククォート）、アプリスイッチャー、Mission Control でどう見えるか。ステージマネージャでのグループの扱い。フルスクリーンのフォールバックの見え方。他のアプリからのリンクが隠れたウィンドウに開いたとき前に出るか。終了と再起動での復元の見え方。Dia の内部の仕組み（オーナーの資料では公開ガイドの記述のみ）。
- **確認済み（4.1 Developer Mode、Chromium 157.0.8103.78 のヘッダ）**: `tabs::TabInterface::{MaybeGetFromContents, GetBrowserWindowInterface}`、`Profile::IsRegularProfile`、`ax::mojom::Role::kSwitch`、`ViewAccessibility::{SetCheckedState, SetDescription, SetIsIgnored}`、`views::Label::SetMultiLine`、`views::BoxLayout::SetFlexForView`。ビルド: `ramosus_spaces.o`、`ramosus_space_editor.o`、`ramosus_studio.o` のコンパイルと、`mac/build.sh` の全体のビルド（結果は AGENT_STATE とこの段の報告）。`ramosus_spaces_tests` の `DeveloperMode()` と `mac/tests` の `DeveloperModeContractTest`。
- **確認していない（4.1、実機が要る）**: スイッチの見た目（説明の折り返し、ダークモード、Edit Space の 300pt の幅での収まり）、VoiceOver の読み上げ、Space を切り替えたときに Studio のツールバーが実際に出たり消えたりするか、DeveloperToolsAvailability ポリシーでブロックしたときに出ないこと。

