# Ramosus 次世代ブラウジング設計仕様書

**Activity・Scene・Continuity — 「開いているページ」ではなく「進めている作業」を中心にする**

| 項目 | 内容 |
| --- | --- |
| 版 | 1.1（2026-12-12 改訂: D-02・D-07 を改め、自動の規則 §6.8 を追加。1.0 は 2026-12-11、0.1 は 2026-11-19） |
| 状態 | **設計方針は確定**（§0.3）。Phase 1–2 はこのまま実装する。Phase 3–5 は境界・データ・インターフェースを確定済みで、各ステップの着手前に該当節を改訂する |
| 入力 | 2026-11-18 オーナーのブレインストーミング「Ramosus 次世代ブラウザ構想 — 総合研究レポート」（チャットで共有。リポジトリ未収録。章ごとの対応は付録A） |
| 前提文書 | `PRD.md`, `TECH_SPEC.md`, `BEYOND_ARC.md`, `FILM_CHROME.md`, `docs/SYNC.md`, リポジトリ直下 `AGENTS.md` |
| 照合した実体 | リポジトリ `feat/material-welcome`（HEAD `1694ab4` と未コミットの Film / Beyond Arc 作業）、Chromium **157.0.8103.78** 検証ツリー `/Volumes/Development/ramosus-verify/root78/build/src` |
| 対象 | macOS Apple Silicon。`linux/ramosus/` は共有コードなので Linux / Windows のビルドは壊さない（動作検証の対象外） |

---

## 0. この仕様書の読み方

### 0.1 確度ラベル

本文の主張には次のラベルを付ける。ラベルのない記述は本書の設計そのもの。

| ラベル | 意味 |
| --- | --- |
| 【確認済】 | このリポジトリのコード、または上記 Chromium ツリーのソースで確認した事実。場所は付録B |
| 【決定】 | 本書で確定する設計判断。覆す条件を必ず併記する |
| 【初期値】 | 計測で調整する定数。フラグ／設定で変えられるように実装する |
| 【仮説】 | 価値が未検証。§18 の手順で検証してから既定を決める |
| 【未確認】 | 実装時に必ず確かめる。確かめるまでその前提でコードを書かない |

構想レポートの競合・研究に関する記述（Dia、Comet、KORA、CHI 2026、ITO など）は本書の設計根拠に使っていない。本書が依存するのは、リポジトリと Chromium ソースで確かめた事実だけである。

### 0.2 要件 ID とフェーズ

- 要件 ID は `NG-<領域>-<番号>`。領域は WS（保存基盤）, NAV（ナビゲーション）, ACT（Activity）, SCN（Scene と空間操作）, RWD（Rewind）, PTH（Path）, EVD（Evidence）, TRL（Trail）, SYN（同期）, SHR（共有）, RCP（Recipe）, AUT（自動の規則）, INT（知能）, BQ（基礎品質）, PRV（プライバシー）, PRF（性能）, A11Y（アクセシビリティ）。
- Phase 1–2 の要件は番号まで確定している。Phase 3–5 の要件は領域だけを `NG-PTH-*` のように示し、番号はその節を着手前に改訂するときに振る。
- 受け入れは `ACCEPTANCE_MATRIX.md` の新セクション「P2 — Next-gen」の C01–C15 で管理する（§17.5）。`PASS` は実機の証拠があるときだけ付ける（既存の運用と同じ）。
- フェーズ（§19）: Phase 0 = Arc parity の維持、Phase 1 = 保存基盤 + Adaptive Navigation + Activities v1、Phase 2 = Living Interface + Rewind、Phase 3 = Thought Workspace、Phase 4 = Continuity、Phase 5 = Intelligence。基礎品質トラック（§12）は並行。

### 0.3 確定した設計方針（2026-12-11）

2026-12-11、オーナーは同じ構想レポートを再掲し「この方向性で、まず設計方針を固めて文書化し、その後自律して完成まで進める」と指示した。これを本書 0.1 の承認とみなし、次を確定する。

**製品の軸（変えない）**

1. 中心は「開いているページ」ではなく「進めている作業（Activity）」。**タブは廃止せず、中心から外す**（D-01）。
2. 3 本柱 — Living Interface（Scene・Gecko Docking）、Thought Workspace（Path・Evidence・Trail）、Continuity Engine（Activity・Rewind・Sync・Ready）。土台は Arc parity（Phase 0）で、それを壊す変更は入れない。
3. **機能が増えるほど操作が減る**ことを価値基準にする。AI の存在感ではなく摩擦の削減で測る（構想 11.3, 12.1）。
4. 「予測する」より「準備する」。**利用者の操作をきっかけにした、決定的で、1 回で戻せて、目に見える規則**は、ボタンを待たずに自動で動かす（§6.8）。先の意図を推測して動くものは提案に留める（D-07、1.1 で改訂）。

**保留だった決定の確定**

| # | 確定内容 | 補足 |
| --- | --- | --- |
| D-01〜D-18 | 0.1 の内容のまま確定 | 覆す条件も 0.1 のまま有効 |
| D-06 | 端末内・構造だけの学習。**Phase 1–2 で記録するのは `last_active` のみ**なので、既定値（有効）が実際に効くのは Phase 3（Trail）以降。その節の着手時に、設定での表示・停止・消去を同時に実装し、既定値をもう一度オーナー報告に明記する | プライバシーは構造で守る（§1.4-5） |
| D-17 | 1 Space = 同時に 1 ウィンドウ。“Move Here” でタブを再読み込みせずに移す | 「最後に切り替えた方が勝つ」の解消 |
| D-16 | LLM（Layer 3–4）は**本実行の範囲外**。オーナーの再承認まで実装しない | 2026-11-18 の AI 撤去判断を維持 |
| D-02, D-07（1.1） | 2026-12-12、オーナーが「機能がメニューのボタンを押さないと発動しない。もっと自動でフックされて発動する方がよい」と指摘し、自動化の設計案を承認した（「この案で書いて」）。D-02 と D-07 を §3.3 の新しい文面に改め、§6.8 の自動の規則を追加する | 線引きを「予測かどうか」から「戻せるかどうか」に変える |

**「完成」の定義（本実行の終了条件）**

- 対象は **Phase 1–2（§19 の S0–S14、1.1 で追加した自動の規則 S14a–S14c）** と、それに対応する受け入れ C01–C10 と C16。
- 各ステップは「ユニット／ストア／契約テストが通り、`mac/build.sh` が通り、隔離プロファイルの実アプリで AX による短い確認ができた」ときに完了とする。`ACCEPTANCE_MATRIX.md` の `PASS` は既存の運用どおり実機の証拠があるときだけ付け、ネイティブ E2E（オーナーの指示で一時停止中）を要する行は「E2E 待ち」と明記する。
- Phase 3–4（S15–S18）は Phase 1–2 の完了後に続けて進めてよい。Phase 5a（S19）は Layer 2（LLM なし）に限る。Phase 5b（S20）はオーナーの承認が要る。
- 機能はすべて `BASE_FEATURE` フラグの裏に置き、受け入れが PASS になるまで既定は無効（D-08）。したがって途中で止まっても既存の操作感は変わらない。

**作業の進め方（エージェントの運用）**

| 種類 | 担当モデル | 例 |
| --- | --- | --- |
| 曖昧な課題、設計判断、Chromium との境界、原因不明の不具合、仕様の改訂 | Opus 5.5（主セッション） | Op とライフサイクルの設計、パッチ 0007–0009、正規化処理、ドッキング |
| 要件が明確な実装、定型の修正、テストの追加、文書の機械的な更新 | Sonnet 5.5（サブエージェント） | 純粋関数とそのユニットテスト、契約テスト、設定の行、UI 文言 |
| Sonnet で推論の負荷が続くとき | Opus に戻す | 2 回の試行で通らない、Chromium API の推測が必要になった |

サブエージェントには、本書の該当節、触ってよいファイル、終わりの条件（通すべきテスト）を明示して渡す。結果は必ず主セッションが差分とテスト結果で確かめてから記録する。

**全期間で守る運用上の制約**

- 画面の記録はテスト用インスタンスのウィンドウだけ（全画面のスクリーンショットは撮らない）。操作は PID を指定した AX で行い、キー入力は送らない。
- 実在の Chrome / Arc / Mori のプロファイルは使わない。合成データと隔離プロファイルだけ。
- 適用済みパッチは書き換えない。Chromium 側の変更は after-linux 0007 以降の新規パッチだけ（C9）。
- ローカルのコミットは小さく戻せる単位で行う。push・リリース・main へのマージはしない。

---

## 1. 目的

### 1.1 解く問題

いまのタブは「ページを表示する」「実行状態を保つ」「後で読むために取っておく」「常用サイトへの近道」「作業のまとまり」「切り替え」「再開の手がかり」を一つで引き受けている（構想 4.1）。その結果:

1. 閉じると失う不安から、タブがサイドバーに溜まる。
2. 前日の作業を再開するたびに、ページを探して開き直す。
3. 比較や分割表示の準備が毎回手作業になる。
4. 調査が枝分かれすると、別々の方向のタブが混ざる。

本書はタブの責任を **Page（記憶）**, **Session（実行）**, **Scene（配置）**, **Activity（作業）**, **Path（分岐）** に分け、タブをブラウザの中心から外す。**タブそのものは廃止しない**（構想 6.6 の結論）。

### 1.2 製品としての成功条件

| ID | 条件 | 測り方 |
| --- | --- | --- |
| G1 | 前日の作業に戻って「作業できる状態」になるまでの時間を、Phase 0 の手順（タブ復元・検索・開き直し）の半分以下にする | H2（§18） |
| G2 | 一日の終わりに Today に残るタブ数の中央値を Phase 0 より減らす | ラボ記録（§18.1） |
| G3 | 既存の受け入れ（A03–A10, B01, B02, B13）に回帰がない | 既存スイート |
| G4 | 自動の規則（§6.8）が外れても、利用者の現在の作業が変わらない。見ているタブと操作中のサイドバーは動かず、自動の変更はすべて 1 回の Undo で戻る。推測だけを根拠にした自動構造変更はゼロ | 契約テスト + 手動確認 |
| G5 | 同期や LLM を利用者が明示的に有効にしない限り、新機能は端末外へ何も送らない | `mac/tests/e2e/test_privacy.py`（待機中・入力中に外部接続がないことを `lsof` で確かめる既存の試験）の拡張と、契約テスト（§15.3, §17.3） |

### 1.3 非目的

- タブの完全廃止、タブを見せない UI。
- AI チャットを中心にした UI。2026-11-18 にアシスタントを撤去した判断（`FILM_CHROME.md`）を維持する。LLM は §11 の条件付きで Phase 5 に限る。
- Web ページ内部状態（未送信フォーム、JavaScript の状態、動画の再生位置）の完全な保存・復元。
- Tor Browser 相当の匿名性の提供、またはその主張（§12.2）。
- Ramosus が運営するクラウド。同期は利用者自身のサーバ（既存の Mori Sync）だけ。
- 推測に基づく Activity の自動切り替え（見ている Activity を勝手に変えること）、見ているタブの自動移動・自動クローズ。§6.8 の規則は、利用者の操作をきっかけにした決定的なものに限る。

### 1.4 全フェーズで守る約束

1. **Instant**: クリックとキー操作の経路に LLM、ネットワーク、ディスク待ちを入れない。ストアの書き込みはすべて UI スレッド外。
2. **自動は戻せるものだけ、推測は提案だけ**: 構造（どのページがどこにあるか）を変えるのは、利用者の操作と、目に見える決定的な規則（Recent の Move-to-Front、自動アーカイブ、§6.8 の自動の規則）だけ。自動の規則はすべて Op を通り、1 回の Undo で戻り、何が起きたかを表示する。
3. **失わない**: 構造を変える操作はすべて取り消せる（トーストの Undo、または Rewind）。
4. **Chromium の境界を崩さない**: サンドボックス、サイト分離、権限、Cookie とストレージの分離、`beforeunload` の確認を迂回しない。
5. **プライバシーは構造で守る**: 保存も学習も端末内。シークレットウィンドウとゲストでは何も記録しない。ページ本文は読まない（利用者が選択して Evidence に残した文字列だけが例外）。
6. **Arc parity を壊さない**: 既存のテストと操作感（Favorites、フォルダ、Today、Clear、Peek、分割、ドラッグ＆ドロップ）が通らない変更は入れない。

---

## 2. 現状の土台と、設計を縛る制約

### 2.1 いまあるもの（すべて【確認済】）

| 領域 | 現状 | 場所 |
| --- | --- | --- |
| Spaces | プロファイルごとに `Ramosus Spaces.json`（版 1）。表示中の Space のタブだけがウィンドウに生きていて、他の Space は **URL・タイトル・フォルダ連鎖・カスタム名だけ** のスナップショット。切り替え時は現在のタブを閉じ、行き先のタブを **未読み込みで 1 エントリだけ** 復元する（戻る／進むの履歴は失われる）。2 つのウィンドウで同じプロファイルを使うと「最後に切り替えた方が勝つ」 | `ramosus_spaces_core.h`, `ramosus_spaces.cc` の `Show()`, `Snapshot()`, `RestoreSavedTab()` |
| Favorites | Chromium のピン留めタブ。全 Space 共通（ウィンドウごと） | `ramosus_spaces.h` の冒頭コメント |
| フォルダ（Saved tabs） | 入れ子フォルダ。所属はタブごとのセッション extra data（`mori_folder`）に親連鎖ごと保存。**フォルダはタブが持っている間だけ存在する**（空フォルダは空白タブを中に置いて保つ）。フォルダのタブを閉じると破棄（Discard）だけで所属は残る | `ramosus_folders.h`, `ramosus_folder_session.h`, `ramosus_command_ids.cc` の `HandlePersistentTabClose()` |
| Today | フォルダ区画の直後に新しいタブが入る（新しい順）。24 時間触られないタブは自動アーカイブ。Clear は Today のタブを `CLOSE_CREATE_HISTORICAL_TAB` で閉じ、トーストで Undo | `ramosus_tab_list.cc` の `IndexForNewTab()`, `ArchiveIdleTabs()`, `ArchiveUnpinnedTabs()` |
| Archive | Library の Archive は Chromium の最近閉じたタブ（`TabRestoreService`）を表示する。**保持件数の上限は 25**（`kMaxEntries`）なので、30 枚を Clear すると古い分は Archive から消える | `ramosus_library.cc`, Chromium `tab_restore_service_helper.h:70` |
| 最近使ったタブ | Ctrl+Tab の切り替えは `GetLastActiveTimeTicks()` の新しい順 | `ramosus_tab_switcher.cc` |
| Peek | ⌥クリックで別の `WebContents` をカードに表示。「タブで開く」「分割で開く」は **同じ `WebContents` をタブ列へ移す**（`NavigateParams` に contents を渡す）ので再読み込みしない | `ramosus_peek.cc` の `Promote()` |
| 分割表示 | Chromium 157 のネイティブ分割。**1 つの分割は 2 タブまで**（`AddToNewSplit` は 1 か 2 の index だけを受け付ける CHECK）。配置は横並び `kSideBySide` か縦積み `kStacked`、比率 `split_ratio` を持つ | Chromium `split_tab_visual_data.h`, `tab_strip_model.cc:1981` |
| ドラッグ＆ドロップ | ウィンドウ内では切り離さない。行き先の解決は `ResolveSidebarDrop` に一本化。ページ上へのドロップで分割 | `ramosus_tab_drop.cc`, after-linux パッチ 0006 |
| 休止（Unload） | `TabLifecycleUnitExternal::DiscardTab(EXTERNAL)` | `ramosus_command_ids.cc` |
| サイドバーの行 | 縦タブ列のレイアウトは `mori::GetFolderRows()` に行の並びを尋ねる（パッチ 0007-ramosus-sidebar-rows）。**Mori が作ったビュー（Space 見出し、区切り、フォルダ見出し）をタブでない行として差し込める** | `ramosus_folders.cc` の `GetFolderRows()`, `linux/patches/0007-ramosus-sidebar-rows.patch` |
| 復元フック | `browser_tabrestore.cc` の `AddRestoredTab` 内で `mori::RestoreTabName()` と `mori::RestoreTabFolder()` が extra data を読む | Chromium `browser_tabrestore.cc:89-90`（Mori パッチ） |
| ページの右クリックメニュー | `mori::RestylePageMenu()` と `mori::IsMoriMenuItem()` のフックがある（パッチ 0018） | `linux/patches/0018-ramosus-context-menus.patch` |
| macOS のショートカット | `global_keyboard_shortcuts_mac.mm` の表をパッチで追加（0025, after-linux 0001） | `mac/patches/after-linux/0001-ramosus-space-shortcuts.patch` |
| 同期 | Mori Sync: 自前サーバ（Tailscale 限定）、端末間 E2E 暗号化、ハイブリッド論理時計の版、項目ごとの後勝ち。コレクションは bookmarks / boosts / theme / settings。**タブ・Favorites・フォルダは未同期** | `docs/SYNC.md`, `ramosus_sync.h` の `SyncSource` |
| 保存の部品 | `JsonFile`: バックグラウンドのシーケンスで読み、変更のたびに `ImportantFileWriter::WriteFileAtomically` で全体を書き直す | `ramosus_json_file.cc` |
| テスト | ユニット: `linux/ramosus/tests/`（`//base` と `//url` だけに依存する単体実行ファイル）。契約: `mac/tests/test_*_contract.py`（ソースを読む）。E2E: `mac/tests/e2e/`（AX と DevTools で実アプリを操作。**オーナーの指示で一時停止中**） | `linux/ramosus/tests/BUILD.gn`, `mac/tests/` |

### 2.2 設計を縛る制約

| # | 制約 | 本書への影響 |
| --- | --- | --- |
| C1 | ネイティブ分割は 2 ペインまで | Scene v1 は「1 ペイン／2 ペイン（横・縦）＋ Peek」。3 ペイン以上は Phase 2b で別パッチを検討（§7.6） |
| C2 | Space 切り替えでナビゲーション履歴が消える | ページの保存形式に戻る／進むの一覧を持たせ、Space 切り替えでも使う（§4.3, §6.6） |
| C3 | フォルダはタブがあるときだけ存在する | Anchors（フォルダ）はタブ前提のまま残す。タブを持たない保存ページは新しいストアが持つ（§4.1） |
| C4 | `GetFolderRows()` でタブでない行を差し込める | Activity の見出し、保存済みページの一覧、Resume 棚、Later 行は **Chromium パッチなし** で作れる |
| C5 | 新しい extra data キーを復元時に読むにはフック行が要る | after-linux パッチ 0007 で 1 関数呼び出しを足す（§13.4） |
| C6 | macOS のショートカットは Chromium 側の表にある | after-linux パッチ 0009 で追加（§14.1） |
| C7 | `sql::Database` はタグをコンパイル時に検証する（`tools/metrics/histograms/metadata/sql/histograms.xml` の `DatabaseTag` 一覧） | after-linux パッチ 0008 でタグ `RamosusWorkspace` を追加（§13.4） |
| C8 | Mori Sync は項目ごとの後勝ち | 同期は「ページ 1 件 = 1 項目」の細かい単位にして衝突を小さくする（§10.1） |
| C9 | 適用済みパッチは書き換えない（追記専用） | 新しい Chromium 側の変更は 0007 以降の新規パッチだけ |
| C10 | ネイティブ E2E は一時停止中 | 新しい E2E は書いておき、実行はオーナーの再開後。ユニット・契約テストと、AX だけの短い確認で進める（§17） |

---

## 3. 概念モデル

### 3.1 用語

UI の文言は製品の現状に合わせて英語。日本語は本書での呼び方。

| 本書での呼び方 | UI 表記 | 実体 | 新旧 |
| --- | --- | --- | --- |
| Space（スペース） | Space | 文脈（仕事・個人など）。光（色）とアイコンを持つ | 既存 |
| Anchor（アンカー） | Favorites / （フォルダ名） | 利用者が意図して固定した常用リソース。**自動では並び替えない**。Favorites（全 Space 共通）と、Space ごとのフォルダとその中のタブ（既存の「Saved tabs」）の総称 | 既存の総称 |
| Activity（アクティビティ） | Activity | Space の中の作業単位。ページ（Path ごと）、Scene、メモ、チェックポイントを持つ | 新規 |
| Path（道筋） | Main / （名前） | Activity の中の探索の枝。Main が必ず 1 本ある | 新規（Phase 3） |
| Page item（ページ） | — | 「どこに置かれたページか」を表す永続 ID。**ちょうど 1 つのコンテナに属する**。生きたタブと結び付くこともある | 新規 |
| Session（セッション） | Tab | Chromium のタブ（`tabs::TabInterface` / `WebContents`） | 既存 |
| Scene（シーン） | Scene | Activity の画面構成。1 ペイン／横並び／縦積み、比率、フォーカス中のペイン | 新規 |
| Recent | Today | Activity にもアンカーにも属さない普段のタブ。Move-to-Front で並ぶ | 既存の区画、並び順が新しい |
| Later（あとで） | Later | 未整理のまま取っておくページ（Triage） | 新規 |
| Archive | Archive | 閉じたページ。保持期間つき | 既存の画面、保存先が新しい |
| Checkpoint / Rewind | Rewind | ある時点の構造のスナップショットと、そこへ戻る機能 | 新規 |
| Evidence（根拠） | Evidence | 引用箇所・出典・取得日・条件・メモ | 新規（Phase 3） |
| Recipe（レシピ） | Recipe | Activity の雛形 | 新規（Phase 4） |
| Trail（経路） | — | ページ間の行き来の重み付きグラフ | 新規（Phase 3, 実験） |

### 3.2 構造

```text
Profile（通常プロファイルのみ。シークレット／ゲストには存在しない）
 └─ Space ×N ............................. 文脈。ウィンドウは 1 つの Space を表示する
     ├─ Anchors
     │   ├─ Favorites ...................... 全 Space 共通（Chromium のピン留めタブ）
     │   └─ Pinned（フォルダとそのタブ） .... Space ごと（既存）
     ├─ Activity ×N
     │   ├─ Path: Main, (分岐 …)
     │   │   └─ Page items（Kept / Loose）
     │   ├─ Scene（Path ごとに 1 つ）
     │   ├─ Note
     │   └─ Checkpoints（Space 単位で記録し、Activity でも引ける）
     ├─ Recent（Today） ..................... Move-to-Front
     ├─ Later ................................ 未整理の保管
     └─ Archive .............................. 閉じたページ（保持期間つき）

Session（タブ） ←0..1→ Page item（ページ ID は extra data `ramosus_page` でセッションに残る）
```

### 3.3 決定事項（構想 21 章の未決論点への回答を含む）

| # | 【決定】 | 理由 | 覆す条件 |
| --- | --- | --- | --- |
| D-01 | タブは廃止しない。タブ行は Anchors・開いている Activity・Recent に残る | 素早い切り替えにはタブ行が最適。問題は責任の集中であって行そのものではない（構想 6.6, 21.3） | H2 で「タブ行を減らしたほうが速い」と示されたとき |
| D-02 | （1.1 で改訂）Activity は利用者が作るほか、§6.8 の規則 AU-01 で**名前なしの Activity として自動でまとめてもよい**。自動でまとめた Activity は、利用者が名前を変えるか Keep するまで「仮」で、1 枚まで減れば Today に戻る。1.0 の文面は「利用者が明示的に作る。システムは提案するだけ」 | 2026-12-12 のオーナーの判断: ボタンを押さないと何も起きない設計では摩擦が減らない。信頼は「提案だけ」ではなく「必ず戻せる・何が起きたか見える」で守る | 自動でまとめた Activity の Undo 率が 30% を超えたとき（§6.8.4）は AU-01 の既定を「提案」に戻す |
| D-03 | Space ⊃ Activity。Activity とフォルダは入れ子にしない。Activity は Space 間を移動できる | 階層を 1 段だけ増やし、Arc の Space / Pinned / Today の型を保つ（構想 21.2） | H2/H4 でフォルダの中に Activity を置きたいという要求が繰り返し出たとき |
| D-04 | サイドバーは Anchors、**このウィンドウで開いている** Activity、Recent を出す。一時停止中の Activity は「Resume 棚」（最大 3 件）と Library に出す | 普段の画面を静かに保つ（Progressive complexity） | — |
| D-05 | Fork & Merge の UI 語は “Explore another path” / “Keep in Main” / “Close path”。Git の語（branch, merge, commit）は UI に出さない | 一般の利用者に分かる語（構想 21.4） | H4 の理解度が 70% 未満のとき語を再検討 |
| D-06 | 行動の学習は端末内・構造だけ（ページ ID、時刻、遷移の種類）。記録が始まるのは Phase 3 の Trail と Phase 5a の Ready・Reflex からで、Phase 1–2 で記録するのは各ページの `last_active`（Chromium もタブごとに持つ値）だけ。学習は設定で見える・止められる・消せる。既定は有効。LLM は既定で無効で、Phase 5b まで実装しない | プライバシーを構造で守る（構想 16.2, 21.5）。端末の外へ出ないので、PRD の「任意の連携（外部への連携）は既定でオフ」には当たらないと判断した | オーナーが学習を既定オフにすると決めたとき |
| D-07 | （1.1 で改訂）自動で構造を変えてよいのは、次の 4 つをすべて満たす規則だけ: (1) きっかけが利用者自身の操作か経過時間で、決定的に判定できる、(2) 1 回の Undo で完全に戻る、(3) 何が起きたかが画面に出る、(4) 見ているタブとサイドバーで操作中の行を動かさない。先の意図を推測するもの（どの Activity を次に開くか、など）と、削除・完全削除は自動にしない。1.0 の文面は「自動で変わるのは Move-to-Front と既存の自動アーカイブだけ」 | 予測が外れたときの不信（構想 12.4, 21.6）は、Undo・表示・規則ごとの Off で抑える。2026-12-12 のオーナーの判断 | 規則ごとに §6.8.4 の降格条件で自動から提案に戻る |
| D-08 | 機能ごとに `BASE_FEATURE` のフラグを持ち、受け入れ（C 行）が PASS になるまで既定は無効。性能は基準値との差で判定する | PRD の「計測で決める」に従う（構想 21.7） | — |
| D-09 | **Page item = タブの永続 ID**。1 件のページは 1 つのコンテナにだけ属する。同じ URL を 2 か所に置くと 2 件になる | 「同じページを複数の Activity で共有したらログイン状態は？」という問題（構想 14.2）を、タブと同じ意味論にして消す | — |
| D-10 | 新しい保存先は SQLite（`<profile>/Ramosus Workspace.db`）。JSON 全体書き直し、Chromium の保存済みタブグループ、セッションサービス単独は採らない（§4.1） | 数千件のページ、チェックポイント、イベントを部分更新でき、トランザクションで一貫性を保てる | 計測で SQLite の起動コストが予算を超えたとき |
| D-11 | 生きたタブの真実は Chromium の `TabStripModel`。ストアは `WebContents` を所有せず、タブとページ ID の結び付きだけを持つ。タブ列の順序は既存のフォルダ正規化を拡張した **1 つの正規化処理** だけが整える | TECH_SPEC の「並行するタブ／セッションモデルを作らない」を守る。正規化処理が 2 つあると互いに並べ替え合う | — |
| D-12 | Scene v1 はネイティブ分割（2 ペイン）＋ Peek。3 ペイン以上は H3 が良好なときだけ Phase 2b | C1 | H3 が良好で、3 ペイン以上の要求が強いとき |
| D-13 | Rewind が戻すのは構造（ページ、所属、配置、戻る／進むの一覧）。ページ内部の状態は戻さない。UI でそう明記する | 構想 7.3, 14.3 の制約を約束にしない | — |
| D-14 | Workspace Sync は Mori Sync の新しいコレクションとして作る。Ramosus 運営のサーバは作らない | E2E 暗号化と自前サーバの仕組みが既にある | — |
| D-15 | Share a Scene はファイルとクリップボード（Markdown）で渡す。共有用のサービスは作らない | 認証情報・私的 URL の漏洩防止を手元で完結させる | — |
| D-16 | AI は 4 層（§11）。Layer 1–2 は LLM なし。Layer 3–4 は境界と型だけ本書で決め、実装はオーナーの再承認後 | 2026-11-18 の AI 撤去判断と矛盾させない | オーナーの承認 |
| D-17 | ウィンドウごとに表示中の Space を持つ。1 つの Space を同時に表示できるウィンドウは 1 つだけ | 現状の「最後に切り替えた方が勝つ」を解消し、ページとタブの二重結び付きを防ぐ | — |
| D-18 | 保存するナビゲーションにはページ状態（PageState：フォーム入力やスクロール）を含めない。POST を含むエントリは保存しない | 長く残る保存物にフォーム内容を残さない。Chromium に除外オプションがある【確認済】 | — |

### 3.4 ページのライフサイクル

構想 4.3 の 5 状態を Chromium の実体に対応させる。

| 状態 | 定義 | Chromium での判定 | サイドバーの見え方 |
| --- | --- | --- | --- |
| Visible | 画面に出ている | アクティブタブ、または表示中の分割のもう一方 | Lens（既存のガラス） |
| Live | タブがあり、読み込み済み | `TabStripModel` にあり、`!WasDiscarded()` かつ `!GetController().NeedsReload()`【確認済】 | 通常の行 |
| Suspended | タブはあるが中身は休止 | `WasDiscarded()` または `NeedsReload()`（復元後に未読み込み） | アイコンを 60% の明るさ、ツールチップ “Resting” |
| Saved | タブはなく、ストアに戻る／進むの一覧がある | `TabStripModel` になく、`page.nav_hash` がある | Activity の「Saved」一覧の淡い行 |
| Archived | 閉じたページ。保持期間内なら戻せる | `page.container = archive` | サイドバーには出ない。Library の Archive だけ |

状態遷移:

| 元 | 出来事 | 先 | 実装 |
| --- | --- | --- | --- |
| — | 新しいタブ、リンクから新規タブ | Live | `TabStripModelObserver` の挿入通知でページを作り、ID を extra data に書く |
| Live | Sleep、メモリ逼迫、アンカーのタブを ⌘W | Suspended | 既存の `DiscardTab(EXTERNAL)` |
| Suspended | 選択 | Live | Chromium が選択時に読み込む（既存の挙動） |
| Live / Suspended（Recent） | ⌘W、Clear、自動アーカイブ | Archived | 閉じる直前にナビゲーションを保存（§4.3）し、`container = archive` |
| Live（Activity の Kept） | ⌘W | Suspended | タブは閉じずに休止させる（既存の `HandlePersistentTabClose()` の対象に Kept を加える。Favorites・フォルダのタブと同じ振る舞い）。行はその場で淡くなる |
| Live / Suspended（Activity の Loose） | ⌘W | Archived | Recent と同じ |
| Live / Suspended（Activity） | Activity を一時停止 | Saved | §6.4 |
| Saved | 行をクリック、Activity を再開 | Suspended → Live | `chrome::AddRestoredTab` にナビゲーション一覧を渡す（§6.5） |
| 任意 | Save for Later | Saved（`container = later`） | §5.3 |
| Archived | Library から復元 | Live | `AddRestoredTab` |
| Archived | 保持期間切れ、または利用者が削除 | （消滅） | 毎日の掃除（§4.5） |

自動で Live → Suspended にするときの保護【確認済】: Chromium の `DiscardEligibilityPolicy::CanDiscard(page_node, reason)` が、音声再生中、キャプチャ中、PiP、フォーム入力あり、利用者の編集あり、DevTools、通知許可などを理由（`CannotDiscardReason`）付きで返す。Ramosus が自分の判断で休止させるとき（§12.4）は理由 `PROACTIVE` でこの判定を通し、`kProtected` と `kDisallowed` は休止しない。

利用者が明示した操作のうち、タブを閉じる操作（Recent・Loose の ⌘W、一時停止、Save for Later）では、Chromium の `beforeunload` 確認がそのまま出る。一方、Kept・Favorites・フォルダのタブの ⌘W は閉じずに休止させる（既存の `DiscardTab(EXTERNAL)`）ので `beforeunload` が出ず、入力中の内容が黙って失われうる。【決定】（NG-ACT-03）そこで休止の前に `CanDiscard(page_node, EXTERNAL)` の理由を見て、`kFormInteractions` か `kUserEdits` があれば休止せず、選択だけを隣のタブへ移す（ページは生きたまま）。トースト “This page has unsaved input, so it stays open”。既存のアンカーの振る舞いにもかかわる変更なので、契約テストと A06 の再確認を伴う。

### 3.5 新しいタブの行き先（コンテナの割り当て）

タブ挿入の通知を受けたとき、次の順で最初に当てはまる規則を使う。

| 順 | 条件 | 行き先 |
| --- | --- | --- |
| 1 | セッション復元・Undo・Rewind・Activity 再開によるタブ（extra data `ramosus_page` あり） | そのページの既存コンテナ |
| 2 | Activity の見出しの “+” や、Activity を指定したコマンドから開いた | その Activity の現在の Path、Loose |
| 3 | opener（`TabStripModel::GetOpenerOfTabAt()`【確認済】）、または複製元（⌘⇧D の Duplicate Tab）が Activity A の Path P のページ | A / P、Loose |
| 4 | opener または複製元が Anchors（Favorites・フォルダ）か Recent のページ | Recent（Arc と同じく、ピン留めから開いたリンクは Today へ） |
| 5 | Peek を「タブで開く」「分割で開く」へ昇格 | Peek を開いた元ページのコンテナ（元ページが Activity なら Loose で同じ Activity） |
| 6 | ⌘T、New Tab ボタン、外部アプリからのリンク | Recent（Arc と同じ） |
| 7 | インポート | 既存どおり（フォルダ連鎖があれば Pinned、なければ Recent） |
| 8 | ドラッグ＆ドロップ | ドロップ先（§5.1 の行き先が増える） |

### 3.6 ウィンドウと Space（NG-WS-10）

- 【決定】ウィンドウごとに表示中の Space を持つ（D-17）。ウィンドウのセッション extra data `ramosus_space` に Space ID を書く（`SessionService::AddWindowExtraData`【確認済】）。復元時は after-linux パッチ 0007 のフック `mori::RestoreWindowWorkspace(browser, extra_data)` で読む（`session_restore.cc` の `CreateRestoredBrowser` は extra data を受け取っているが、Ramosus のキーを読む場所がないため）。
- 1 つの Space を表示できるウィンドウは 1 つだけ。ウィンドウ 2 で、ウィンドウ 1 が表示中の Space S を選んだら、ウィンドウ 1 を前面に出し、トースト “S is open in another window” と操作 “Move Here” を出す。Move Here は S の生きたタブを、ウィンドウ間でタブを移す Chromium の仕組み（`TabStripModel::DetachTabAtForInsertion`【確認済】と挿入）でウィンドウ 2 へ移し（再読み込みしない）、ウィンドウ 1 は別の Space を表示する。
- ウィンドウで開いている Activity の一覧（並び順つき）は window extra data `ramosus_activities`（ID の JSON 配列）に書く。
- Favorites はこれまでどおり Chromium のピン留めタブ（ウィンドウごと）。全ウィンドウ共通の Favorites は本書の範囲外。

---

## 4. データモデルと保存

### 4.1 保存先の選定

| 案 | 採否 | 理由 |
| --- | --- | --- |
| A. JSON ファイル（`JsonFile` の流儀）を増やす | 不採用 | 変更のたびにファイル全体を書き直す。ページ数千件・チェックポイント・イベントでは重い |
| B. Chromium の保存済みタブグループ（`components/saved_tab_groups`）を流用 | 不採用 | Ramosus はタブグループの意味論を使っていない（Mori は Space をタブグループから外した）。戻る／進むの一覧、Scene、Path、メモを持てない。保存と同期が Chrome の同期基盤に結び付いている |
| C. Chromium のセッションサービスだけ | 不採用 | 生きたタブしか知らない。タブのない保存ページを持てない |
| **D. 自前の SQLite（`sql::Database`）** | **採用** | 部分更新、トランザクション、WAL。Chromium の履歴 DB と同じ部品。必要なのはタグ追加のパッチ 1 本（C7） |

### 4.2 スキーマ v1（NG-WS-01）

ファイル: `<profile>/Ramosus Workspace.db`。`sql::MetaTable` で版 1（互換版 1）を持つ。`sql::DatabaseOptions` は `set_wal_mode(true)`【確認済】、既定の排他ロック。時刻は `base::Time::ToDeltaSinceWindowsEpoch().InMicroseconds()`【確認済】の整数。ID は `base::Uuid::GenerateRandomV4().AsLowercaseString()`（既存の Space と同じ）。

```sql
CREATE TABLE space (
  id        TEXT PRIMARY KEY,
  name      TEXT NOT NULL,
  icon      TEXT NOT NULL DEFAULT '',
  light     INTEGER NOT NULL DEFAULT -1,         -- 既存の Space の light と同じ意味
  pos       INTEGER NOT NULL,
  open_activities TEXT NOT NULL DEFAULT '[]',    -- 最後に表示していたとき開いていた Activity（JSON 配列）
  selected_page_id TEXT,                         -- 最後に選択していたページ
  created   INTEGER NOT NULL,
  updated   INTEGER NOT NULL
);

CREATE TABLE activity (
  id        TEXT PRIMARY KEY,
  space_id  TEXT NOT NULL REFERENCES space(id),
  title     TEXT NOT NULL,
  icon      TEXT NOT NULL DEFAULT '',
  status    INTEGER NOT NULL DEFAULT 0,          -- 0 active, 1 done
  current_path_id TEXT NOT NULL,
  note      TEXT NOT NULL DEFAULT '',            -- 4 KiB まで
  collapsed INTEGER NOT NULL DEFAULT 0,          -- サイドバーで畳んでいるか
  pos       INTEGER NOT NULL,
  created   INTEGER NOT NULL,
  updated   INTEGER NOT NULL,
  last_open  INTEGER,
  last_pause INTEGER,
  done_at    INTEGER
);

CREATE TABLE path (
  id          TEXT PRIMARY KEY,
  activity_id TEXT NOT NULL REFERENCES activity(id),
  parent_id   TEXT REFERENCES path(id),          -- Main は NULL
  title       TEXT NOT NULL,                     -- Main は 'Main'
  status      INTEGER NOT NULL DEFAULT 0,        -- 0 open, 1 closed
  forked_from_page_id TEXT,
  pos         INTEGER NOT NULL,
  created     INTEGER NOT NULL,
  updated     INTEGER NOT NULL
);

CREATE TABLE page (
  id          TEXT PRIMARY KEY,
  space_id    TEXT NOT NULL,                     -- Favorites は ''（ウィンドウ共通）
  container   INTEGER NOT NULL,                  -- 1 favorite, 2 pinned, 3 activity, 4 recent, 5 later, 6 archive
  activity_id TEXT,
  path_id     TEXT,
  kept        INTEGER NOT NULL DEFAULT 0,        -- Activity 内: 1 = Kept, 0 = Loose
  folder      TEXT NOT NULL DEFAULT '',          -- Pinned: EncodeFolderSession() の文字列（互換のため）
  pos         INTEGER NOT NULL,                  -- コンテナ内の順序（0 が先頭）
  url         TEXT NOT NULL,
  title       TEXT NOT NULL DEFAULT '',
  custom_name TEXT NOT NULL DEFAULT '',
  nav_hash    TEXT,                              -- blob.hash。Saved / Later / Archive では必須
  was_live    INTEGER NOT NULL DEFAULT 0,        -- 一時停止・切り替えの直前にタブだったか
  opener_id   TEXT,                              -- 開いた元のページ（系譜）
  prior_container INTEGER,                       -- Archive に入る前のコンテナ（復元先の提案に使う）
  prior_activity_id TEXT,
  created     INTEGER NOT NULL,
  updated     INTEGER NOT NULL,
  last_active INTEGER NOT NULL,
  archived    INTEGER                            -- container = 6 になった時刻
);
CREATE INDEX page_place ON page(space_id, container, activity_id, path_id, pos);
CREATE INDEX page_archived ON page(archived) WHERE archived IS NOT NULL;

CREATE TABLE scene (
  activity_id   TEXT NOT NULL,
  path_id       TEXT NOT NULL,
  layout        INTEGER NOT NULL,                -- 0 single, 1 side_by_side, 2 stacked
  ratio         REAL NOT NULL DEFAULT 0.5,       -- SplitTabVisualData::split_ratio と同じ意味
  start_page_id TEXT,
  end_page_id   TEXT,
  focused       INTEGER NOT NULL DEFAULT 0,      -- 0 start, 1 end
  updated       INTEGER NOT NULL,
  PRIMARY KEY (activity_id, path_id)
);

CREATE TABLE blob (                              -- 内容アドレス（SHA-256 の 16 進）
  hash TEXT PRIMARY KEY,
  data BLOB NOT NULL,
  size INTEGER NOT NULL
);

CREATE TABLE checkpoint (
  id        TEXT PRIMARY KEY,
  space_id  TEXT NOT NULL,
  at        INTEGER NOT NULL,
  reason    INTEGER NOT NULL,                    -- §8.1
  label     TEXT NOT NULL,                       -- 人が読む要約（"Cleared 12 tabs"）
  body_hash TEXT NOT NULL,                       -- blob: JSON 本体（§8.2）
  keep      INTEGER NOT NULL DEFAULT 0           -- 利用者が「残す」とした
);
CREATE INDEX checkpoint_at ON checkpoint(space_id, at);
CREATE TABLE checkpoint_ref (                    -- チェックポイントが参照するナビゲーション blob
  checkpoint_id TEXT NOT NULL,
  hash          TEXT NOT NULL,
  PRIMARY KEY (checkpoint_id, hash)
);

-- Phase 3 以降（v1 では作らない。版を上げて追加する）
-- evidence, event, trail_edge, suggestion, recipe（§9–§11 に定義）
```

整合性の規則（`WorkspaceModel` が `Apply` のたびに検査し、ユニットテストで固定する）:

1. `container = activity` ⇔ `activity_id` と `path_id` が空でない。それ以外のコンテナではどちらも空。
2. タブに結び付いていないページ（`container` が later・archive のページと、Saved の Activity・Pinned・Recent のページ）は `nav_hash` が空でない。
3. 同じ（`space_id`, `container`, `activity_id`, `path_id`）の中で `pos` は 0 から連番。
4. 1 つのページに結び付くタブは高々 1 つ（実行時の不変条件）。
5. Activity には `parent_id IS NULL` の Path がちょうど 1 本（Main）。

### 4.3 ナビゲーションの保存形式とプライバシー（NG-WS-05）

- 生きたタブのナビゲーションは、`ContentSerializedNavigationBuilder::FromNavigationEntry(index, entry, SerializationOptions::EXCLUDE_PAGE_STATE)`【確認済】で `SerializedNavigationEntry` にする。**ページ状態（フォーム入力・スクロール位置）は保存しない**（D-18）。
- `has_post_data()`【確認済】が真のエントリは保存しない。保存するエントリがなくなったら、現在の URL とタイトルだけの 1 エントリにする。
- 件数は現在位置を含めて最大 50【初期値】。超えたら現在位置から遠いものから落とす。
- blob の中身は `base::Pickle`: `int32 形式版 = 1`, `int32 選択中の index`, `int32 件数`, 各エントリの `SerializedNavigationEntry::WriteToPickle(16 KiB, &pickle)`【確認済】。
- `blob.hash` は中身の SHA-256（Mori Sync が既に使っている `crypto::hash::Sha256`）。同じ中身は 1 回だけ保存される。
- 復元は `chrome::AddRestoredTab(browser, navigations, index, selected_navigation, …, extra_data, from_session_restore=false, …)`【確認済】。extra data に `ramosus_page` を入れる。
- `file://` の URL は保存してよいが、同期（§10.1）と共有（§10.2）の対象にしない。

### 4.4 構造の変更はすべて操作（Op）を通す（NG-WS-03）

`WorkspaceModel::Apply(Op)` だけが構造を変える。利点: Undo、チェックポイントの自動取得、提案の差分表示（§11.5）、同期の変更検知、テストがすべて同じ入口を通る。

| Op | 内容 | 破壊的（前にチェックポイント） |
| --- | --- | --- |
| `CreateActivity{id, space, title, icon, pos}` | Main Path も作る | いいえ |
| `UpdateActivity{id, title?, icon?, note?, status?}` | | いいえ |
| `DeleteActivity{id}` | ページは Archive へ | **はい** |
| `MovePage{page, container, activity?, path?, kept?, folder?, pos}` | 置き場所の変更 | 3 件以上なら はい |
| `SavePage{page, nav_hash}` | タブ → Saved | いいえ |
| `ArchivePages{pages[]}` | Clear、自動アーカイブ、⌘W | 3 件以上なら はい |
| `RestorePage{page, container, …}` | Archive / Later から戻す | いいえ |
| `PurgePages{pages[]}` | Archive から完全削除（確認ダイアログ後） | **はい** |
| （複合操作）Pause / Resume | モデルの Op ではなく、`WorkspaceService` がタブの操作と `SavePage`・`UpdateActivity` を組み合わせて行う（§6.4, §6.5）。ウィンドウはモデルに入れない | 一時停止は はい |
| `SetScene{activity, path, scene}` | | いいえ |
| `CreatePath` / `SetCurrentPath` / `KeepInMain{pages}` / `ClosePath{id}` | Phase 3 | 閉じる・取り込むは はい |

- `Apply` は検査 → 変更 → 逆操作の計算 → 永続化キューへの投入 → 観測者への差分通知（`ChangeSet`: 変わった ID の集合）を行う。サイドバーは差分の行だけを更新する（TECH_SPEC の「ナビゲーションのたびの全再描画を避ける」）。
- Undo スタックはウィンドウごとに最大 50 件、メモリ上だけ。トーストの Undo はスタックの先頭を戻す。再起動後の取り消しは Rewind（§8）の役目。

### 4.5 スレッド、書き込み、起動、障害（NG-WS-06, NG-WS-07）

- **スレッド**: `WorkspaceModel` は UI スレッド。`sql::Database` は `base::ThreadPool::CreateSequencedTaskRunner({MayBlock, USER_VISIBLE, BLOCK_SHUTDOWN})` のシーケンスに `base::SequenceBound<WorkspaceStore>` で置く。UI スレッドはディスクを待たない。
- **書き込み**: 変更行をまとめ、最後の変更から 200 ms【初期値】で 1 トランザクションに書く。破壊的な操作（§4.4）と一時停止・Clear・終了時は即時に書き、チェックポイントと同じトランザクションに入れる。
- **起動**:
  1. 通常プロファイルの最初のウィンドウでサービスを作る。シークレット／ゲストでは作らず、新機能の UI も出さない（NG-WS-02）。
  2. DB を非同期に開き、blob 以外の全行を読む。読み終わるまでサイドバーは Phase 0 と同じ（Anchors と Today は `TabStripModel` から）。Activity の行は読み込み完了時に現れる。
  3. タブを結び付ける（NG-WS-04）: 復元フックが付けたページ ID（`PageTag`）を持つタブは、そのページに結び付ける。持たないタブ（機能を有効にする前からあるタブなど）は新しいページを作る（ピン留め → favorite、フォルダあり → pinned、それ以外 → recent）。
  4. 突き合わせ: `SessionRestore::IsRestoring(profile)`【確認済】が偽になってから、`was_live = 1` なのに結び付かなかったページは `was_live = 0` にする。ページは消さない（Saved のまま残る）。
- **障害**: `sql::Database::set_error_callback` で受け、`sql::IsErrorCatastrophic(code)`【確認済】なら DB を閉じ、`Ramosus Workspace.db.corrupt-<日時>` に改名（削除しない）して空の DB で再開し、トースト “Ramosus couldn't read your Activities. A copy was kept.” を出す。前日のバックアップ `Ramosus Workspace.db.backup` があれば読み込みを提案する。
- **バックアップ**: 1 日 1 回、アイドル時に `VACUUM INTO` で `Ramosus Workspace.db.backup` を作る【未確認: Chromium の SQLite ビルドと `sql::Database::Execute` で `VACUUM INTO` が使えるか。使えなければファイルのコピーを WAL のチェックポイント後に行う】。
- **掃除**（毎日、アイドル時）: 保持期間を過ぎた Archive、間引き対象のチェックポイント（§8.1）、どこからも参照されない blob（`page.nav_hash`・`checkpoint_ref.hash`・`checkpoint.body_hash` のどれにもない hash）を消す。DB の上限 256 MiB【初期値】を超えたら、古いチェックポイントから消す（`keep = 1` は最後）。
- **終了**: `ProfileObserver::OnProfileWillBeDestroyed`【確認済】で未書き込みを流して DB を閉じる。

### 4.6 既存データからの移行とロールバック（NG-WS-08）

1. DB がなく、`Ramosus Spaces.json`（版 1）がある初回起動で移行する。メタテーブルに `migrated_spaces_json_v1 = 1` を記録し、二度目は行わない。
2. Space の並び・名前・アイコン・光を `space` に入れる。表示中だった Space は、最初のウィンドウの `ramosus_space` にする。
3. 非表示の Space の `SavedTab` は 1 件ずつページにする。`folder` が空でなければ `pinned`、空なら `recent`。ナビゲーションは URL とタイトルの 1 エントリ（それ以上の履歴は元データにない）。
4. 表示中の Space の生きたタブは §4.5 の手順 3 で結び付ける。
5. `Ramosus Spaces.json` は消さない。**Phase 1 の受け入れ C05 が PASS になるまで、Space の変更を JSON にも二重に書く**（旧ビルドに戻しても Space を失わない）。C05 の PASS 後の版で二重書きをやめ、JSON は読み取り専用のバックアップとして残す。
6. フラグを無効にした（あるいは旧ビルドに戻した）ときに失うのは、Activity・Later・新しい Archive だけ。DB はそのまま残り、再び有効にすれば戻る。


---

## 5. Phase 1 — Adaptive Navigation（Anchors・Recent・Later・Archive）

対応する構想: 5 章（Move-to-Front）, 7.4（Triage Deck）, 13.7, 20 章 H1。

### 5.1 Phase 1 後のサイドバー

```text
┌ ウィンドウ行（信号機、サイドバー切替、戻る／進む／再読み込み）        既存
├ アドレス欄（Copy link）                                            既存
├ Favorites（タイル）                                  Anchor・全 Space   既存
├ Space 見出し（アイコン＋名前）                                      既存
├ Pinned: フォルダとそのタブ                           Anchor・Space ごと 既存
├ Activities（このウィンドウで開いているもの）                         新規 §6.3
│   ├ ◇ Mac購入調査   2 · 9        見出し: アイコン, 名前, 生きている数 · 保存数
│   │   Kept の生きたタブ
│   │   ─────（細線）
│   │   Loose の生きたタブ（Move-to-Front）
│   │   Saved · 9 ▸                   保存済みページの一覧（畳んだ状態が既定）
│   └ …
├ Resume 棚（一時停止中、最大 3 件）  ↻ Ramosus 開発 · 2h ／ All Activities…   新規 §6.3
├ 区切り（↓ Clear）・New Tab                                          既存
├ Today（Recent, Move-to-Front）                                      既存の行・新しい並び
├ Later · 5                         （1 件以上あるときだけ）            新規 §5.3
└ フッター: Library ｜ Spaces ｜ New…（New Activity を追加）           既存＋追加
```

- 区画の順は固定。何もない区画は行を出さない（Activity がなければ見出しも棚も出ない）。Activity を一度も使わない人には、Phase 0 とほぼ同じ画面に見える（Progressive complexity）。
- 実装は `GetFolderRows()` の並べ方を拡張する（C4）。Activity 見出し（`MoriActivityHeader`）、保存済み一覧（`MoriActivitySaved`）、Resume 棚（`MoriResumeShelf`）、Later 行（`MoriLaterRow`）は Mori のビューで、タブではない行として置く。
- ドラッグの行き先（`SidebarDrop::Target`）に `kActivity`（見出し、またはその区画の行の間）と `kLater`（Later 行。ドラッグ中だけ 0 件でも「Later」の受け皿を出す）を加える。光り方はフォルダ見出しと同じ（`BEYOND_ARC.md` の Lines of light）。判定は既存の `ResolveSidebarDrop()` に足し、点灯とドロップで同じ解決を使う原則を守る。
- **タブ列の順序の不変条件（NG-WS-09）**: `[Favorites][Pinned のフォルダ部分木][Activity A（Kept → Loose）][Activity B …][Recent]`。この順を保つのは、既存のフォルダ正規化（`FolderHeaders::ScheduleSync()`）を拡張した 1 つの処理だけ（D-11）。並べ替えは最長増加部分列を残して、`MoveWebContentsAt` の回数を最小にする。Chromium の `IDC_SELECT_TAB_0..7`（⌘1–8）はこのタブ列の順で数えるので、Favorites の位置は Move-to-Front の影響を受けない。
- **既存コードで直す箇所**: `IndexForNewTab()`（今は `IndexAfterFolders()` を返すので、新しいタブが Activity の区画に入ってしまう）を Recent 区画の先頭（Activity の区画の後）を返すように変える。区切り（Clear・New Tab）を置く `GetFolderRows()` の `add_divider()` は「フォルダ外の最初のタブの前」に置いているので、Activity のタブを数えず Recent の直前に置くように変える。

### 5.2 Recent の Move-to-Front（NG-NAV-01, NG-NAV-02）

**対象**: Recent（Today）の区画と、開いている各 Activity の Loose の区画（Activity ごとに別の区画として扱う）。Favorites、Pinned、Kept は対象外（D-07）。

**「使った」の定義**: タブが選択されてから 1000 ms【初期値】選択され続けたとき（Ctrl+Tab や ⌘⌥↓ で素通りしたタブは数えない）。そのページの `last_active` を更新する。

**動かし方**:

```text
OnActiveTabChanged(tab):
  dwell_timer を止める
  tab が対象区画にあれば dwell_timer.Start(kDwell=1000ms, Touch(tab))

Touch(tab):
  page.last_active = now
  i = 区画内での位置（0 が先頭）
  if i < kStableHead(=3):  何もしない          // 先頭付近の行き来では並びを変えない
  if SidebarBusy():        pending に積んで返す
  区画の先頭へ移す（分割中のタブは MoveSplitTo で 2 枚一緒に）

SidebarBusy() = ポインタがサイドバーの中 || タブのドラッグ中 || サイドバーにキーボードフォーカス
                || Library / Later / Rewind パネルが開いている
サイドバーが落ち着いた（ポインタが出て 400ms【初期値】、ドラッグなし、フォーカスなし）:
  pending を古い順に適用（重複は 1 回、その時点で先頭 3 件以内なら飛ばす）
```

- 先頭 3 件を動かさないのは、作業中の 2〜3 枚を行き来するたびに行が入れ替わる「動く標的」を防ぐため（構想 5.3 の弱点への対策）。
- ポインタの下の行は決して動かない。これがこの機能の最重要の約束で、E2E（§17.4 J4）で確かめる。
- 移動のアニメーションは既存のタブ移動アニメーションに任せる【未確認: 縦タブ列で `MoveWebContentsAt` がアニメーションするか。しないなら 180 ms の位置補間を `GetFolderRows` 側で足す】。視差を減らす設定では即時。
- 新しいタブは区画の先頭に入る（現状どおり）。
- 手で並べ替えた位置は、そのタブが次に「使われる」まで保つ。
- Move-to-Front は構造の変更ではないので Undo スタックに積まない。並びは生きたタブならセッション、Saved なら `page.pos` に残る。
- 設定（Settings → Tabs）: “Sort Today by” = **Recently used**（既定）／ Newest first。Newest first では `Touch()` が位置を動かさない。既定値は H1（§18）の結果で確定する【仮説】。

### 5.3 Later（Triage）（NG-NAV-03, NG-NAV-04）

**目的**: 「後で使うかもしれない」を正当な状態として扱い、整理を今すぐ決めなくてよくする（構想 7.4）。

**入れる**:

| 手段 | 動作 |
| --- | --- |
| ⌘⇧S（after-linux 0009） | 選択中のタブ（複数可）を Later へ |
| タブの右クリック → “Save for Later” | 同上（`mori::ShowTabMenu` に追加） |
| ドラッグして Later 行へ | 同上 |
| ページの右クリック → リンク上で “Save Link for Later” | タブを開かずにリンクを Later へ（`mori::RestylePageMenu` に追加） |
| コマンドバー “Save for Later” | 同上 |

- 処理: ナビゲーションを保存（§4.3）→ `MovePage{container = later}` → タブを `CLOSE_USER_GESTURE` で閉じる（`beforeunload` が出て利用者が取り消したら、そのタブは Later に入れない）。最近閉じたタブ（⌘⇧T）には積まない（二重にしない）。
- トースト: “Saved 3 tabs for later · Undo”。Undo は同じ位置にタブを戻す。
- Later は Space ごと。

**見る・出す**:

- サイドバーの “Later · 5” 行（1 件以上のときだけ）を押すと、Library が “Later” の区画で開く（Library の区画行に Later を追加する。Library の既存の仕組み、`ramosus_library.cc` を使う）。
- 一覧は保存した日で分ける（Today / Yesterday / This Week / Earlier）。行: favicon、タイトル、ドメイン、保存してからの時間。
- 行の操作: クリック → Today の先頭にタブとして開く（戻る／進むの一覧つき）。⌥クリック → Peek。右クリック → Open, Open in Peek, Move to Activity ▸（開いている Activity、最近の Activity、New Activity…）, Remove（Archive へ）, Copy Link。⇧／⌘クリックで複数選択し、まとめて Move to Activity、Make Activity from Selection、Remove。
- 自動では消さない。30 日【初期値】を過ぎたものは “Older than 30 days (14)” の見出しにまとめ、“Archive All” を出すだけ。

### 5.4 Archive を自前で持つ（NG-NAV-05, NG-NAV-06）

**理由**: いまの Archive は Chromium の最近閉じたタブ（上限 25 件）に頼っているので、Clear で 30 枚閉じると古いものが Archive から消える【確認済】。「作業は生き残るべき（Work should survive）」に反する。

- Today のタブ、Activity の Loose のタブを閉じたとき、Clear、自動アーカイブ、Later の Remove、フォルダのタブを明示的に外して閉じたとき（PRD F-03 の「明示的な削除」）では、ページを `container = archive` にしてナビゲーションを残す（`prior_container` と `prior_activity_id` も記録）。
- **既存コードで直す箇所**: Clear（`ArchiveUnpinnedTabs()`）と 24 時間の自動アーカイブ（`SidebarBar::ArchiveIdleTabs()`）は、いま「Favorites でもフォルダでもないタブ」をすべて対象にしている【確認済】。このままでは Activity のタブまで閉じてしまうので、対象を Recent のページだけに絞る。Activity の Loose は §6.1 の 7 日の規則だけに従う。
- Chromium の最近閉じたタブはこれまでどおり（⌘⇧T の挙動は変えない）。
- Library の Archive はストアから読む。日ごとの一覧、タイトル／URL の検索、復元。復元先は既定で Today。元の Activity が残っていれば “Restore to ‘X’” も出す。
- 保持期間: 30 日【初期値】。設定で 7 / 30 / 90 日 / 無期限。
- **履歴の削除に追従する**: `history::HistoryServiceObserver::OnHistoryDeletions(HistoryService*, const DeletionInfo&)`【確認済】を受け、
  - 削除範囲（期間または URL）にかかる Archive のページ、イベント（Phase 3）、Trail の辺（Phase 3）、チェックポイントを消す。
  - Activity・Later・Pinned の保存ページは「利用者が意図して残したもの」（ブックマークと同じ扱い）なので消さない。ただし `last_active` が削除範囲に入るページは、ナビゲーション一覧を現在のエントリ 1 件に縮める。
  - 「すべての期間」の削除では、すべての保存ページのナビゲーション一覧を現在のエントリ 1 件に縮める。
  - 【未確認】`DeletionInfo` から期間と URL 集合を取り出すアクセサ名。実装前にヘッダを読む。

---

## 6. Phase 1 — Activities v1（Ramosus Ready の土台）

対応する構想: 6.1, 13.1（Ready）, 13.4, 14 章, 21.1–21.3。

### 6.1 振る舞いの一覧（NG-ACT-01〜NG-ACT-08）

| 操作 | 入口 | 結果 |
| --- | --- | --- |
| New Activity | フッターの New… ／コマンドバー | 現在の Space に空の Activity を作り、見出しの名前欄を編集状態にする（既存の New Folder と同じ流れ）。中身が空なら空白タブを 1 枚 Loose で開く |
| New Activity with Tabs | タブの右クリック（複数選択可） | 選んだタブを Kept として新しい Activity へ移す |
| タブを Activity に加える | 見出しへのドラッグ、右クリック → Move to Activity ▸ | Kept として加わる |
| リンクから開いたタブ | — | opener の Activity に Loose で入る（§3.5） |
| Keep | 行の右クリック → Keep in Activity、Kept 区画へのドラッグ | Loose → Kept |
| ⌘W（Kept） | — | 休止（Suspended）。行はその場に残って淡くなる。Favorites・フォルダのタブを ⌘W したときと同じ（§3.4） |
| ⌘W（Loose） | — | Archive |
| Pause | 見出しの ⋯ → Pause ／コマンドバー | §6.4。Resume 棚に移る |
| Resume | 棚の行、Library、コマンドバーの結果（“Resume ‘X’ · 2 days ago”） | §6.5 |
| Mark as Done | 見出しの ⋯ | 一時停止して `status = done`。棚から消え、Library の Activities → Done に残る。Resume すれば `active` に戻る |
| Move to Space ▸ | 見出しの ⋯ | 一時停止 → `space_id` を変更。行き先の Space を開いたウィンドウでは棚に出る |
| Delete Activity… | 見出しの ⋯ | 確認ダイアログ → チェックポイント → ページは Archive → トーストの Undo |
| Rename / Change Icon | 見出しをダブルクリック、⋯ | Activity カード（§6.7）が開く |

- **Kept と Loose（NG-ACT-02）**: Activity は Space の縮小版として振る舞う。Kept は「この作業に必要と決めたもの」（Arc の Pinned に当たる）、Loose は「作業の途中で開いたもの」（Arc の Today に当たる）。利用者は一枚ずつ整理しなくてよく、残したいものだけ Keep する（Organize without organizing）。
- **Loose の自然な整理（NG-ACT-08）**: Loose のページは、7 日【初期値】使われないと Archive に入る（Activity が開いていても一時停止中でも同じ）。Kept は自動では動かない。設定 “Forget loose Activity pages after” = 3 / 7 / 14 / 30 日 / Never。
- Kept になる自動の条件は §6.8 の AU-06 だけ（別々の 3 日に使った Loose のページ）。Scene のペインに使われているページは、Loose でもアーカイブしない。
- 上の表の「入口」は手動の入口。同じ結果を自動で起こす規則は §6.8 にまとめる（作る・名前・一時停止・再開・Later・Keep・Focus・横並び・休眠）。

### 6.2 データ上の振る舞い

- Activity を作ると `path`（Main）と `scene`（single）を作る。
- ページの順序は Kept 区画と Loose 区画それぞれで `pos` を持つ。Loose 区画は Move-to-Front（§5.2）。
- 開いている状態はウィンドウ単位で、window extra data `ramosus_activities` に残る（§3.6）。全部のタブを 1 枚ずつ閉じても、Pause するまで見出しは残る（Saved 一覧だけの Activity になる）。

### 6.3 サイドバーでの見え方（NG-ACT-06）

**見出し（`MoriActivityHeader`, 高さ 32 px）**

- 左から: Lucide アイコン（既定 `layers`、Space と同じアイコン表から選べる）、名前（13 px、太字）、数（“2 · 9” = 生きているタブ数 · 保存済み数、静かな色）。
- ホバーで右端に “+”（New Tab in Activity）、“⋯”（メニュー）、畳む矢印。
- クリック: 開いていればその Activity の最後に選んだタブ（Scene があれば Scene のフォーカス側）を選ぶ。畳む矢印で畳む（`activity.collapsed`）。
- 開いている Activity の行の左端に、細い光の線を引いて区画のまとまりを示す（`BEYOND_ARC.md` の次の候補だった “Branches” の光の線を、Activity の境界に使う）。
- AX: 役割はグループ見出し。名前 “Activity Mac購入調査, 2 open, 9 saved”。

**生きたタブの行**: Chromium のタブ行のまま。Kept と Loose の間に細線（Kept が 0 枚なら出さない）。

**保存済み一覧（`MoriActivitySaved`）**: タブになっていないページ（再開時に 12 件の上限を超えた分、Later や同期から移ってきた分、Keep in Main のコピーなど）の一覧。既定は “Saved · 9 ▸” の 1 行。開くと Kept を先に、次に Loose を `last_active` の新しい順で、最大 8 行【初期値】まで出し、残りは “+N more”。行は 28 px、淡い表示。クリックでタブとして復元（Live）して生きたタブの区画へ移る。⌥クリックで Peek。

**Resume 棚（`MoriResumeShelf`）**: 一時停止中の Activity を最大 3 件。順位は Phase 1 では `last_pause` の新しい順、Phase 5 で Ready の順位付け（§11.2）に置き換える。行: ↻ アイコン、名前、経過時間（“2h”, “Yesterday”）。末尾に “All Activities…”（Library の Activities 区画を開く）。棚は畳める。

**Library の Activities 区画（NG-ACT-07）**: 既存の Library に “Activities” を追加。Active / Done の切り替え、検索（名前、メモ、ページのタイトル／URL）、最後に作業した日時。行から Resume、Rename、Delete。

### 6.4 一時停止（Pause）の手順（NG-ACT-04）

```text
Pause(A, window W):
  1. Checkpoint(space, reason = pause)                    // §8
  2. Scene を記録（§7.1）
  3. A に結び付いたタブを、タブ列の後ろから順に:
       nav = Serialize(tab)                                // §4.3（ページ状態なし）
       SavePage{page, nav_hash}; page.was_live = 1
  4. それらのタブを CloseWebContentsAt(i, CLOSE_USER_GESTURE) で閉じる
  5. 閉じたことは TabStripModelObserver の削除通知で数える（beforeunload の確認は非同期で、
     利用者がいつ答えるか分からないため、タスク 1 回分の待ちでは判定しない）:
       結び付いたタブが 0 枚になったら W の ramosus_activities から A を外す
       「結び付いたタブが 1 枚でもある Activity は開いている」を規則にする。利用者が
       beforeunload で閉じるのを取り消したタブは残り、A は開いたまま（Saved も更新済みなので害はない）
       3 秒【初期値】たってもタブが残っていれば、トースト “1 tab is still open”
  6. A.last_pause = now。DB へ即時書き込み（§4.5）
  7. トースト “Paused ‘A’ · Undo”（Undo = Resume）
```

- 一時停止で最近閉じたタブ（⌘⇧T）には積まない（`CLOSE_CREATE_HISTORICAL_TAB` を付けない）。戻す手段はトーストの Undo、Resume、Rewind。

### 6.5 再開（Resume）の手順と予算（NG-ACT-05）

```text
Resume(A, window W):
  前提: A.space == W の Space（違えば W をその Space に切り替えてから）
        A が別のウィンドウで開いていれば、そのウィンドウを前面に出して終わり
  path  = A.current_path
  scene = scene(A, path)
  targets = [scene の start と end（あれば）]
            + was_live = 1 のページ（pos 順）
            を重複なく、最大 12 件【初期値】
  for p in targets:
     AddRestoredTab(W, nav(p), index = A の区画の末尾, selected_navigation = nav.selected,
                    select = false, pin = false, extra_data = {ramosus_page: p.id})
     → p とタブを結び付ける（この時点では Suspended）
  scene が 2 ペインで両方復元できたら:
     RestoreSplit(split_tabs::SplitTabId::GenerateNew(), {i_start, i_end},
                  SplitTabVisualData(layout, ratio))
  フォーカス側のタブを ActivateTabAt → Chromium が読み込む
  W の ramosus_activities に A を追加。A.last_open = now
```

- 選ばれたタブだけが読み込みを始め、残りは未読み込みのまま（触ると読み込む）。再開の重さは「構造を戻す」ことに限られ、ネットワークの待ちは利用者がページを見るときに一枚ずつ起きる。
- 【未確認】復元直後の未読み込みタブが、表示中の分割の非アクティブ側に置かれたとき自動で読み込まれるか。読み込まれないなら、分割を作った直後に `GetController().LoadIfNecessary()` を呼ぶ。
- 予算（§16）: ページ 12 件・分割 1 つの再開で、クリックからフォーカス側の読み込み開始まで UI スレッド 60 ms 以内（p95）【初期値】。
- Ready（構想 13.1）の Phase 1 版はこの手順そのもの: **予測ではなく、保存された構成を即座に戻す**（構想 12.3「予測するより準備する」）。

### 6.6 Space の切り替えと Activity（NG-ACT-10）

- 離れる Space: 開いている Activity は §6.4 の 2〜4（チェックポイントは Space 切り替えにつき 1 回）を行い、`space.open_activities` に並び順ごと記録する。既存の `Snapshot()` は「Favorites 以外のすべてのタブ」を取っているので、Pinned と Recent だけを取るように変え、Activity のタブは Activity として保存する。Pinned と Recent は既存どおり保存するが、保存形式は §4.3 のナビゲーション一覧になる（**これで Space 切り替えで戻る／進むの履歴が消える問題（C2）が直る**）。
- 来る Space: Pinned と Recent を復元し（既存の手順。ナビゲーション一覧つき）、`space.open_activities` の Activity を §6.5 で再開する。トーストは出さない。
- 選択していたページは `space.selected_page_id` で戻す。

### 6.7 Activity カード（NG-ACT-09）

見出しのダブルクリックか ⋯ → Edit で開く、ガラスのポップオーバー（`ramosus_space_editor.cc` と同じ作り）。

- 名前欄、アイコンの格子（`mori::spaces::kSpaceIcons` と同じ 40 個）。
- 数字: Kept / Loose / Saved の件数、作った日、最後に作業した日時。
- Note: 複数行テキスト（4 KiB まで）。Activity 全体のメモ。
- 入口: “Rewind…”（Phase 2）、“Paths”（Phase 3）、“Evidence”（Phase 3）、“Share Scene…” と “Save as Recipe…”（Phase 4）。その Phase までは出さない。
- 変更はその場で反映（既存の Edit Space と同じ）。Esc か外側のクリックで閉じる。

### 6.8 自動の規則（Auto Rules、NG-AUT-01〜NG-AUT-12、1.1 で追加）

2026-12-12 のオーナーの指摘（「ボタンをわざわざ押さないと発動しない。もっと自動でフックされて発動する方がよい」）を受けた節。§6.1・§7.7・§11.3 の機能を、メニューを待たずに利用者の普段の操作から起こす。線引きは D-07（1.1）の 4 条件。

#### 6.8.1 自動化の 4 段階（NG-AUT-01）

| 段階 | 条件 | 当てはまるもの |
| --- | --- | --- |
| A 黙って自動 | 記録だけで、見た目の構造を変えない | ページの結び付け、ナビゲーションの保存、Scene の記録、チェックポイント（実装済み） |
| B 自動 ＋ 事後の表示 | D-07 の 4 条件をすべて満たす | AU-01〜AU-07, AU-09。昇格後の AU-08 |
| C 提案 | 推測の要素が強い、または画面の配置が大きく変わる | AU-08 の初期状態、Reflex R4（§11.3） |
| D 手動だけ | 戻すのが重い | Activity の削除、Archive の完全削除、Rewind の Restore Here |

すでに自動のもの（変更なし）: Move-to-Front（§5.2）、Today の 24 時間の自動アーカイブ、Loose の 7 日の整理（§6.1）、リンクから開いたタブの Activity への割り当て（§3.5）、Activity の外のタブを選んだときの Focus の解除（§7.7）。

#### 6.8.2 規則（NG-AUT-02〜NG-AUT-10）

| ID | 名前 | きっかけ【初期値】 | 結果（Op） | 表示（英語。付録C に追記） | 既定 | 段階 |
| --- | --- | --- | --- | --- | --- | --- |
| AU-01 | まとめる | Today で、同じ opener のページから 30 分以内に開いたタブが 3 枚以上になった。opener が Favorites・フォルダ・Pinned のときは子だけ、Today のときは opener も含める。新しいタブのページは数えない | 名前なしの「仮」Activity を作り、対象を Loose で移す（`CreateActivity` + `MovePage` を 1 つの一括として。3 件以上なのでチェックポイントも取る） | “Grouped 4 tabs as ‘<name>’ · Undo” | 自動 | 2 |
| AU-02 | 名前 | Activity が AU-01 で作られた、または手動の New Activity で名前が空のまま確定した | 次の順で最初に得られたものを名前にする（`UpdateActivity`）: (1) opener の URL が既定の検索エンジンの結果ページなら検索語（`TemplateURLService::GetDefaultSearchProvider()` と `TemplateURL::ExtractSearchTermsFromURL()`【確認済：宣言】）、(2) opener のタイトル（40 文字で切る）、(3) 対象ページに共通する登録可能ドメイン、(4) “Untitled Activity”。名前欄は普段どおり編集でき、ダイアログは出さない | AU-01 の表示に含める | 自動 | 1 |
| AU-03 | 一時停止 | 開いている Activity のどのタブも 4 時間選ばれていない（判定はウィンドウが前面にあり、直近 60 秒に入力があるときだけ）。または、その Activity を表示しているウィンドウが閉じられた（アプリの終了は除く: `browser_shutdown::IsTryingToQuit()`） | §6.4 の Pause と同じ（チェックポイント → 保存 → タブを閉じる）。`DiscardEligibilityPolicy::CanDiscard(..., PROACTIVE)` が `kProtected` / `kDisallowed` を返すタブ（音声・キャプチャ・PiP・フォーム入力あり など、§3.4）が 1 枚でもあれば、その回は見送る | “Paused ‘<name>’ · Undo”（ウィンドウを閉じたときは表示しない。次に開いたとき棚に出る） | 自動 | 1 |
| AU-04 | 再開 | アドレスバー・コマンドバー・リンクから開いた URL が、一時停止中の Activity X の保存済みページと一致した（フラグメントを除いて比較） | X を §6.5 の手順で再開する。いま開いたタブは閉じずに選択したまま X の該当ページとして結び付け（重複ページを作らない）、行は X の区画へ移る。他のページは未読み込みのタブで戻す | “Resumed ‘<name>’ · Undo” | 自動 | 1 |
| AU-05 | Later へ | 24 時間の自動アーカイブの対象のうち、**背景で開いたまま一度も選ばれていない**タブ | Archive ではなく Later へ（`MovePage{container = later}`）。「一度も選ばれていない」は `PageTag` の実行時の印で判定し、再起動をまたいで分からないものは Archive（従来どおり）に倒す | 自動アーカイブのトーストに “· 3 saved for Later” を足す | 自動 | 1 |
| AU-06 | Keep | Loose のページを、別々の 3 日（端末の地方時）に 1 秒以上使った（Move-to-Front と同じ滞在の判定） | Kept にする（`MovePage{kept = true}`） | 行に “Kept” の小さな印を 3 秒出す（トーストは出さない）。行の右クリックの “Let Loose” で戻せる | 自動 | 2 |
| AU-07 | Focus | 同じウィンドウで 10 分間、Activity A の中のタブだけを選び続けた（A のタブが 3 枚以上、この間に A の中で 3 回以上選んだ） | §7.7 の Focus に入る（表示だけ。何も閉じず移さない） | 要約行に “Focused on ‘<name>’ · Exit” | 自動 | 2 |
| AU-08 | 横並び | §11.3 の R1（分割していない 2 枚を 90 秒以内に 4 回以上交互に選んだ） | 提案のチップ “Compare side by side”。押すと横並びにする。**3 回受け入れると自動に昇格**し、以後は直接横並びにする | 昇格後は “Side by side · Undo” | 提案 | 3 |
| AU-09 | 休眠 | 一時停止中の Activity が 14 日触れられていない | 構造は変えない。Resume 棚から外し、Library の Activities で “Resting” の見出しにまとめる（表示の規則だけ。Done にはしない） | なし | 自動 | 1 |

- 「段階」は導入の順（§6.8.6）。Reflex の R1–R4（§11.3）との関係: R1 → AU-08、R2 → AU-04、R3 → AU-01（きっかけを 4 枚から 3 枚にし、提案ではなく自動にする）、R4 は提案のまま残す（AU-05 が溜まりの多くを先に減らすため）。
- 仮の Activity（AU-01）: 見出しの名前を淡く表示する。利用者が名前を変えるか、どれかのページを Keep すると仮でなくなる。仮のあいだに Loose が 1 枚まで減ったら、残りを Today に戻して Activity を消す（`DeleteActivity` ではなく、AU-01 の一括の逆操作として扱う。ページは消えない）。

#### 6.8.3 表示と取り消し（NG-AUT-11）

- 自動の構造変更は、どれも 1 つの Op の一括として `WorkspaceService::Apply` を通す。逆の Op はウィンドウごとの Undo の積み重ねに載り、トーストの “Undo” と ⌘Z（サイドバーにフォーカスがあるとき）で戻る。3 件以上動く規則は §8.1 の `bulk` のチェックポイントも取るので、トーストが消えた後も Rewind で戻せる。
- 表示は既存のトースト（Clear と同じもの）を使う。自動の構造変更のトーストは 3 分に 1 回まで。上限に当たった規則はその回は**動かない**（黙って動かすことはしない）。次の判定の機会に回す。
- 行の右クリックに “Why is this here?” を足す。そのページを最後に動かした規則と時刻（“Grouped automatically · 10:42”）を出し、その場で “Undo” と “Don't do this again”（その規則を Off）を選べる。記録はウィンドウごとの実行時の直近 50 件だけで、保存しない。

#### 6.8.4 モード、昇格、降格（NG-AUT-12）

- 規則ごとに Off / Suggest / Auto を持つ（Settings → Tabs → “Automatic organizing”、§14.4）。Suggest のときは §11.3 のチップで同じ結果を提案する。
- 昇格: Suggest の規則は、14 日以内に 3 回受け入れられ、その間に一度も断られなければ Auto に上がる。昇格するのは AU-01・AU-04・AU-08 だけ。
- 降格: Auto の規則が 7 日以内に 2 回 Undo されたら Suggest に戻り、一度だけ “Ramosus will ask before grouping tabs” のように知らせる。D-02 の覆す条件（AU-01 の Undo 率が 30% 超）は、端末内のこの記録で判定する。
- 記録はスキーマ v2 の `suggestion` 表（§11.3）に `mode INTEGER, undone INTEGER, last_undone INTEGER` を足して持つ。AU-06 の日数は `page` 表に `use_days INTEGER, last_use_day INTEGER` を足す。どちらも構造の記録（ページ ID と回数）だけで、URL や本文は持たない。
- Privacy → “Learn from how I use Ramosus” が Off のとき（D-06）: 昇格・降格をしない（モードは既定か利用者の選んだもののまま）。AU-06 は日数を記録できないので動かない。

#### 6.8.5 守ること

1. 見ているタブを閉じない・中身を替えない・選択を外さない。行の位置が変わるのは AU-01・AU-04 だけで、それも `SidebarBusy()` のあいだは待つ。いまの `SidebarBusy()` が見るのは「ポインタがサイドバーの上にある」「フォーカスがサイドバーの中にある（名前の編集を含む）」の 2 つ【確認済：`ramosus_recent_order.cc`】。ポインタがサイドバーの外にあるドラッグ中の判定はないので、段階 2 で足す【未確認：判定に使える API】。
2. Favorites・フォルダ・Pinned・Kept のページを自動で動かさない（AU-06 は Loose → Kept の向きだけ）。
3. 削除と完全削除（`DeleteActivity`, `PurgePages`）を自動の規則から呼ばない。
4. シークレットとゲストでは動かない（`WorkspaceService` がないので自然にそうなる。§15.3 の契約テストで固定）。
5. ネットワーク・LLM・ページ本文を使わない。判定に使うのは opener、選ばれた時刻と回数、コンテナ、URL の一致（AU-04）だけ。
6. 判定は `ramosus_workspace_core.h` の純粋関数（入力は構造と時刻）にして、ユニットテストで固定する。

#### 6.8.6 実装と導入の順序

- 新規 `linux/ramosus/ramosus_auto_rules.{h,cc}`: ウィンドウごとの観察者。`WindowTracker` が既に受けている出来事（タブの挿入と opener、選択、滞在 1 秒、取り外し、ウィンドウを閉じる）と 60 秒のタイマーで判定し、Op を `WorkspaceService::Apply` に渡し、トーストを出す。規則の判定は core の純粋関数 `ClusterToGroup`, `NameForActivity`, `PauseDue`, `MatchPausedPage`, `LaterInsteadOfArchive`, `KeepDue`, `FocusDue`, `AlternationDue`, `RestingActivities`。
- フラグ `RamosusAutoRules`（依存: Activities）。規則ごとのモードは設定で、フラグは全体のスイッチ。
- 受け入れは C16（§17.5）。導入の順:
  - **段階 1**（S14a）: AU-02 名前、AU-05 Later へ、AU-03 一時停止、AU-04 再開、AU-09 休眠。
  - **段階 2**（S14b）: AU-01 まとめる、AU-06 Keep、AU-07 Focus。“Why is this here?”。
  - **段階 3**（S14c）: AU-08 横並びと、提案のチップ（§11.3 の表示を前倒しで作る）、昇格・降格。
- 契約テスト（§17.3 に追加）: `ramosus_auto_rules.cc` が `DeleteActivity` / `PurgePages` / ネットワーク API を含まない、構造を変える経路がすべてトーストと Undo を通る、`SidebarBusy` を確かめてから並べ替える。

---

## 7. Phase 2 — Living Interface（Scene と空間操作）

対応する構想: 7.2（Magnetic Scenes）, 8.2（Gecko Docking）, 8.3（Local Controls）, 8.4（Responsive Folding）, 8.5（Peripheral Signals）, 20 章 H3。

### 7.1 Scene v1（NG-SCN-01）

- Scene は（Activity, Path）ごとに 1 つ: `layout`（single / side_by_side / stacked）、`ratio`、`start_page_id`、`end_page_id`、`focused`。
- 記録: Activity のページを含む分割ができた・変わった・解けたときに `SetScene` する。通知は `TabStripModelObserver::OnSplitTabChanged(const SplitTabChange&)`【確認済】。比率の変更は、ドラッグの途中（`UpdateSplitRatio` の `is_intermediate = true`【確認済】）は記録せず、確定時だけ記録する。
- 復元: §6.5 の `RestoreSplit`【確認済】。
- **分割の 2 枚は同じコンテナ（Activity なら同じ Activity の同じ Path）に置く**: 違うコンテナのタブ同士で分割したら、ドラッグしてきた方を、もう一方（元のページ）のコンテナへ移す。既存のドラッグ分割の「ページ側の Favorites／フォルダに加わる」（`BEYOND_ARC.md`）を一般化した規則。例外は Compare Paths（§9.1）の比較中だけで、そのときは同じ Activity の違う Path のページを並べ、Scene には記録しない。
- Peek は Scene に保存しない（一時的な表示のまま）。

### 7.2 Gecko Docking — Peek を貼る（NG-SCN-02）

**体験**: Peek のカードをつかんで、ページの左右か下の縁へ寄せると、その半分が曇りガラスになり（既存の分割ドロップと同じ見た目）、放すとその位置に貼り付く。もう一度つかんで引き剥がせば、Peek に戻る（§7.3）。Peek、分割、タブの移動、配置の変更が同じ手の動きでつながる（構想 7.2）。

**仕様**:

| 項目 | 値 |
| --- | --- |
| つかむ場所 | カード上端の 24 px の取っ手（ホバーで現れる細いガラスの帯）。いまの丸いボタン（閉じる・タブで開く・分割で開く）は残す |
| 吸着帯 | ページ領域の左右それぞれ幅 22%、下 22%【初期値】 |
| 吸着中の表示 | 対象の半分を曇らせ、ガラスのカード “Opens here” と “The page you were on” を出す（`ramosus_tab_drop.cc` の曇りガラスの半分を再利用） |
| 放したとき | 左 → 左ペイン、右 → 右ペイン、下 → 縦積みの下ペイン |
| 吸着帯の外で放す | カードが中央へ戻る（220 ms、ease-out）。何も変えない |
| Esc | ドラッグを取り消し、カードは元へ |
| アニメーション | 吸着 160 ms。視差を減らす設定では、曇りもカードも即時 |
| Undo | トースト “Docked · Undo”。Undo は §7.3 と同じ手順で Peek に戻す（再読み込みなし） |

**実装**:

1. 放した位置から側と配置を決める。
2. 既存の `PeekView::Promote(WindowOpenDisposition::NEW_SPLIT_VIEW)` で、**同じ `WebContents` を**タブ列へ移して分割にする（再読み込みしない【確認済: `Promote()` は contents を `NavigateParams` に渡す】）。
3. 側の調整: `NEW_SPLIT_VIEW` が新しいタブをどちら側に置くか【未確認】。左にしたいのに右に来たら `ReverseTabsInSplit(split_id)`【確認済】。下なら `UpdateSplitLayout(split_id, kStacked)`【確認済】。
4. 元のページが Activity にあれば、貼ったページは同じ Activity の Loose になり（§3.5 の規則 5）、Scene が記録される。

**再読み込みしないことの確かめ方**（E2E と手動の両方で使う）: フィクスチャのページが読み込み時に `window.__probe = crypto.randomUUID()` を置く。操作の前後で DevTools から値を読み、変わっていなければ再読み込みしていない。

### 7.3 引き剥がす — 分割のペインを Peek に戻す（NG-SCN-03）

- 分割の各ペインの上端にホバーすると取っ手が出る（Local Controls）。つかんでページの中央へ引くと、そのペインがカードになって浮き、放すと Peek になる。
- 実装: `RemoveSplit(split_id)`【確認済】→ `DetachWebContentsAtForInsertion(index)`【確認済】で `std::unique_ptr<content::WebContents>` を取り出し、新しく作る `PeekView::Adopt(std::unique_ptr<content::WebContents>)` に渡す。`Adopt` は既存の `Open()` と同じく delegate と WebView を設定する（`PreviewTab::Adopt` で付けるタブヘルパーは、元がタブなので付いたまま）。
- 【未確認】`DetachWebContentsAtForInsertion` の後、タブ単位の機能（TabFeatures）が壊れずに再昇格できるか。最初に試作して、再昇格後の favicon、タイトル、音声表示、権限の吹き出しを確認する。
- ページ ID: 浮いている間ページはどのタブにも結び付かないが、ページ自体（コンテナ）は残す。Peek を閉じたら、Kept なら Saved、Loose なら Archive（⌘W と同じ）。

### 7.4 キーボードとアクセシビリティ（NG-SCN-04, A11Y）

| 状況 | キー | 動作 |
| --- | --- | --- |
| Peek が開いている | ⌃⌘← ／ ⌃⌘→ ／ ⌃⌘↓ | 左／右／下に貼る |
| 分割にフォーカス | ⌃⌘← ／ ⌃⌘→ | フォーカス中のペインを左／右へ（必要なら `ReverseTabsInSplit`） |
| 分割にフォーカス | ⌃⌘↓ | 縦積みにして、フォーカス中のペインを下へ |
| 分割にフォーカス | ⌃⌘↑ | フォーカス中のペインを Peek に浮かせる（§7.3） |
| 分割も Peek もない | ⌃⌘→ | 直前に見ていたタブと横並びにする（既存のドラッグ分割の「The page you were on」と同じ相手） |

- これらのキーは after-linux 0009 で `global_keyboard_shortcuts_mac.mm` に足す。既存の割り当てと衝突しないことを契約テストで確かめる（§14.1）。
- Peek のカードには AX の操作 “Dock Left”, “Dock Right”, “Dock Bottom” を、分割のペインには “Float” を付ける。
- 視差を減らす設定（NG-SCN-08）: ドッキング、引き剥がし、Focus、Peripheral Signals のすべてで、アニメーションなしで同じ結果になる（`gfx::Animation::PrefersReducedMotion()`。既存のコードと同じ判定）。

### 7.5 Local Controls（NG-SCN-05）

操作を、操作する物のすぐそばに置く（構想 8.3）。

- 分割の境目: ドラッグを放したとき、比率が 1/3・1/2・2/3 の ±0.02 以内なら、その値に吸着させる（確定時の `UpdateSplitRatio` を受けて、吸着値で `UpdateSplitRatio` をもう一度呼ぶ）。
- 境目のダブルクリックで 0.5 に戻す【未確認: Chromium の分割の境目のビューにダブルクリックを足すにはパッチが要るか。要るなら Phase 2 の後半で 0010 として追加】。
- ペイン上端の取っ手（§7.3）。Activity 見出しのホバー操作（§6.3）。

### 7.6 3 ペイン以上（Phase 2b、条件付き）

- H3 が良好で、3 ペイン以上の要望が繰り返し出たときだけ着手する（D-12）。
- `MultiContentsView` の `contents_container_views_` は可変長の配列だが、Chromium の分割は 2 枚を前提に書かれている【確認済: テスト補助が `[0]` と `[1]` だけを使い、`AddToNewSplit` は 2 枚までを CHECK】。新しい after-linux パッチで格子配置を足すか、Ramosus 独自の Scene ビューを作るかを、着手時に試作で比べる。本書ではデータ形式（`scene` に `panes` の配列を持てるよう版 2 で拡張）だけを予約する。

### 7.7 Focus（Responsive Folding）（NG-SCN-06）

- 入口: Activity 見出しの ⋯ → “Focus on This Activity”、コマンドバー “Focus”。
- 効果: サイドバーに、Favorites（小さいタイル 1 列）、その Activity の区画（開いた状態）、そして他の区画ごとに 1 行の要約（“Pinned 6 · Today 12 · 2 other activities”）だけを出す。要約行を押すか 300 ms 押さえると、その区画だけが一時的に開く。
- 何も閉じず、何も移さない。視覚的な密度を変えるだけ（構想 8.4）。
- Activity の外のタブを選ぶと自動で解除。ウィンドウごとの実行時状態で、保存しない。
- 畳む・開くは 220 ms。視差を減らす設定では即時。

### 7.8 Peripheral Signals（NG-SCN-07）

- 拾う出来事: ダウンロードの完了（`download::DownloadItem::Observer::OnDownloadUpdated`【確認済】で完了を検出し、そのダウンロードを始めたページへ結び付ける）、見えていないタブでの音声の開始（`WebContentsObserver::OnAudioStateChanged`【確認済】）。
- 見せ方: その行（区画が畳まれていれば Activity 見出し）が、フィルムのスペクトルの縁を 1 回だけ 600 ms 光らせ、見るまで小さな点を残す。トーストは出さない。
- 危険なダウンロードやブロックの警告は、Chromium の標準 UI のまま（静かにしない）。
- 視差を減らす設定では、光らせずに点だけ。

---

## 8. Phase 2 — Rewind（チェックポイントと巻き戻し）

対応する構想: 7.3, 13.4, 14.3。チェックポイントの記録は **Phase 1 から始める**（構想 19 章「Rewind のための基本的な状態保存は初期段階から」）。UI は Phase 2。

### 8.1 いつ記録するか・どれだけ残すか（NG-RWD-01）

| 理由（`reason`） | 契機 |
| --- | --- |
| 1 clear | Clear の直前 |
| 2 pause | Activity の一時停止の直前 |
| 3 delete | Activity・Path の削除、Archive の完全削除の直前 |
| 4 bulk | 3 件以上のページを一度に移す・閉じる操作の直前 |
| 5 space_switch | Space の切り替えの直前 |
| 6 periodic | 構造が変わっていれば 10 分ごと【初期値】 |
| 7 quit | 終了時 |
| 8 before_restore | Rewind の “Restore Here” の直前 |
| 9 merge | Path の Keep in Main・Close Path の直前（Phase 3） |
| 10 sync_delete | 同期で、削除を含む変更を適用する直前（Phase 4、§10.1） |

間引き（毎日の掃除）: 24 時間以内はすべて、7 日以内は 1 時間に 1 件、30 日以内は 1 日に 1 件【初期値】。それより古いものは消す（`keep = 1` を除く）。設定 “Keep Rewind history for” = 7 / 30 / 90 日。

### 8.2 チェックポイントの中身

本文は JSON（`blob` に保存、`checkpoint.body_hash` が参照）。ナビゲーションは hash で参照するので、変わっていないページは容量をほとんど使わない。

```json
{
  "v": 1,
  "space": {"id": "…", "name": "Work", "icon": "briefcase", "light": 3},
  "pages": [
    {"id": "…", "container": 3, "activity": "…", "path": "…", "kept": true,
     "folder": "", "pos": 0, "url": "https://…", "title": "…", "name": "",
     "nav": "<sha256>", "live": true}
  ],
  "activities": [
    {"id": "…", "title": "Mac購入調査", "icon": "layers", "status": 0,
     "current_path": "…", "note_hash": "<sha256 or empty>",
     "paths": [{"id": "…", "parent": null, "title": "Main", "status": 0}],
     "scenes": [{"path": "…", "layout": 1, "ratio": 0.5,
                 "start": "<page id>", "end": "<page id>", "focused": 0}]}
  ],
  "open_activities": ["…"],
  "selected_page": "…"
}
```

- Favorites はウィンドウごとの Chromium のピン留めなので、チェックポイントに含めない。
- 書き込み時に、本文が参照する nav hash を `checkpoint_ref` に入れる（掃除で消さないため）。

### 8.3 Rewind パネル（NG-RWD-02）

- 入口: ⌘⌥Z（after-linux 0009）、Library の “Rewind”、Activity カードの “Rewind…”（その Activity に関係するチェックポイントだけを絞り込んで開く）。
- サイドバーの上にスライドするパネル（Library と同じ作り）。日ごとの縦の一覧。各行は時刻と要約（`label`）: “Cleared 12 tabs”, “Paused ‘Mac購入調査’”, “+3 pages in ‘Ramosus 開発’”。
- 行を選ぶと、そのときと今の差分を出す: 「その後に消えたもの」（そのときあって今ないページ）、「その後に加わったもの」、「場所が変わったもの」。差分はページ ID で計算する（`ramosus_workspace_core.h` の純粋関数、ユニットテスト対象）。
- 行の右クリック → “Keep This Point”（`keep = 1`、間引かない）。

### 8.4 戻し方（NG-RWD-03）

| 操作 | 既定 | 何が起きるか |
| --- | --- | --- |
| **Open as New Activity** | ○ | そのチェックポイントのページ（Activity を選んでいればその Activity の分、選んでいなければ Space の Recent と Activity のページ）を、新しい Activity として作り、再開する。名前は “元の Activity 名（なければ Space 名） (Nov 18, 21:40)”。今の構造は何も変えない |
| Restore Here | | まず今の状態のチェックポイント（`before_restore`）を取り、確認ダイアログの後、その Space の構造（Pinned を除く Activity・Recent・Later の配置）をチェックポイントの状態に置き換える。今あってチェックポイントにないものは消さない: 生きたタブは Today に残し（閉じない）、タブでないページは Archive へ移す（`before_restore` から戻せる） |
| Restore Selected Pages | | 差分の「消えたもの」から選んだページだけを、元のコンテナ（なくなっていれば Today）へ戻す |

- どの戻し方でも、利用者のタブを黙って閉じない。
- ナビゲーションの blob がもう消えていた（保持期間切れ）ページは、URL とタイトルの 1 エントリで戻し、行に “History not kept” と出す。

### 8.5 約束の範囲（NG-RWD-04）

Rewind のパネルの下に、常にこの一文を出す:

> Rewind brings back pages, their back and forward history, Activities, folders' places and layouts. It can't bring back what you typed into a page, or where a video or a page's own state was.

（日本語の意味: Rewind が戻すのはページ、戻る／進むの履歴、Activity、置き場所、配置。ページに入力した内容や、動画・ページ内部の状態は戻せない。）


---

## 9. Phase 3 — Thought Workspace（Path・Evidence・Trail）

対応する構想: 7.1（Fork & Merge）, 7.5（Research Evidence）, 8.1・8.6（Adaptive Trails）, 13.5, 20 章 H4。

### 9.1 Path — 別の道を探す（NG-PTH-01〜NG-PTH-07）

**体験**（構想 7.1 の Mac 購入調査の例）: Main で公式サイトとレビューを読んでいる途中で “Explore another path” を選ぶと、「Mac mini」という道が分かれ、そこで開いたタブは Main と混ざらない。終わったら、残したいページだけを “Keep in Main” で Main に取り込み、道を閉じる。

| 操作 | 入口 | 結果 |
| --- | --- | --- |
| Explore Another Path | ⌘⇧E、見出しの ⋯、タブの右クリック “Explore Another Path from Here” | 新しい Path P（親 = 現在の Path、名前の既定 = 現在のページのタイトル先頭 40 文字、その場で編集可）。P は現在のページの **コピー**（新しいページ ID、同じナビゲーション blob、Kept）で始まる。Main のページは動かさない。現在の Path を P に切り替える |
| Path を切り替える | 見出しの下の Path チップ（開いている Path が 2 本以上のときだけ出る） | 離れる Path の生きたタブは Saved に（§6.4 の 3〜4 を Path 単位で）、来る Path は §6.5 を Path 単位で。Scene は Path ごと |
| Compare Paths… | 見出しの ⋯ | 2 本を選ぶと、それぞれのフォーカス中のページを横並びにする。比較中の分割は Scene に記録しない（解けば元に戻る） |
| Keep in Main | Path 内で行を選んで右クリック | 選んだページを Main に Kept として **コピー**。Main に同じ URL があれば飛ばして “Already in Main” と出す。そのページの Evidence も Main に結び付ける |
| Close Path | Path チップの右クリック | チェックポイント（merge）→ Path を閉じ（`status = closed`）、その Path のページは Archive へ（`prior_activity_id` を残す）。Rewind で戻せる |

- Path の中で開いたリンクは、その Path の Loose に入る（§3.5 規則 3）。
- 開いている Path は 1 つの Activity につき 8 本まで【初期値】。
- UI に branch / merge / fork の語は出さない（D-05）。チップのアイコンは Lucide `route`（生成済み）。
- 理解度の検証は H4（§18）。理解できない人が多ければ、Path を「Activity の中の別タブ群」として見せる単純な表現に戻す。

**要件番号と実装（S15、2026-12-12）**

| ID | 内容 | 状態 |
| --- | --- | --- |
| NG-PTH-01 | Op `CreatePath` / `SwitchPath` / `ClosePath`（`ramosus_workspace_core.h`）。Main は閉じられない。開いている Path は 8 本まで。閉じると、その Path のページは Archive（`prior_activity_id` を残す）、Activity は一番近い開いている祖先へ。逆操作は `RestoreRecords`（Undo・Rewind） | 実装・ユニットテスト済み |
| NG-PTH-02 | Explore Another Path: 現在のページのコピー（新しい ID、同じナビゲーション、Kept）で始まる。Main のページは動かさない | 実装済み（見出しの ⋯、タブの右クリック）。⌘⇧E は未割り当て（after-linux パッチが要るので後回し） |
| NG-PTH-03 | Path の切り替え: 離れる Path は一時停止と同じ手順で保存、来る Path は再開と同じ手順（Path ごとのページと Scene） | 実装済み。**チップではなく見出しの ⋯ → “Paths” のサブメニュー**（v1。行の並びの改修が要るチップは後で）。見出しの名前は Main 以外の Path では “Activity · Path” と出す |
| NG-PTH-04 | Keep in Main: Kept のコピーとして Main へ。同じ URL があれば “Already in Main” | 実装済み（タブの右クリック、トーストの Undo）。そのページの Evidence も Main のコピーに結び付けて写す（2026-12-12） |
| NG-PTH-05 | Close Path: 先に保存（一時停止と同じ）してから `ClosePath`。トーストの Undo（`Close Path` の Undo を当てて開き直す）と Rewind で戻る | 実装済み。チェックポイントは破壊的な Op としてサービスが取る（理由は既存の値。専用の “merge” 理由は未追加） |
| NG-PTH-06 | Path の中で開いたリンクはその Path の Loose（§3.5 規則 3） | 既存の割り当て（`current_path_id`）でそうなる |
| NG-PTH-07 | Compare Paths… | 実装済み（2026-12-12、見出しの ⋯ → “Compare With ▸”）。今の Path のページの横に、相手の Path で最後に使ったページを**ページ ID のない普通のタブ**として開いて分割する。Scene には記録しない。比較用のタブを閉じても、どちらの Path も変わらない（閉じたタブは普通の Today のタブとして Archive に入る） |

- 見出しの ⋯ の “Saved” には、今の Path の保存済みページだけを出す（他の Path のページが混ざらないように直した）。
- Path の切り替えは一時停止の仕組みを使うので、切り替えのたびに Rewind に “Paused …” のチェックポイントが 1 つ増える。

### 9.2 Evidence — 根拠を残す（NG-EVD-01〜NG-EVD-07）

**体験**: ページの文を選んで “Keep as Evidence” を選ぶと、引用・出典 URL・取得日・ページへの戻り道が Activity に残る。比べるときに「条件」も残せるので、GPU と CPU の数字を同じ列に並べてしまう失敗に気づける（構想 7.5）。

スキーマ v2 で追加:

```sql
CREATE TABLE evidence (
  id          TEXT PRIMARY KEY,
  activity_id TEXT NOT NULL,
  path_id     TEXT NOT NULL,
  page_id     TEXT,                       -- 取ったときのページ（後で消えてもよい）
  url         TEXT NOT NULL,              -- フラグメントなしの URL
  title       TEXT NOT NULL DEFAULT '',
  quote       TEXT NOT NULL,              -- 選択した文字列（2,000 文字まで）
  selector    TEXT NOT NULL DEFAULT '',   -- テキストフラグメント（#:~:text= の値）
  conditions  TEXT NOT NULL DEFAULT '',   -- 測定条件など（自由記述）
  note        TEXT NOT NULL DEFAULT '',
  captured    INTEGER NOT NULL,
  pos         INTEGER NOT NULL
);
```

- 取り方: 文字列を選んだ状態で、ページの右クリック → “Keep as Evidence”（`mori::RestylePageMenu` に追加）、または ⌘⌥E。ページが Activity にあればその Activity・Path に入る。なければ “Keep as Evidence in ▸”（開いている Activity と New Activity…）。
- 引用は右クリックの選択文字列。ページへ戻るためのテキストフラグメントは、Chrome の “Copy link to highlight” と同じ仕組み（`blink::mojom::TextFragmentReceiver`【確認済】、`LinkToTextMenuObserver`【確認済】）で作る。500 ms【初期値】で作れなければ引用だけを残す。
- 見る: Activity カードの “Evidence” タブ。Path ごとの一覧。各項目に引用（3 行で省略）、出典のタイトルとドメイン、日付、Conditions と Note の欄。クリックで `url#:~:text=selector` を Peek で開く（Chromium がその箇所へスクロールして強調する）。
- 比較表（Phase 3b）: 利用者が列を決め、Evidence を表のセルに置く。同じ列に Conditions の違う値が入ると “⚠ Different conditions” を出す。
- 書き出し: “Copy Evidence as Markdown”。

  ```text
  > 引用文
  — [タイトル](https://example.com/page#:~:text=…), accessed 2026-11-18. Conditions: GPU, batch 1
  ```

- ページ本文を読むのは、利用者が選んだ文字列だけ（§1.4 の 5）。同期は利用者が別に有効にしたときだけ（§10.1）。

**要件番号と実装（S16、2026-12-12）**

| ID | 内容 | 状態 |
| --- | --- | --- |
| NG-EVD-01 | `evidence` 表（上の定義のまま）。`CREATE TABLE IF NOT EXISTS` で足すので、スキーマ版数は 2 のまま。ページ構造のモデル（Op・Rewind）の外に置き、`WorkspaceService::EvidenceOf / PutEvidence / RemoveEvidence` で読み書きする。起動時に、Activity がもうない行は消す | 実装・ストアのテスト済み |
| NG-EVD-02 | 取り方: 文字列を選んだ状態のページの右クリック → “Keep as Evidence in ‘X’”（Copy の直後）。行き先はタブの Activity と Path、Activity の外のタブなら、そのウィンドウで最初に開いている Activity の今の Path。開いている Activity がなければ出さない | 実装済み。⌘⌥E と “Keep as Evidence in ▸”（New Activity… を含む選択）は未実装 |
| NG-EVD-03 | 引用は右クリックの選択文字列だけ（1 行にまとめ、2,000 文字まで） | 実装・テスト済み（契約テストで、ページ本文を読む API を使っていないことも確かめる） |
| NG-EVD-04 | ページへ戻る道: テキストフラグメント | **引用から作る**（短ければ全文、長ければ最初と最後の 4 語を `textStart,textEnd` に。`-`・`,`・`&` は符号化）。仕様の `TextFragmentReceiver` によるレンダラーでの生成はしていない。同じ文が何度も出るページでは最初の箇所に飛ぶことがある |
| NG-EVD-05 | 見る: 見出しの ⋯ → “Evidence · N”（今の Path のもの）。押すと、その箇所を強調したページを Activity の新しいタブで開く | 実装済み（Activity カードの “Evidence” タブと Peek での表示は未実装） |
| NG-EVD-06 | 書き出し “Copy All as Markdown”（上の形式。日付は端末の地方時） | 実装・テスト済み |
| NG-EVD-07 | Conditions・Note の編集と削除 | 実装済み（“Evidence · N” の各項目に Open／Conditions…／Note…／Remove。削除はトーストの Undo。Conditions と Note は 1 行 500 文字まで） |
| NG-EVD-08 | 比較表（Phase 3b）、⌘⌥E | 未実装。Keep in Main での結び付けと、開いている Activity がないときの “Keep as Evidence in New Activity”（ページの名前で Activity を作ってそこに残す）は 2026-12-12 に実装 |


### 9.3 Trail — よく通る道（実験。NG-TRL-01〜NG-TRL-06）

フラグ `RamosusTrails`（既定無効）。粘菌とアリの「繰り返し通る経路が太くなり、使われない経路は細る」（構想 8.1, 8.6）を、ナビゲーションの補助としてだけ使う。**タブの配置は変えない。**

スキーマ v2 で追加:

```sql
CREATE TABLE event (
  id           INTEGER PRIMARY KEY,
  at           INTEGER NOT NULL,
  kind         INTEGER NOT NULL,   -- 1 activate, 2 navigate, 3 open_from, 4 resume, 5 pause, 6 later, 7 archive
  page_id      TEXT,
  from_page_id TEXT,
  activity_id  TEXT,
  space_id     TEXT,
  transition   INTEGER,            -- ui::PageTransition の core 値
  dwell_ms     INTEGER
);
CREATE INDEX event_at ON event(at);

CREATE TABLE trail_edge (
  from_key TEXT NOT NULL,          -- scheme://host/path（クエリとフラグメントなし、256 文字まで）
  to_key   TEXT NOT NULL,
  weight   REAL NOT NULL,
  count    INTEGER NOT NULL,
  last     INTEGER NOT NULL,
  PRIMARY KEY (from_key, to_key)
);
```

- 辺の更新: 同じウィンドウで、ページ A を使って（1 秒以上表示）から 10 分以内にページ B を使ったら、`weight(A→B) = weight × 2^(−経過/7日) + 1`【初期値】。
- 使い道: コマンドバーを空のまま開いたとき “From here” として、現在のページからの重み 3 以上の行き先を上位 3 件まで出す（クリックで開く。Saved のページなら復元する）。Reflex（§11.3）の材料。
- 記録しないもの: シークレット／ゲスト（ストア自体がない）、利用者の除外リストのサイト、`file:`、新しいタブ以外の `chrome:`。
- 保持: `event` は 90 日【初期値】。辺は毎週、重み 0.5 未満を消す。履歴の削除に追従する（§5.4）。
- 可視化（粘菌のような図）は Phase 3b で検討。v1 は一覧だけ。

**要件番号と実装（S16、2026-12-12）**

| ID | 内容 | 状態 |
| --- | --- | --- |
| NG-TRL-01 | `trail_edge` 表（上の定義。`CREATE TABLE IF NOT EXISTS` で、スキーマ版数は 2 のまま）。`event` 表は Trail に要らないので作っていない（Ready・Reflex の着手時に作る） | 実装・ストアのテスト済み |
| NG-TRL-02 | 辺の更新: 同じウィンドウで 1 秒以上使ったページ A の後、10 分以内に B を使ったら `weight × 2^(−経過/7日) + 1`。キーは `scheme://host/path`（256 文字まで）。http(s) 以外と除外サイト（そのサブドメインを含む）は記録せず、そこで鎖が切れる | 実装・ユニットテスト済み（`ramosus_trails_core.h`） |
| NG-TRL-03 | コマンドバーを空で開いたとき、今のページからの重み 3 以上の行き先を上位 3 件まで先頭に出す（行には host と path）。押すと開く | 実装済み。行き先がこの Space の Later のページ（タブなし）なら、URL を読み込み直さず `OpenSavedPage` で履歴ごと開く（2026-12-12）。Activity の Saved ページは対象外（Activity から出してしまうため） |
| NG-TRL-04 | 毎週、重み 0.5 未満の辺を消す。履歴の削除に追従する（全部→全部、期間→その期間に使った辺、ページ→そのページが端の辺） | 実装・契約テスト済み |
| NG-TRL-05 | D-06 の設定（Settings → Privacy → “Learning”、`RamosusTrails` か `RamosusAutoRules` が有効なとき）: “Learn from how I use Ramosus (on this Mac only)”（既定 On）、“Don't Learn From These Sites…”（カンマ区切りのホスト）、“Forget Learned Routes and Suggestions”（辺、提案の回数、Keep の日数を消す）。Off のとき、Trail は記録も表示もせず、自動の規則の受け入れ・断り・Undo の回数（昇格・降格）と AU-06 の日数も数えない（断った提案を休ませる記録は残す） | 実装・契約テスト済み |
| NG-TRL-06 | フラグ `RamosusTrails`（既定無効） | 実装済み |

**オーナーへの報告（§0.3 の D-06）**: 学習の既定値は **On**（D-06 のまま）。ただし Trail 自体は実験フラグ `RamosusTrails` が無効なので、今は何も記録しない。学習の設定は Settings → Privacy → Learning で見る・止める・消すことができる。

---

## 10. Phase 4 — Continuity（同期・共有・Recipe）

対応する構想: 7.6（Workspace Recipe）, 15 章（同期と共有）, 13.4, 3.2 の不満（別デバイスでの継続、Split View を共有できない）。

### 10.1 Workspace Sync（NG-SYN-01〜NG-SYN-08）

**前提**: Mori Sync が設定済み（Settings → Sync）。そのうえで新しいトグル “Sync Activities, Later and Scenes”（**既定オフ**）。Evidence は別のトグル “Include Evidence”（既定オフ）。

**コレクション**（Mori Sync の `SyncSource` を実装する。`ramosus_sync_sources.cc` に追加）:

| collection | id | value |
| --- | --- | --- |
| `ws_spaces` | Space ID | `{"name", "icon", "light", "prev"}` |
| `ws_activities` | Activity ID | `{"space", "title", "icon", "status", "note", "current_path", "prev"}` |
| `ws_paths` | Path ID | `{"activity", "parent", "title", "status", "prev"}` |
| `ws_pages` | ページ ID | `{"space", "container", "activity", "path", "kept", "prev", "url", "title", "name"}`（container は activity と later だけ） |
| `ws_scenes` | `<activity>/<path>` | `{"layout", "ratio", "start", "end", "focused"}` |
| `ws_evidence` | Evidence ID | `{"activity", "path", "url", "title", "quote", "selector", "conditions", "note", "captured", "prev"}` |

- 並びは `prev`（直前の兄弟）で表し、受け側は既存の `OrderSiblings()`（ブックマークと同じ）で並べ直す。ローカルの `pos` はそこから作る。
- 同期しないもの: Recent と Archive（端末ごとの一時的な状態）、ナビゲーション一覧（現在の URL とタイトルだけ送る）、チェックポイント、イベント、Trail、`file:` の URL、ウィンドウで開いているかどうか。Pinned（フォルダ）はタブ前提のまま（C3）なので、ストアへ移すまで（Phase 4b）同期しない。
- Mac mini がスリープしていても、MacBook Air はサーバに保存済みの最新の構造を取れる（構想 3.2・15.1 の不満への答え）。サーバは暗号文を保存しているだけ。

**受け取った変更の適用規則**（遠隔の変更で利用者の作業を壊さない）:

1. 遠隔の変更で、生きたタブを閉じない・移さない・ナビゲートしない。
2. Activity へのページ追加 → Saved として追加（タブは開かない）。
3. この端末で生きているページの削除 → タブの結び付きを外し、タブを Recent（Today）へ移す。目の前のタブは消えない。その行に Peripheral Signal（§7.8）。
4. 生きているページの URL・タイトルの変更 → 生きたタブが正しいので無視する（Saved なら反映）。
5. この端末で開いている Activity の削除 → 削除を含む一括を適用する前にチェックポイント（理由 10 `sync_delete`、§8.1）を取り、生きたタブは Recent へ。トースト “‘X’ was deleted on another device · Restore”（Restore はそのチェックポイントから Open as New Activity）。
6. それ以外（名前、メモ、状態、Scene）はそのまま反映。
7. 衝突は項目ごとの後勝ち（既存のハイブリッド論理時計）。ページを 1 項目にしているので、「片方が Activity にページを足し、もう片方が別のページを消した」は衝突しない。

**プライバシー**: 中身は E2E 暗号化、ID は HMAC で隠れる（既存）。ただしサーバにはコレクション名、件数、大きさ、更新の時刻が見える。これは Settings の説明文に書く。

**要件番号と実装（S17、2026-12-12）**

| ID | 内容 | 状態 |
| --- | --- | --- |
| NG-SYN-01 | 射影（`ramosus_workspace_sync_core.h`）: 上の表のとおりの値。並びは `prev`。ページは Activity と Later だけ、`file:` は送らない。ナビゲーション一覧・時刻・使った日数は送らない | 実装・ユニットテスト済み |
| NG-SYN-02 | 合流 `Merge()`: 受け取った値でモデルを組み直し、`sync::OrderSiblings` で並びを決め、差分を 1 つの `RestoreRecords` にする（`Apply` が全体を検査）。規則 1・4: 生きたタブのページへの変更は無視（この端末の値が新しい値として送り返される）。規則 3: 生きたページの削除はタブを Today の先頭へ。規則 2: 新しいページは Saved（ナビゲーションは URL とタイトルの 1 件で作る。Later と Archive の整合性規則のため） | 実装・ユニットテスト済み（往復、生きたタブ、並び） |
| NG-SYN-03 | 規則 5: この端末で開いている Activity が他で消されたら、適用の前にチェックポイント（理由 9 `kReasonSyncDelete`）を取り、生きたタブは Today へ、その窓に “‘X’ was deleted on another device · Restore” | 実装済み。Restore はそのチェックポイントからその Activity を新しい Activity として開く（`OpenRewindPointAsActivity`。`Checkpoint()` が ID と本文のハッシュを返すようにした） |
| NG-SYN-04 | Space は Space ストア（`Ramosus Spaces.json`）が正。`ApplyRemoteSpaces()` が名前・アイコン・光・並びを反映し、新しい Space を作る。どこかの窓で表示中の Space と最後の 1 つは消さない（消されなかった Space は次の同期で戻る） | 実装済み |
| NG-SYN-05 | 最初の同期で “Home” が 2 つにならない: 同名で一度も同期していない Space は、遠隔の ID を引き継ぐ（`SpacesToAdopt()` と `RenameSpace()` で、Activity とページの所属も移す） | 実装・ユニットテスト済み |
| NG-SYN-06 | 1 回の取得で届いた全コレクションの変更をまとめて適用する（Activity は Path がないと成り立たない）。まだ適用できないもの（必要な記録がまだ届かない）は残して 30 秒後にやり直し、その間も項目として出す（出さないとエンジンが削除として送ってしまう） | 実装・契約テスト済み |
| NG-SYN-07 | Settings → Sync → “Activities”: “Sync Activities, Later and Scenes”（既定 Off）と “Include Evidence”（既定 Off）。切り替えると `ReloadSyncSources()` で同期の対象を作り直し、最初から取り直して合流する（対象から外したコレクションはサーバでも消さない）。説明文にサーバから見えるもの（件数・大きさ・時刻）を書いた | 実装・契約テスト済み |
| NG-SYN-08 | フラグ `RamosusWorkspaceSync`（既定無効） | 実装済み |

- 2 台の隔離ブラウザとローカルの同期サーバでの往復（C13 の証拠）は、まだしていない（オーナーがこの Mac を使用中のため、実アプリの確認を止めている）。
- Pinned（フォルダ）は Phase 4b まで同期しない（上のとおり）。規則 3 の Peripheral Signal は未実装。

### 10.2 Share a Scene（NG-SHR-01〜NG-SHR-06）

**体験**: Activity の “Share Scene…” で、左に GitHub、右に公式ドキュメントという配置をそのまま渡せる。相手が Ramosus なら配置ごと開き、そうでなければリンクの一覧として読める（構想 15.4）。

**書き出し**:

1. ダイアログ: Scene のペイン（既定でチェック）、Kept のページ（既定でチェックなし）、“Include Activity name and note”（既定オフ）。各 URL について、送られる形（下の消毒の後）を表示する。
2. 形式:
   - **Copy as Markdown**（既定のボタン）: 名前、配置、番号つきのリンク一覧。
   - **Save File…**: `<名前>.ramosus-scene`（UTF-8 の JSON）。

     ```json
     {"ramosus_scene": 1, "title": "Mac購入調査", "layout": "side_by_side", "ratio": 0.5,
      "panes": [{"url": "https://…", "title": "…"}, {"url": "https://…", "title": "…"}],
      "pages": [{"url": "https://…", "title": "…"}], "note": ""}
     ```

   - **Save as HTML…**: スクリプトも外部資源も持たない静的な HTML（配置の説明とリンク一覧）。どのブラウザでも読める。

**URL の消毒**（`ramosus_workspace_core.h` の純粋関数 `SanitizeForShare()`。ユニットテストで全規則を固定する）:

| 規則 | 内容 |
| --- | --- |
| スキーム | `http` と `https` だけ。それ以外（`file`, `chrome`, `data`, `javascript`, `blob`, `about` …）は「共有できません」と表示して除外 |
| ホスト | `localhost`, `*.localhost`, `*.local`, `*.internal`, 単一ラベルのホスト、ループバック・プライベート・リンクローカルの IP（127/8, 10/8, 172.16/12, 192.168/16, 169.254/16, ::1, fc00::/7, fe80::/10）は除外 |
| 利用者情報 | `user:pass@` を除く |
| クエリ | 名前（大文字小文字を区別しない）が `token`, `access_token`, `id_token`, `refresh_token`, `auth`, `authorization`, `code`, `state`, `session`, `sessionid`, `sid`, `jsessionid`, `phpsessid`, `key`, `apikey`, `api_key`, `password`, `passwd`, `pwd`, `secret`, `signature`, `sig`, `x-amz-*`, `x-goog-*`, `awsaccesskeyid`, `utm_*`, `fbclid`, `gclid` のものを除く。残ったクエリがあれば “This link has parameters — check before sharing” |
| フラグメント | テキストフラグメント（`#:~:text=`）だけを残し、それ以外は除く（OAuth のトークンはフラグメントに入ることがある） |
| 長さ | URL は 2,048 文字まで、タイトルは 200 文字まで。制御文字を除く |

**読み込み**:

- 入口: New… → “Open Scene File…”（`ui::SelectFileDialog`）と、コマンドバー “Open Scene from Clipboard”（クリップボードに正しい Scene の JSON があるときだけ出る）。ファイルをウィンドウにドロップして開く方法は、Chromium がファイルをページとして開く前に横取りする場所が要る【未確認】ので Phase 4b。
- 受け取ったファイルは信用しない: 64 KiB まで、厳密な JSON、ページ 50 件まで、各 URL をもう一度 `SanitizeForShare()` に通す。プレビューの URL は `url_formatter::FormatUrlForSecurityDisplay`【確認済】で表示する（偽装ドメインに気づけるように）。
- “Open as New Activity” を押すまで何も読み込まない。押したら Scene のペインだけを読み込み、残りは Saved。
- Finder でダブルクリックして開くための UTI 登録は、パッケージ（`mac/brand-app.sh`）の変更が要るので Phase 4b【未確認】。

### 10.3 Recipe（NG-RCP-01〜NG-RCP-04）

- “Save as Recipe…”（Activity の ⋯）: ページ（Kept は既定でチェック、Loose はなし）と Scene を雛形として保存する。
- New… → “From Recipe ▸” で、雛形から新しい Activity を作る（ページは Saved、Scene のペインだけ読み込む）。
- 共有は `.ramosus-recipe`（`.ramosus-scene` と同じ形式に `kept` を足したもの）。書き出し・読み込みの規則は §10.2 と同じ。
- Recipe が持つのは構造だけ。Cookie、認証情報、ページ状態は持たない（そもそもストアにない）。
- 引数（例: localhost のポート）は v1 では扱わない。

**要件番号と実装（S18、2026-12-12）**

| ID | 内容 | 状態 |
| --- | --- | --- |
| NG-SHR-01 | `SanitizeForShare()`（上の表の全規則）と `CleanShareTitle()`。`ramosus_share_core.h` に置いた（`ramosus_workspace_core.h` ではなく。IP の判定に //net が要るため） | 実装・全規則のユニットテスト済み |
| NG-SHR-02 | 書き出し: Activity の ⋯ → “Share Scene” → Copy as Markdown／Save File…（`.ramosus-scene`）／Save as HTML…（スクリプトも外部資源もない。CSP `default-src 'none'`）。中身は今の Path の分割の 2 ページと Kept のページ。**Activity の名前とメモは入れない**（既定オフのまま、入れる選択肢は未実装）。共有できないページは除き、その件数をトーストで知らせる | 実装済み。仕様の「各 URL の送られる形を見せるダイアログ」は未実装（消毒はする）。消毒の後もクエリが残るリンクがあれば “check before sharing” のトーストを出す（2026-12-12） |
| NG-SHR-03 | 読み込み: New… → “Open Scene File…”。64 KiB まで（`ReadFileToStringWithMaxSize`）、厳密な JSON、ペイン 2・ページ 50 まで、各 URL をもう一度消毒。確認ダイアログに `FormatUrlForSecurityDisplay` で 10 件まで表示し、“Open as New Activity” を押すまで何も読み込まない。押すと分割の 2 ページだけを開き、残りは Saved | 実装済み |
| NG-SHR-04 | “Open Scene from Clipboard” | 実装済み（2026-12-12）。ただしこの版の `ui::Clipboard::ReadText` は非同期だけなので、「クリップボードに正しい Scene があるときだけ出す」はできない。ワークスペースが有効なら常にコマンドバーに出し、選んだときに読み、ファイルと同じ上限・読み方・確認ダイアログを通す（Scene でなければそう伝える） |
| NG-SHR-05 | ファイルのドロップ、Finder の UTI 登録 | Phase 4b（未実装） |
| NG-SHR-06 | 読み込んだ Scene の Activity の名前は、ファイルの名前（なければ “Shared Scene”） | 実装済み |
| NG-RCP-01 | `recipe` 表（上の定義。`CREATE TABLE IF NOT EXISTS`、スキーマ版数は 2 のまま）とサービスの `Recipes／PutRecipe／RemoveRecipe` | 実装・ストアのテスト済み |
| NG-RCP-02 | “Save as Recipe”（Activity の ⋯）: 今の Path のページ全部（Kept の印つき）と分割を雛形に。トーストの Undo で消せる | 実装済み（選ぶダイアログは未実装。全ページが入る） |
| NG-RCP-03 | New… → “From Recipe ▸”: 雛形から新しい Activity（分割の 2 ページだけ開き、残りは Saved）。保存済みの本文も、外から来たファイルと同じく `ParseShared` で読む | 実装済み |
| NG-RCP-04 | `.ramosus-recipe` の書き出し、Recipe の名前の変更と削除 | 実装済み（2026-12-12、New… → From Recipe ▸ 各 Recipe ▸ New Activity／Export…／Rename…／Remove）。書き出しは保存済みの本文をもう一度 `ParseShared` で読んでから書く。削除はトーストの Undo |

スキーマ v2 で追加:

```sql
CREATE TABLE recipe (
  id TEXT PRIMARY KEY, name TEXT NOT NULL, icon TEXT NOT NULL DEFAULT '',
  body TEXT NOT NULL,              -- .ramosus-recipe と同じ JSON
  created INTEGER NOT NULL, updated INTEGER NOT NULL
);
```

---

## 11. Phase 5 — Intelligence（知能の 4 層）

対応する構想: 9–13 章, 16 章, 20 章 H5–H7。

### 11.1 4 層の範囲

| 層 | 中身 | LLM | ネットワーク | 本書での扱い |
| --- | --- | --- | --- | --- |
| Layer 1 Instant UI | Move-to-Front、Peek、Scene、ドッキング、ショートカット、検索、再開 | なし | なし | Phase 1–2 で実装 |
| Layer 2 Behavioral | Ready の順位付け、Reflex の規則、Trail | なし（統計と規則） | なし | Phase 3（Trail）と Phase 5a |
| Layer 3 Contextual | 名前の提案、Later のまとめ方の提案、Explore の下準備、Evidence の比較表の下書き | あり（任意） | 既定は端末内のみ | **境界と型だけ決める。実装はオーナーの再承認後** |
| Layer 4 Agents | 構造の整理を提案として出す（Agent Pull Request） | あり（任意） | 同上 | 同上。Web 上の操作の代行は範囲外 |

2026-11-18 にアシスタントを撤去した判断を尊重し、Layer 3–4 は Phase 5b として、オーナーが改めて承認するまで実装しない（D-16）。

### 11.2 Ready の順位付け（Layer 2、NG-INT-*）

Resume 棚（§6.3）の並びを、「次に開く Activity を当てる」のではなく「どれを選んでもすぐ戻れる」ための候補順にする（構想 12.3）。

```text
score(A) = 0.6 × recency + 0.3 × rhythm + 0.1 × unfinished          【初期値】
  recency    = 2^(−(now − max(last_open, last_pause)) / 48h)
  rhythm     = A の直近 20 回の再開のうち、今と同じ曜日区分（平日／休日）で
               今の時刻 ±90 分に起きた割合
  unfinished = status = active かつ一時停止から 7 日以内なら 1、それ以外 0
上位 3 件を棚に出す。同点は last_pause の新しい順
```

- 再開・一時停止のイベント（`event` の kind 4・5）は、`RamosusReflex` が有効で学習の設定がオンのときに記録する（`RamosusTrails` とは独立）。
- 採用の条件: 端末内の過去の再開イベントを再生して、上位 3 件の的中率が「最近一時停止した順」より 10 ポイント以上高いときだけ切り替える（H5）。満たさなければ Phase 1 の並びのまま。

### 11.3 Reflex — その場の提案（Layer 2、NG-INT-*）

決定的な規則で「今できること」を 1 つだけ控えめに出す（構想 13.2）。**提案は構造を変えない。押したときだけ変える。**

（1.1）R1–R3 は §6.8 の自動の規則に移した（R1 → AU-08、R2 → AU-04、R3 → AU-01）。下の表は、規則が Suggest のときの見え方として残す。チップの表示は S14c で前倒しして作る。

| 規則 | 条件【初期値】 | 提案 | 押したとき |
| --- | --- | --- | --- |
| R1 行き来 | 同じウィンドウで、分割していない 2 枚のタブ A・B を 90 秒以内に 4 回以上交互に選んだ | “Compare side by side” | A と B を横並びに（§7.4 と同じ） |
| R2 探し直し | コマンドバーやアドレスから開いた URL が、一時停止中の Activity X の Saved ページと同じ | “This is in ‘X’ · Resume” | X を再開し、そのページを選ぶ |
| R3 まとまり | Today に、同じ opener から 30 分以内に開いたタブが 4 枚以上 | “Make an Activity from these 5 tabs?” | 新しい Activity（Kept）へ移す |
| R4 溜まり | Today が 15 枚以上で、2 時間以上使われていないタブが 5 枚以上 | “6 idle tabs · Save for Later?” | Later へ |

- 表示: サイドバーの下（フッターの上）に、ガラスの小さなチップを最大 1 つ。アイコンは Lucide `lightbulb`（生成済み。AI を連想させる `sparkles` は使わない）。視差を減らす設定ではフェードしない。
- 断り: “×” でその規則とキー（R1 なら A・B の組）を 24 時間出さない。同じキーで 3 回断られたら 30 日出さない（構想 12.4「何度も拒否されたら頻度を下げる」）。
- 設定: Settings → Tabs → “Suggestions”（オン／オフ）。
- スキーマ v2 で追加: `suggestion(kind TEXT, key TEXT, shown INTEGER, accepted INTEGER, dismissed INTEGER, snooze_until INTEGER, PRIMARY KEY(kind, key))`。

**実装（S19、Phase 5a、2026-12-12）**

| ID | 内容 | 状態 |
| --- | --- | --- |
| NG-INT-01 | Ready の順位（§11.2 の式どおり）と、H5 の再生: 過去の再開ごとに、その Space で一時停止中だった Activity を両方の並びで並べ、上位 3 件に入ったかを数える。20 回以上の再開があり、的中率が「最近一時停止した順」より 10 ポイント以上高いときだけ Resume 棚を Ready の順にする（`ramosus_ready_core.h`） | 実装・ユニットテスト済み |
| NG-INT-02 | `event` 表（§9.3 の定義。`CREATE TABLE IF NOT EXISTS`、スキーマ版数は 2 のまま）。記録するのは一時停止（kind 5）と再開（kind 4）と Activity・Space の ID だけ（URL は持たない）。`RamosusReflex` が有効で、学習が On のときだけ。90 日で消す。“Forget Learned Routes and Suggestions” で消える | 実装・ストアのテスト済み |
| NG-INT-03 | Reflex: R1→AU-08、R2→AU-04、R3→AU-01 は §6.8 で実装済み。R4（Today が 15 枚以上で 2 時間使われていないタブが 5 枚以上）は、提案だけの規則 `kTidyToday`（設定 “Suggest saving idle tabs”: Ask First／Off）として、提案のチップに出す。昇格しない。押すと Save for Later | 実装・ユニットテスト済み。チップは自動の規則の仕組みなので、`RamosusAutoRules` と `RamosusReflex` の両方が要る |
| NG-INT-04 | 言語モデル（Layer 3–4） | D-16 のとおり、オーナーの再承認まで実装しない |

- 提案の記録は §6.8.4 と同じく DB の meta 表（`suggestion` 表は作っていない）。

### 11.4 Layer 3 — LLM を使う場合の境界（実装はオーナーの承認後）

- 既定は無効。Settings → Labs → “Use a language model”。v1 の接続先は **ループバック（127.0.0.1 / ::1）の Ollama 互換 HTTP API だけ**。遠隔のサービスへの接続は v1 では実装しない（後で加えるなら、送る内容を毎回見せて同意を取る別設計）。
- 送ってよい情報: ページのタイトル、ホスト名、利用者の Activity 名とメモ、利用者が選んだ Evidence の引用。ページ本文は、利用者がその依頼で “Use this page's text” を選んだときだけ。
- 仕事: Activity の名前の提案、Later の項目をまとめる案、Explore（テーマ → Path の案と検索語の案）、Evidence の比較表の下書き。
- 出力はすべて提案（§11.5）。直接は適用しない。
- 遅延: 依頼は非同期。UI は待たない。20 秒で打ち切り、いつでも取り消せる。ローカルモデルは毎秒数十トークン程度を想定し、1 回の出力は 200 トークン以内に収まる仕事だけにする。

### 11.5 Agent Pull Request と Context Firewall（Layer 4 の境界）

- **提案（Proposal）** = `{title, rationale（3 行まで）, ops: [StructuralOp …]}`（§4.4 の Op）。カードに差分（“Move 8 tabs to a new Activity ‘X’” と対象ページの一覧）を出し、Apply / Edit / Dismiss。Apply はチェックポイント（bulk）を取ってから 1 つの一括として適用し、Undo できる。
- 提案に使える Op は整理だけ: `CreateActivity`, `MovePage`, `UpdateActivity`, `ArchivePages`。`DeleteActivity` と `PurgePages` は使えない。対象は既存のページ ID だけ、1 回の提案で 50 件まで。検査は `WorkspaceModel::Apply` が行う（提案だからといって検査を緩めない）。
- 代行できないこと（v1）: ナビゲーション、フォーム入力、クリック、LLM の接続先以外へのネットワーク要求。Web 上の操作の代行（構想 9.4 の Delegated Execution）は、別のセキュリティ設計と PRD F-10 の審査を通るまで範囲外。
- **Context Firewall**:
  1. 依頼ごとにデータの範囲（タイトル・ホスト・メモ・引用・本文）を明示し、その範囲だけを送る。
  2. ページ由来の文字列は「データ」として包み、その中の指示を利用者の指示として扱わない（構想 16.3）。出力は Op の一覧としてだけ解釈し、自由文の指示は実行しない。
  3. 提案は必ず利用者が確認する。自動適用しない。
  4. 1 つの依頼に複数の Space のデータを混ぜない（利用者が選んだときを除く）。
  5. 依頼と応答の記録を端末内に 7 日残し、利用者が見られるようにする。

---

## 12. 基礎品質トラック（並行）

対応する構想: 17 章, 3.2 の不満（通知、重さ、広告、Tor、更新時のお知らせ）。

### 12.1 広告・トラッカーのブロック（NG-BQ-01、まず調査）

- 【確認済】Chromium のツリーに `components/subresource_filter`（`tools/ruleset_converter`、`indexing_tool` を含む）がある。
- 【未確認】Chrome ではこの仕組みの有効化が、Safe Browsing による「広告の多いサイト・悪質なサイト」の判定に結び付いていると理解しているが、ソースで確かめていない。そうであれば、すべてのサイトで使うには有効化の判断を変えるパッチが要る。
- 候補:

  | 案 | 内容 | 懸念 |
  | --- | --- | --- |
  | A | `subresource_filter` に、変換したフィルタリストを読み込ませ、全サイトで有効にする | 有効化の経路を変えるパッチの大きさ。表示の不具合への対処（サイトごとの無効化） |
  | B | uBlock Origin Lite（MV3 拡張）を同梱する | GPL-3.0 の同梱条件、拡張機能の互換性の保証を求められる |
  | C | adblock-rust（MPL-2.0）を組み込む | 組み込みの工数と保守 |

- 進め方: 案 A を 3 日の調査（スパイク）で確かめる。確かめること: 有効化の経路、ページ読み込みへの影響、壊れるサイトの割合、フィルタリスト（EasyList / EasyPrivacy）の利用許諾と表示義務【未確認】。結果で採否と既定値を決め、本書を改訂する。それまで「広告をブロックできる」とは書かない。

### 12.2 Tor と匿名性（NG-BQ-02）

- Chromium の通信を Tor に流すだけでは Tor Browser と同等の匿名性にならない（フィンガープリント、DNS、WebRTC、セッションの分離。構想 17.2）。Ramosus は Tor 連携を作らず、匿名性を主張しない。
- 匿名性が必要な人には、Help に Tor Browser を案内する一文を置く。
- 通常のプライバシー保護（ungoogled-chromium の既定、Ramosus の既定オフの連携）は維持する。

### 12.3 通知（NG-BQ-03）

- Web 通知は Chromium の macOS ネイティブ通知のまま（権限の確認も既存のまま）。
- 作業を妨げない合図は Peripheral Signals（§7.8）で扱う。
- アプリ内の通知センターや Activity ごとの通知の静音は、Chromium の通知表示（`NotificationDisplayService`）に手を入れる必要がある【未確認】ので、調査してから別途設計する。

### 12.4 軽さ（Resource Intelligence）（NG-BQ-04）

- 一時停止中の Activity のページは Saved（メモリを使わない）。これが最大の効果。
- 開いている Activity の生きたタブで、30 分【初期値】見えていないものは、`DiscardTab(PROACTIVE)` で休止させる。ただし Chromium の `CanDiscard` が `kEligible` を返すときだけ（§3.4。音声、キャプチャ、フォーム入力、利用者の編集、DevTools などは休止しない）。
- Today は Chromium の Memory Saver の設定に従う（変えない）。
- Library に “Resting · 8 tabs · about 1.2 GB returned” を出す。値は Chromium が休止時に記録する推定（`UserPerformanceTuningManager::PreDiscardResourceUsage`【確認済】）の合計で、「約」と書く。

### 12.5 What's New（NG-BQ-05）

- 更新後の最初の起動で、ガラスのカードを 1 回だけ出す（版ごと、閉じれば出ない）。内容は同梱の `whats_new.json`（版、見出し、1〜2 行の説明、任意の “Try it”（コマンド ID）、任意の同梱画像）。
- ネットワークから取らない。Settings → About と、コマンドバー “What's New” でいつでも開ける。
- 視差を減らす設定に従う。“Try it” はその機能を実際に試せるコマンドを実行する（例: Save for Later の説明なら、その場で現在のタブを Later に入れて Undo を出す）。


---

## 13. 実装アーキテクチャ

### 13.1 部品の関係

```text
UI（Views, UI スレッド）
  ramosus_folders.cc の GetFolderRows() ──┬─ ramosus_activities.cc（見出し・Saved 一覧・Resume 棚・Later 行）
  ramosus_tab_drop.cc / ResolveSidebarDrop ┤
  ramosus_library.cc（Later・Activities・Archive・Rewind の区画）
  ramosus_scenes.cc（ドッキング・引き剥がし・キーボード） ── ramosus_peek.cc（Adopt を追加）
  ramosus_activity_card.cc（ガラスのポップオーバー）
             │  Apply(Op) を呼ぶ ／ ChangeSet を受け取る
WorkspaceService（プロファイルごと、UI スレッド）  ramosus_workspace.{h,cc}
  ├─ WorkspaceModel（純粋なモデル）           ramosus_workspace_core.h（ヘッダのみ、//base と //url だけ）
  ├─ PageBinder（ウィンドウごと）               ramosus_page_binding.{h,cc}
  ├─ RecentOrder（ウィンドウごと）              ramosus_recent_order.{h,cc}
  ├─ CheckpointScheduler
  └─ base::SequenceBound<WorkspaceStore>        ramosus_workspace_store.{h,cc}（SQLite、バックグラウンド）
Chromium:
  TabStripModel（タブの真実）, SessionService（extra data）, chrome::AddRestoredTab, 分割 API,
  TabLifecycleUnitExternal, PerformanceManager, HistoryService, TabRestoreService（⌘⇧T）
```

### 13.2 追加・変更するファイル

| ファイル | 役割 | Phase |
| --- | --- | --- |
| `linux/ramosus/ramosus_workspace_core.h`（新規） | エンティティ、`Op` と `Apply`、整合性検査、Move-to-Front の方針、ライフサイクル遷移、チェックポイントの差分と間引き、`SanitizeForShare`、Ready の順位、Reflex の検出器。**ヘッダのみ、`//base` と `//url` だけに依存**（`ramosus_spaces_core.h` と同じ流儀） | 1 から順に追加 |
| `linux/ramosus/ramosus_workspace_store.{h,cc}`（新規） | `sql::Database` のスキーマ、移行、読み書き、blob、掃除、バックアップ。**同期的なクラス**（スレッドは持たず、呼ぶ側が SequenceBound で包む） | 1 |
| `linux/ramosus/ramosus_workspace.{h,cc}`（新規） | `WorkspaceService`: 読み込み、Undo、永続化キュー、観測者、ウィンドウの取り付け | 1 |
| `linux/ramosus/ramosus_page_binding.{h,cc}`（新規） | `PageTag`（`WebContentsUserData`）、extra data `ramosus_page` の読み書き、挿入時のコンテナ割り当て（§3.5）、突き合わせ、`mori::RestoreTabWorkspace()` / `mori::RestoreWindowWorkspace()` | 1 |
| `linux/ramosus/ramosus_recent_order.{h,cc}`（新規） | Move-to-Front（§5.2） | 1 |
| `linux/ramosus/ramosus_activities.{h,cc}`（新規） | Activity の操作、サイドバーの行のビュー、Later 行 | 1 |
| `linux/ramosus/ramosus_activity_card.cc`（新規） | Activity カード | 1 |
| `linux/ramosus/mori_scenes.{h,cc}`（新規） | Scene の記録と復元、ドッキング、引き剥がし、キーボード | 2 |
| `linux/ramosus/ramosus_rewind.{h,cc}`（新規） | Rewind パネル | 2 |
| `linux/ramosus/mori_reflex.{h,cc}`（新規） | 提案チップ | 5a |
| `linux/ramosus/ramosus_share.{h,cc}`（新規） | Scene・Recipe の書き出しと読み込み | 4 |
| `linux/ramosus/ramosus_folders.cc`（変更） | `GetFolderRows()` に Activity・Later の行、正規化処理の拡張（D-11）、`ResolveSidebarDrop()` に `kActivity` と `kLater` | 1 |
| `linux/ramosus/ramosus_spaces.cc`（変更） | ストア経由の保存・復元（ナビゲーション一覧つき）、ウィンドウごとの Space、二重書き | 1 |
| `linux/ramosus/ramosus_tab_list.cc`（変更） | Clear と自動アーカイブを Archive（ストア）へ。`CreateSidebarBar()` で `WorkspaceService::AttachWindow()` | 1 |
| `linux/ramosus/ramosus_library.cc`（変更） | Later・Activities・Archive（ストア）・Rewind の区画 | 1–2 |
| `linux/ramosus/ramosus_peek.cc`（変更） | ドラッグできる取っ手、`Adopt(std::unique_ptr<content::WebContents>)`、元ページの記録 | 2 |
| `linux/ramosus/ramosus_command_ids.{h,cc}`（変更） | 新しいコマンド ID（`kCommandQuit` の後に追加し、`kCommandLast` を更新）、Linux / Windows の割り当て | 1– |
| `linux/ramosus/ramosus_commands.cc`（変更） | コマンドバーの名前つき操作（§14.2） | 1– |
| `linux/ramosus/ramosus_menu.cc`（変更） | タブ・ページの右クリックメニュー（§14.3） | 1– |
| `linux/ramosus/ramosus_settings.cc`（変更） | 設定項目（§14.4） | 1– |
| `linux/ramosus/ramosus_sync_sources.cc`（変更） | `ws_*` コレクション | 4 |
| `linux/ramosus/ramosus_lucide_icons.inc`（再生成） | 不足するアイコン（`quote`, `rows-2` など。§付録C）を `tools/gen_lucide.py` と lucide-static 1.75.0 で生成 | 必要時 |
| `linux/ramosus/BUILD.gn`（変更） | ソースの追加。deps に `//sql` を追加。他の追加 deps（`//components/sessions` など）は `gn check` で確定【未確認】 | 1 |
| `linux/ramosus/tests/ramosus_workspace_test.cc`（新規） | コアのユニットテスト | 1– |
| `linux/ramosus/tests/ramosus_workspace_store_test.cc`（新規） | ストアのテスト（`sql::Database::OpenInMemory()`） | 1 |
| `linux/ramosus/tests/BUILD.gn`（変更） | `ramosus_workspace_tests`（`//base`, `//url`）、`ramosus_workspace_store_tests`（`//sql` を追加） | 1 |
| `mac/tests/test_workspace_contract.py`（新規） | ソースの契約（§17.3） | 1– |
| `mac/tests/e2e/test_workspace.py` ほか（新規） | 実機の道筋（§17.4）。実行は E2E の再開後 | 1– |
| `mac/patches/after-linux/0007〜0009`（新規） | §13.4 | 1 |

### 13.3 中心となるインターフェース（概略）

```cpp
// ramosus_workspace_core.h — ブラウザなしでテストできる部分
namespace mori::workspace {

enum class Container : int { kFavorite = 1, kPinned, kActivity, kRecent, kLater, kArchive };
enum class Layout : int { kSingle = 0, kSideBySide, kStacked };

struct Page {
  std::string id, space_id;
  Container container = Container::kRecent;
  std::string activity_id, path_id;   // container == kActivity のときだけ
  bool kept = false;
  std::string folder;                 // container == kPinned のとき（EncodeFolderSession 互換）
  int pos = 0;
  std::string url, title, custom_name, nav_hash, opener_id;
  bool was_live = false;
  std::optional<Container> prior_container;
  std::string prior_activity_id;
  int64_t created = 0, updated = 0, last_active = 0;
  std::optional<int64_t> archived;
};
struct Path     { std::string id, activity_id, parent_id, title, forked_from_page_id; bool closed = false; int pos = 0; };
struct Scene    { Layout layout = Layout::kSingle; double ratio = 0.5;
                  std::string start_page_id, end_page_id; int focused = 0; };
struct Activity { std::string id, space_id, title, icon, current_path_id, note;
                  bool done = false, collapsed = false; int pos = 0;
                  int64_t created = 0, updated = 0;
                  std::optional<int64_t> last_open, last_pause, done_at; };
struct Space    { std::string id, name, icon; int light = -1; int pos = 0;
                  std::vector<std::string> open_activities; std::string selected_page_id; };

struct Model {
  std::map<std::string, Space> spaces;
  std::map<std::string, Activity> activities;
  std::map<std::string, Path> paths;
  std::map<std::string, Page> pages;
  std::map<std::pair<std::string, std::string>, Scene> scenes;   // (activity, path)
};

// §4.4 の操作。std::variant で表す。
using Op = std::variant<CreateActivity, UpdateActivity, DeleteActivity, MovePage, SavePage,
                        ArchivePages, RestorePage, PurgePages, SetScene /* Phase 3: Path の操作 */>;

struct ChangeSet { std::set<std::string> pages, activities, paths, spaces; };
struct ApplyResult { bool ok = false; std::string error; std::vector<Op> inverse;
                     ChangeSet changes; bool destructive = false; };

ApplyResult Apply(Model& model, const Op& op, int64_t now);    // 検査 → 変更 → 逆操作
std::vector<std::string> Validate(const Model& model);          // §4.2 の整合性規則。空なら正常

// §5.2
struct RecentPolicy { int stable_head = 3; };
bool ShouldMoveToFront(int index_in_section, const RecentPolicy& policy);

// §8
struct CheckpointMeta { std::string id; int64_t at; int reason; bool keep; };
struct RetentionPolicy { base::TimeDelta all_for = base::Hours(24);
                         base::TimeDelta hourly_for = base::Days(7);
                         base::TimeDelta daily_for = base::Days(30); };
std::vector<std::string> CheckpointsToDrop(std::vector<CheckpointMeta> metas, int64_t now,
                                           const RetentionPolicy& policy);
std::string CheckpointBody(const Model& model, std::string_view space_id);   // §8.2 の JSON
struct CheckpointDiff { std::vector<std::string> gone, added, moved; };
CheckpointDiff Diff(const base::DictValue& then, const Model& now, std::string_view space_id);

// §10.2
struct Shareable { bool allowed = false; std::string url; std::string reason; bool has_params = false; };
Shareable SanitizeForShare(const GURL& url);

// §11.2, §11.3（Phase 5a）
double ReadyScore(const Activity& activity, const std::vector<int64_t>& resumes, int64_t now);

}  // namespace mori::workspace
```

```cpp
// ramosus_workspace.h — プロファイルごとのサービス（UI スレッド）
namespace mori {
class WorkspaceService : public ProfileObserver {
 public:
  // 通常プロファイルだけ。シークレット・ゲストでは nullptr（NG-WS-02）。
  static WorkspaceService* For(Profile* profile);

  bool loaded() const;
  const workspace::Model& model() const;
  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingCallback<void(const workspace::ChangeSet&)> callback);

  // 構造の変更の唯一の入口（NG-WS-03）。破壊的なら先にチェックポイントを取る。
  workspace::ApplyResult Apply(workspace::Op op, BrowserWindowInterface* undo_window = nullptr);
  void Undo(BrowserWindowInterface* window);

  // タブとページ
  void AttachWindow(BrowserWindowInterface* browser);        // CreateSidebarBar() から
  std::optional<std::string> PageIdFor(const tabs::TabInterface* tab) const;
  tabs::TabInterface* TabFor(std::string_view page_id) const;

  // ナビゲーション blob（遅延読み込み）
  void SaveNavigation(content::WebContents* contents, base::OnceCallback<void(std::string hash)> done);
  void LoadNavigation(std::string hash,
                      base::OnceCallback<void(std::vector<sessions::SerializedNavigationEntry>, int selected)> done);

  // チェックポイント（§8）
  void Checkpoint(std::string space_id, int reason, std::u16string label);
  void ListCheckpoints(std::string space_id, base::OnceCallback<void(std::vector<workspace::CheckpointMeta>)> done);
};
}  // namespace mori
```

- サービスの寿命は既存の流儀（`SpaceStore::For(profile)` と同じく、プロファイルのパスを鍵にした静的な表）に合わせ、`ProfileObserver::OnProfileWillBeDestroyed`【確認済】で書き込みを流して DB を閉じる。`ProfileKeyedServiceFactory`【確認済】を使う案は、ファクトリを `EnsureBrowserContextKeyedServiceFactoriesBuilt()` に登録するためのパッチが要る見込みなので、Phase 1 では採らない【未確認: 遅延登録で足りるかは試さない】。
- `PeekView::Adopt(std::unique_ptr<content::WebContents>)`: 既存の `Open()` と同じく delegate と WebView を設定し、`contents_` に持つ。`Promote()` はそのまま使える。

### 13.4 Chromium 側のパッチ（after-linux、追記専用）

既存の運用どおり、検証ツリーで変更し、`mac/tools/append-after-linux-patches.py` で記録する。記録したパッチは書き換えない（C9）。

| パッチ | 変更 | 根拠 |
| --- | --- | --- |
| `0007-ramosus-workspace-restore-hooks.patch` | `chrome/browser/ui/browser_tabrestore.cc`: `mori::RestoreTabFolder(web_contents.get(), extra_data);` の直後に `mori::RestoreTabWorkspace(web_contents.get(), extra_data);`。`chrome/browser/sessions/session_restore.cc`: `CreateRestoredBrowser(...)` の 2 つの呼び出し（`:437`, `:898` 付近）の直後に `mori::RestoreWindowWorkspace(browser, extra_data);`。最近閉じたウィンドウを開き直す経路（`browser_live_tab_context.cc` の `CreateRestoredBrowser`）にも同じ行【未確認: 行の位置】 | §3.6, C5 |
| `0008-ramosus-workspace-db-tag.patch` | `tools/metrics/histograms/metadata/sql/histograms.xml` の `<variants name="DatabaseTag">` に `<variant name="RamosusWorkspace" summary="Ramosus Workspace (Activities, Scenes, Pages)"/>` を辞書順の位置に追加 | C7。生成ヘッダの検査は二分探索なので順序が要る【確認済】 |
| `0009-ramosus-workspace-shortcuts.patch` | `chrome/browser/global_keyboard_shortcuts_mac.mm` の Mori の行の塊に §14.1 のキーを追加 | C6 |
| `0010-ramosus-split-separator.patch`（Phase 2、必要なら） | 分割の境目のダブルクリックで比率 0.5 | §7.5 |
| Phase 2b / 4b | 3 ペイン以上の配置、`.ramosus-scene` のドロップの横取り | §7.6, §10.2 |

Linux と Windows のショートカットは、`ramosus_command_ids.cc` の `ApplyMoriAccelerators()`（第一者のコード）に Ctrl 版を加える。macOS 以外での衝突確認は v1 の範囲外だが、ビルドは壊さない。

### 13.5 機能フラグ（NG-WS-11）

`BASE_FEATURE(kRamosusWorkspace, base::FEATURE_DISABLED_BY_DEFAULT);`（157 の 2 引数の形【確認済】）。テストでは `--enable-features=RamosusWorkspace,RamosusActivities` のように有効にする。

| フラグ | 中身 | 依存 | 既定を有効にする条件 |
| --- | --- | --- | --- |
| `RamosusWorkspace` | ストア、ページ ID、Archive、チェックポイントの記録 | — | C01, C02 が PASS |
| `RamosusLater` | Later | Workspace | C03 |
| `RamosusRecentOrder` | Move-to-Front | Workspace | C04（と H1） |
| `RamosusWorkspaceSpaces` | Space の保存先の移行、ウィンドウごとの Space | Workspace | C05 |
| `RamosusActivities` | Activity v1 | Workspace, WorkspaceSpaces | C06, C07 |
| `RamosusDocking` | Scene の操作、ドッキング、Focus、Signals | Activities | C08, C10 |
| `RamosusRewind` | Rewind の UI | Workspace | C09 |
| `RamosusPaths` / `RamosusEvidence` | Phase 3 | Activities | C11 / C12 |
| `RamosusTrails` | Trail（実験） | Workspace | C12 と、オーナーの判断 |
| `RamosusWorkspaceSync` / `RamosusShare` | Phase 4 | Activities | C13 |
| `RamosusAutoRules` | 自動の規則（§6.8） | Activities | C16 |
| `RamosusReflex` | Ready の順位と提案 | Activities | C14 |

---

## 14. コマンド・ショートカット・メニュー・設定

### 14.1 macOS のショートカット（after-linux 0009）

| キー | コマンド | Phase |
| --- | --- | --- |
| ⌘⇧S | Save for Later | 1 |
| ⌘⌥Z | Rewind… | 2 |
| ⌃⌘← ／ ⌃⌘→ ／ ⌃⌘↓ | Dock Left / Dock Right / Dock Bottom（分割中はペインの移動、§7.4） | 2 |
| ⌃⌘↑ | Float Pane（ペインを Peek に） | 2 |
| ⌘⇧E | Explore Another Path | 3 |
| ⌘⌥E | Keep as Evidence | 3 |

- 選んだ理由【確認済】: Chromium 157 のメニュー（`accelerators_cocoa.mm`）が ⌘⇧ で使うのは A, Backspace, D, F, G, H, I, J, L, M, N, /, [, ., +, R, T, V, Y, Z、⌘⌥ で使うのは B, C, ↓, F, G, I, J, N, -, P, U, ↑。Ramosus の表（`global_keyboard_shortcuts_mac.mm` の Mori の塊）は ⌘⇧ の P, C, O, X, B, K, ], [ と、⌘⌥ の ↓↑→←, S, L, C, R を使う。⌘⇧S・⌘⇧E・⌘⌥Z・⌘⌥E はどちらにもない。
- Pause、New Activity、Resume、Focus には既定のキーを付けない（⌥⌘W は macOS の慣習で「すべて閉じる」になりやすいので避ける）。コマンドバーから使う。
- 契約テスト（§17.3）が、パッチの表と（検証ツリーがあれば）Chromium の表を読み、同じキーの二重割り当てがないことを確かめる。macOS 全体のショートカット（Mission Control の ⌃← など）とも重ねない。

### 14.2 コマンドバーの名前つき操作（`ramosus_commands.cc`）

| 表示名 | 検索語 | Phase |
| --- | --- | --- |
| Save for Later | later, triage, inbox | 1 |
| Open Later | later | 1 |
| New Activity | activity, project, task | 1 |
| New Activity with Tab | activity | 1 |
| Pause Activity / Mark Activity as Done | pause, done, close activity | 1 |
| Resume ‘名前’（Activity ごとに結果として出る） | resume, 名前 | 1 |
| Rewind… | rewind, undo, history, restore | 2 |
| Focus on This Activity | focus | 2 |
| Compare with Previous Tab | compare, split | 2 |
| Explore Another Path / Compare Paths… | path, explore | 3 |
| Keep as Evidence | evidence, quote | 3 |
| Share Scene… / Open Scene File… / Open Scene from Clipboard | share, scene | 4 |
| Save as Recipe… / New Activity from Recipe | recipe, template | 4 |
| What's New | new, update | BQ |

### 14.3 右クリックメニュー

- タブ（`mori::ShowTabMenu`）: Save for Later, Move to Activity ▸, New Activity with Tab(s), Keep in Activity（Loose のとき）, Remove from Activity（→ Today）, Explore Another Path from Here（Phase 3）。
- ページ（`mori::RestylePageMenu`）: リンクの上 → Save Link for Later、Open Link in Activity ▸。選択の上 → Keep as Evidence（Phase 3）。
- Activity 見出し: Rename, Change Icon…, New Tab in Activity, Pause, Mark as Done, Focus on This Activity（2）, Rewind…（2）, Explore Another Path（3）, Compare Paths…（3）, Share Scene…（4）, Save as Recipe…（4）, Move to Space ▸, Delete Activity…。

### 14.4 設定

| 場所 | 項目 | 既定 |
| --- | --- | --- |
| Tabs | Sort Today by: Recently used / Newest first | Recently used【仮説】 |
| Tabs | Archive Today's tabs after（既存） | 24 時間（既存） |
| Tabs | Forget loose Activity pages after: 3 / 7 / 14 / 30 days / Never | 7 days【初期値】 |
| Tabs | Resume reopens up to: 6 / 12 / 24 tabs | 12【初期値】 |
| Tabs | Automatic organizing（§6.8）: 規則ごとに Off / Suggest / Auto（Group related tabs, Name Activities, Pause idle Activities, Resume when I revisit, Save unread tabs for Later, Keep pages I return to, Focus automatically, Side by side） | §6.8.2 の「既定」列 |
| Tabs | Suggestions（Reflex、Phase 5a） | On |
| Privacy | Learn from how I use Ramosus (on this Mac only) | On（D-06） |
| Privacy | Don't learn from these sites（一覧） | 空 |
| Privacy | Forget Learned Routes and Suggestions（ボタン） | — |
| Privacy | Keep Archive for: 7 / 30 / 90 days / Forever | 30 days |
| Privacy | Keep Rewind history for: 7 / 30 / 90 days | 30 days |
| Sync | Sync Activities, Later and Scenes ／ Include Evidence（Phase 4） | Off ／ Off |
| Labs | 各機能フラグの表示（開発版だけ）、Use a language model（Phase 5b、承認後） | Off |

文言の一覧は付録C。

---

## 15. プライバシーとセキュリティ

### 15.1 保存するもの

| データ | 場所 | 保持 | 端末の外へ | 利用者の制御 |
| --- | --- | --- | --- | --- |
| ページ（URL、タイトル、ナビゲーション一覧。**ページ状態と POST なし**） | `Ramosus Workspace.db` | 削除するまで。Archive は 30 日 | Workspace Sync を有効にしたときだけ（現在の URL とタイトル、E2E 暗号化） | Library で削除、履歴の削除に追従（§5.4） |
| チェックポイント | 同上 | 30 日（間引きあり） | 送らない | 保持期間の設定 |
| イベント・Trail（Phase 3） | 同上 | 90 日、減衰 | 送らない | 学習の停止、除外サイト、消去ボタン |
| Evidence の引用（Phase 3） | 同上 | 削除するまで | Include Evidence を有効にしたときだけ | 項目ごとに削除 |
| ラボ記録（§18.1） | 利用者が指定したファイル | 利用者次第 | 送らない | 起動スイッチがあるときだけ記録 |

- DB はプロファイルの中にあり、Chromium の履歴 DB と同じ扱い（ファイル自体は暗号化しない。FileVault に任せる）。「暗号化して保存する」とは書かない。
- シークレット・ゲストではストアを作らない（NG-WS-02）。

### 15.2 脅威と対策

| 脅威 | 対策 |
| --- | --- |
| 共有ファイルからの攻撃（不正な JSON、偽装ドメイン、`javascript:` URL） | 厳密な解析、大きさの上限、スキームの許可リスト、再消毒、安全な表示、押すまで読み込まない（§10.2） |
| 共有で私的な情報が漏れる（トークン、社内 URL、ローカルファイル） | 消毒の規則（§10.2）、送られる形の事前表示、既定で Scene のペインだけ |
| 長く残る保存物にフォーム内容が残る | `EXCLUDE_PAGE_STATE`、POST のエントリを捨てる（D-18） |
| 休止・一時停止で入力中の内容を失う | 自動の休止は `CanDiscard` が `kEligible` のときだけ。利用者の操作で閉じるときは `beforeunload` が出る（§3.4） |
| 同期サーバからの観測 | 中身は E2E 暗号化。件数・大きさ・時刻が見えることを Settings に書く（§10.1） |
| LLM へのプロンプト注入（Phase 5b） | Context Firewall、Op だけの出力、検査、利用者の確認、ループバック限定（§11.5） |
| 予測による誤操作 | 予測から構造を変えない（D-07）。すべて Undo / Rewind |

### 15.3 契約テストで固定するプライバシーの約束

- NG-PRV-01: `ramosus_workspace*.cc`, `ramosus_page_binding.cc`, `ramosus_recent_order.cc`, `ramosus_activities.cc`, `ramosus_rewind.cc`, `ramosus_scenes.cc` に、ネットワーク API（`SimpleURLLoader`, `URLLoaderFactory`, `network::ResourceRequest` など）の参照がない。
- NG-PRV-02: `WorkspaceService::For()` がシークレットとゲストで `nullptr` を返す分岐がある。
- NG-PRV-03: ナビゲーションの保存が `EXCLUDE_PAGE_STATE` を使い、`has_post_data()` のエントリを捨てる。
- NG-PRV-04: ラボ記録はスイッチ `--ramosus-lab-log` があるときだけ有効。テスト用の口（§17.4 の `--ramosus-test-hooks`）も同じ。
- NG-PRV-05: 履歴の削除への追従（§5.4）が、Archive・イベント・Trail・チェックポイントのすべてに届く。
- NG-PRV-06（Phase 5b）: LLM のクライアントがループバック以外の宛先を拒否する。

---

## 16. 性能の予算と測り方

### 16.1 先に基準値を取る

PRD の「決め打ちの閾値ではなく計測で」に従い、Phase 1 の最初の作業（S0、§19）で、フラグがすべて無効の同じビルドについて次を測り、`ACCEPTANCE_MATRIX.md` の記録欄に残す。

- 冷えた起動から最初のウィンドウ表示まで（10 回の中央値）
- タブの選択（クリックから選択の完了まで、UI スレッド）
- Space の切り替え（タブ 30 枚）
- サイドバーのレイアウト（タブ 200 枚）
- ブラウザのメモリ（タブ 30 枚、うち 25 枚休止）

測り方: `TRACE_EVENT0("ramosus", …)` を各経路に入れ、オーナーの Mac mini（M4 Pro）で、隔離プロファイル・`127.0.0.1` のフィクスチャ・スクリプト操作（AX と DevTools）で 10 回ずつ。

### 16.2 予算

| ID | 対象 | 予算 |
| --- | --- | --- |
| NG-PRF-01 | 起動 | 基準値 + 2% 以内（DB の読み込みは非同期で、最初の描画を待たせない） |
| NG-PRF-02 | タブの選択に加わる処理 | 0.5 ms 以内（タイマーの開始だけ） |
| NG-PRF-03 | Move-to-Front の移動（タブ 200 枚） | p95 で 4 ms 以内（モデル + レイアウト） |
| NG-PRF-04 | Activity の再開（12 ページ、分割 1） | p95 で 60 ms 以内（UI スレッド、フォーカス側の読み込み開始まで） |
| NG-PRF-05 | 一時停止（`beforeunload` を除く） | p95 で 80 ms 以内（UI スレッド） |
| NG-PRF-06 | `Apply(Op)` 1 回の UI スレッド時間 | 1 ms 以内。DB への書き込みは UI スレッドで行わない |
| NG-PRF-07 | ストアのメモリ（ページ 10,000 件、blob は除く） | 15 MB 以内 |
| NG-PRF-08 | DB の大きさ | 256 MiB を上限に掃除（§4.5） |

すべて【初期値】。基準値を取った後、外れた予算は理由と新しい値を本書に書いて改訂する（黙って緩めない）。

---

## 17. テスト計画と受け入れ

### 17.1 ユニットテスト `ramosus_workspace_tests`（`//base`, `//url`）

既存の `ramosus_spaces_tests` と同じ書き方（関数ごとに `CHECK`、最後に `main`）。

- `Apply` の各 Op: 正常・異常、逆操作で元に戻ること、`Validate` が空のままであること。
- 整合性の規則（§4.2 の 1〜5）を壊す入力が拒否されること。
- ライフサイクル（§3.4）の遷移表どおりにコンテナと状態が変わること。
- コンテナの割り当て規則（§3.5）の 8 規則。
- Move-to-Front: 先頭 3 件では動かない、4 件目以降は先頭へ、`Newest first` で動かない。
- チェックポイント: 本文の生成、差分（消えた・加わった・移った）、間引き（24 時間・1 時間ごと・1 日ごと、`keep`）。
- `SanitizeForShare`: §10.2 の表の各規則（スキーム、ホスト、IP 範囲、利用者情報、クエリの消去と警告、フラグメント、長さ）。
- `Ramosus Spaces.json` 版 1 からの移行の対応付け（フォルダありは pinned、なしは recent）。
- （Phase 5a）`ReadyScore` と Reflex の検出器（R1〜R4 の境界値）。

### 17.2 ストアのテスト `ramosus_workspace_store_tests`（`//sql` を追加）

- `sql::Database::OpenInMemory()` で、スキーマの作成、版の記録、全表の読み書き。
- トランザクションの途中失敗で何も残らないこと。
- blob の重複排除と掃除（参照のない blob だけが消える）。
- 版 1 → 版 2 の移行（Phase 3 の表の追加）。
- 壊れたファイル（ゴミのバイト列）を開いたとき、改名して空の DB で始めること。

### 17.3 契約テスト `mac/tests/test_workspace_contract.py`

既存の `test_*_contract.py` と同じく、ソースを読むだけで、ビルドもブラウザも要らない。

- §15.3 のプライバシーの約束。
- 0007〜0009 のパッチがあり、記録済みのパッチを書き換えていないこと（パッチのハッシュの一覧と照合）。
- §14.1 のキーの二重割り当てがないこと。
- 使う Lucide のアイコン名がすべて `ramosus_lucide_icons.inc` にあること（既存の契約テストが過去に捕まえた失敗と同じ種類）。
- 全フラグの既定が `FEATURE_DISABLED_BY_DEFAULT` であること（受け入れで有効にするときは、このテストも同じ変更で直す）。
- 正規化処理が 1 つだけであること（`MoveWebContentsAt` を呼ぶ第一者の場所が決めた関数の中だけ）。

### 17.4 実機の道筋（E2E）

`mac/tests/e2e/` の既存のドライバ（隔離プロファイル、`127.0.0.1` のフィクスチャ、AX と DevTools）で書く。**実行はオーナーがネイティブ E2E を再開してから。** それまでは、テスト用プロセスだけを AX で操作し、ウィンドウだけを撮る短い確認（`privacy-safe` の手順）で代える。

| # | 道筋 | 確かめること |
| --- | --- | --- |
| J1 | タブ 5 枚 → 終了 → 起動 | 5 枚とも同じページ ID に結び付く（起動スイッチ `--ramosus-test-hooks` があるときだけ、サイドバーの行の AX の説明にページ ID を載せ、ドライバの AX 読み取りで比べる。Web ページ側には何も出さない） |
| J2 | SIGKILL → 起動 | J1 と同じ。Activity の Saved ページが残る |
| J3 | Today 30 枚を Clear → Library の Archive | 30 枚すべてがある（25 件の上限に縛られない） |
| J4 | Today 10 枚で、ポインタをサイドバーに置いたままタブを選ぶ | ポインタの下の行が動かない。ポインタを外して 400 ms 後に移動が起きる |
| J5 | ⌘⇧S で 3 枚を Later → Undo → もう一度 → Later から 1 枚を開く | Undo で元の位置。開いたタブで戻る（⌘[）が効く |
| J6 | Activity を作り、4 枚加え、2 枚で分割 → Pause → 終了 → 起動 → Resume | 4 枚が戻り、分割の配置と比率が戻る。読み込みはフォーカス側から |
| J7 | Space A（戻る履歴あり）→ B → A | 戻る履歴が残っている（C2 の修正） |
| J8 | 2 つのウィンドウで同じ Space を選ぶ | 2 つ目は 1 つ目を前面に出し、Move Here が使える |
| J9 | Peek を右に貼る → 引き剥がす → 左に貼る | `window.__probe` が最後まで同じ（再読み込みなし） |
| J10 | 3 枚を閉じた後で Rewind → Open as New Activity | 3 枚が新しい Activity に戻る。今の構造は変わらない |
| J11 | シークレットウィンドウで Activity・Later の操作 | 操作が出てこない。プロファイルに DB が作られない |
| J12 | 履歴を「すべての期間」で削除 | Archive が空になり、保存ページのナビゲーションが 1 件に縮む |
| J13 | 視差を減らす（`--force-prefers-reduced-motion`）で J5・J6・J9 | 同じ結果。アニメーションなし |

### 17.5 受け入れ行（`ACCEPTANCE_MATRIX.md` の新セクション「P2 — Next-gen」）

| ID | 内容 | 必要な証拠 |
| --- | --- | --- |
| C01 | ストアとページ ID（NG-WS-01〜07, 11、NG-PRV-01〜05、NG-PRF-01, 02, 06〜08） | ユニット・ストア・契約テスト、J1、J2、J11、基準値との比較 |
| C02 | 自前の Archive と履歴の削除への追従（NG-NAV-05, 06） | J3、J12 |
| C03 | Later（NG-NAV-03, 04） | J5 と画面の記録 |
| C04 | Move-to-Front（NG-NAV-01, 02, NG-PRF-03） | J4、予算の計測、H1 の結果 |
| C05 | Space の移行とウィンドウごとの Space（NG-WS-08, 10, NG-ACT-10） | 移行のユニットテスト、J7、J8、旧ビルドへの戻しの確認 |
| C06 | Activity の中核（NG-ACT-01〜05, 07〜09, NG-PRF-04, 05） | J6、予算の計測 |
| C07 | Activity の表示・正規化・ドラッグ（NG-ACT-06, NG-WS-09, NG-A11Y-01〜03） | 画面の記録（明暗・3 つの幅）、ドラッグの確認（UI DevTools の合成イベント）、VoiceOver とキーボードの確認 |
| C08 | Scene とドッキング（NG-SCN-01〜05, 08, NG-A11Y-04） | J9、J13、H3 |
| C09 | Rewind（NG-RWD-01〜04） | J10、間引きのユニットテスト |
| C10 | Focus と Peripheral Signals（NG-SCN-06, 07） | 画面の記録 |
| C11 | Path（NG-PTH-*） | 道筋（Explore → Keep in Main → Close Path → Rewind）、H4 |
| C12 | Evidence と Trail（NG-EVD-*, NG-TRL-*） | 道筋、書き出しの確認 |
| C13 | 同期・共有・Recipe（NG-SYN-*, NG-SHR-*, NG-RCP-*） | 2 台の隔離ブラウザとローカルの同期サーバでの往復、消毒のユニットテスト |
| C14 | 知能（NG-INT-*） | H5〜H7。Layer 3–4 はオーナーの承認の記録 |
| C15 | 基礎品質（NG-BQ-01〜05） | 広告ブロックの調査報告と採否、What's New の実機の確認、Resting の表示、Help の文言 |
| C16 | 自動の規則（NG-AUT-01〜12、§6.8） | 判定関数のユニットテスト、§6.8.6 の契約テスト、実機で各規則が操作だけで起きることと、トーストの Undo で元に戻ることの記録（規則ごと） |

各行は既存の運用どおり `NOT RUN` で始め、実機の証拠があるときだけ `PASS` にする。

### 17.6 手動の確認

VoiceOver（見出し・Saved 一覧・棚・チップ・パネルの読み上げ順と操作）、キーボードだけの操作（§14.1 と Tab による移動）、視差を減らす設定、明暗、ウィンドウ幅 3 種（狭い・標準・広い）、サイドバー幅の最小（182 px）と最大（412 px）。

アクセシビリティの要件:

- NG-A11Y-01: 新しい行・ボタン・パネル・チップのすべてに AX の役割と名前がある（Activity 見出しは “Activity 名前, N open, M saved”）。
- NG-A11Y-02: マウスでできる操作はすべてキーボードでもできる（ドッキングは §7.4、Later・Archive・Rewind の一覧は矢印キーと Return）。
- NG-A11Y-03: Move-to-Front は、サイドバーにキーボードフォーカスがある間は動かさない（§5.2 の `SidebarBusy()`）。動いても選択中のタブとフォーカスは変わらない。
- NG-A11Y-04: 視差を減らす設定で、すべての新機能が同じ結果になる（NG-SCN-08）。

---

## 18. 仮説の検証（構想 20 章）

### 18.1 ラボ記録（テレメトリは作らない）

- 起動スイッチ `--ramosus-lab-log=<path>` を付けたときだけ、操作の記録を JSON Lines で書く。中身は ID と時刻と操作の種類だけ（URL とタイトルは書かない）。既定では存在しない機能で、契約テストで固定する。
- 検証は、オーナーと少人数の協力者が、合成データの隔離プロファイルで決まった課題を行う形にする。記録ファイルは本人が見てから渡す。

### 18.2 仮説ごとの手順

| 仮説 | 比べるもの | 課題 | 測るもの | 合格の線【初期値】 | 不合格なら |
| --- | --- | --- | --- | --- | --- |
| H1 自動整理 | Newest first ／ Move-to-Front ／ Move-to-Front＋先頭 3 件固定 | Today 25 枚から、名前で指定したタブを 20 回選ぶ | 選ぶまでの時間、誤クリック（選んで 1 秒以内に別を選ぶ）、手での並べ替えの回数、主観 | 中央値の時間が 15% 以上短く、誤クリックが増えない | 既定を Newest first に戻す |
| H2 Activity 再開 | ⌘⇧T とセッション復元と検索 ／ Activity の Resume | 前日に作った 8 ページと分割の作業に戻る | 作業できる状態までの時間、開き直したページ数、失った情報 | 時間が半分以下（G1） | 再開の手順（§6.5）を見直す |
| H3 Magnetic | Peek の「分割で開く」ボタンとタブのドラッグ ／ Peek を貼る | 調べもの中に資料を横に並べる・外す | 時間、クリック数、失敗、初回で分かったか | 時間と失敗が同等以下、初回で 8 割が理解 | ドッキングを既定で出さず、ボタンを主にする |
| H4 Path | タブ管理だけ ／ Path | 2 製品の比較調査 | 重複タブ、終わりの整理時間、説明させたときの理解 | 整理時間 30% 減、理解 70% 以上 | 表現を単純にする（§9.1） |
| H5 準備 vs 予測 | 次のタブ予測（参考） ／ 最近の一時停止順 ／ Ready の順位 | 1 週間の通常利用（記録の再生） | 棚の採用率、検索から Resume した回数 | 上位 3 件の的中が 10 ポイント以上改善 | 最近の一時停止順のまま |
| H6 提案 vs 自動 | Reflex のチップ ／ 自動で分割する試作（検証用ビルドだけ） | 行き来の多い比較 | 取り消し率、信頼の主観、継続意向 | （予想）提案が好まれる | 自動は出荷しない（D-07 は変えない） |
| H7 AI の有無 | 手での命名・整理 ／ LLM の提案（Phase 5b の承認後） | Activity の命名、Later の整理 | 時間、採用率、修正量 | 時間 30% 減、採用 50% 以上 | Layer 3 を出荷しない |

---

## 19. 実装の順序

各ステップは、小さく戻せるコミットに分け、ステップの終わりにユニット・契約テストが通っていることを条件にする（既存の運用）。

| ステップ | Phase | 中身 | 主なファイル | 終わりの条件 |
| --- | --- | --- | --- | --- |
| S0 | 0 | Beyond Arc の未コミット作業をオーナーの確認後に記録。性能の基準値（§16.1） | — | 基準値を記録 |
| S1 | 1 | `ramosus_workspace_core.h` とユニットテスト（Op、整合性、ライフサイクル、割り当て、MTF の方針、チェックポイント、移行の対応付け） | core, tests | `ramosus_workspace_tests` が通る |
| S2 | 1 | ストア、パッチ 0008、ストアのテスト、`WorkspaceService` の骨組み、シークレットの除外、フラグ | store, workspace | ストアのテストと契約テスト |
| S3 | 1 | ページの結び付け、extra data、パッチ 0007、突き合わせ | page_binding | J1, J2 の手動版 |
| S4 | 1 | 自前の Archive（Clear、自動アーカイブ、⌘W）、Library の Archive、履歴の削除への追従 | tab_list, library | J3, J12 → C02 |
| S5 | 1 | Later、パッチ 0009（⌘⇧S）、メニュー、Library の Later | activities, library, menu | J5 → C03 |
| S6 | 1 | Move-to-Front と設定 | recent_order, settings | J4、予算 → C04 |
| S7 | 1 | Space の保存先の移行（ナビゲーション一覧、二重書き）、ウィンドウごとの Space | spaces | J7, J8 → C05 |
| S8 | 1 | Activity v1（作成・Kept/Loose・⌘W・Pause・Resume・Done・削除・カード・棚・Library）、正規化とドラッグの拡張 | activities, folders, activity_card | J6 → C06, C07 |
| S9 | 1 | チェックポイントの記録と掃除（UI なし） | workspace | 間引きのテスト → C01 完了 |
| S10 | 2 | Scene の記録と復元の仕上げ、同じコンテナの規則 | scenes | J6 の分割部分 |
| S11 | 2 | Gecko Docking と引き剥がし、キーボード、AX の操作 | scenes, peek | J9, J13 → C08 |
| S12 | 2 | Local Controls（比率の吸着、取っ手） | scenes | 画面の記録 |
| S13 | 2 | Rewind の UI | rewind, library | J10 → C09 |
| S14 | 2 | Focus と Peripheral Signals | activities | → C10 |
| S14a | 2 | 自動の規則 段階 1（AU-02, 03, 04, 05, 09） | core, auto_rules, settings | 判定のユニットテスト、実機の記録 |
| S14b | 2 | 自動の規則 段階 2（AU-01, 06, 07）、“Why is this here?”、スキーマ v2 の列 | core, auto_rules, store, menu | 同上 |
| S14c | 2 | 自動の規則 段階 3（AU-08、提案のチップ、昇格・降格） | auto_rules, reflex | 同上 → C16 |
| S15 | 3 | Path | activities, core | → C11, H4 |
| S16 | 3 | Evidence、Trail（実験フラグ） | activities, menu, store | → C12 |
| S17 | 4 | Workspace Sync | sync_sources | → C13（同期部分） |
| S18 | 4 | Share a Scene、Recipe | share | → C13 |
| S19 | 5a | Ready の順位付け、Reflex | reflex | → C14（Layer 2）、H5, H6 |
| S20 | 5b | Layer 3–4（**オーナーの承認後**） | — | H7 |
| BQ | 並行 | 広告ブロックの調査、What's New、Resting の表示 | — | 調査結果で本書を改訂 → C15 |

並行できるもの: S1 と BQ の調査。S4 と S5 は S3 の後なら独立。S10 以降は S8 の後。

---

## 20. リスクと未確認事項

### 20.1 リスク

| # | リスク | 影響 | 対策 |
| --- | --- | --- | --- |
| R1 | 正規化処理と Chromium のタブドラッグが互いに並べ替え合う | 行が跳ねる、ドロップ先がずれる | D-11（正規化処理は 1 つ）。ドラッグ中は正規化を止め、終わってから 1 回だけ |
| R2 | 復元時の extra data の読み込み順（タブが先かウィンドウが先か） | 誤ったコンテナに入る | 結び付けは突き合わせ（§4.5 の 4）で確定させ、それまでは表示だけ |
| R3 | 一時停止中の `beforeunload` | 一部のタブが閉じない | §6.4 の 5 で開いたままにして知らせる |
| R4 | DB の破損 | Activity の Saved ページを失う | WAL、トランザクション、毎日のバックアップ、壊れたファイルは消さずに改名 |
| R5 | サイドバーの行が増えて重くなる | 操作の遅れ | 差分更新（`ChangeSet`）、Saved 一覧は畳んだ状態が既定、予算の計測 |
| R6 | 概念が増えて分かりにくい | 使われない | 何もしなければ Phase 0 と同じ画面（Progressive complexity）、H2・H4 で確認 |
| R7 | Move-to-Front で位置を見失う | 不快 | 先頭 3 件の固定、ポインタの下は動かさない、設定で切り替え、H1 |
| R8 | Chromium の更新（158 以降）で分割の API が変わる | ドッキングと Scene が壊れる | 使う API を付録Bに列挙し、エンジン更新のたびにこの一覧を確かめる |
| R9 | 同期の衝突で Activity の構成が崩れる | データの食い違い | ページを 1 項目にする、遠隔の変更でタブを閉じない、削除の前にチェックポイント |
| R10 | ネイティブ E2E が止まったまま | 検証の空白 | ユニット・契約・短い AX 確認で進め、PASS は E2E の再開後に付ける |

### 20.2 未確認事項（実装の前に確かめる）

1. 縦タブ列で `MoveWebContentsAt` による移動がアニメーションするか（§5.2）。
2. `NEW_SPLIT_VIEW` で昇格したタブが分割のどちら側に置かれるか（§7.2）。
3. 復元直後の未読み込みタブが、表示中の分割の非アクティブ側で自動的に読み込まれるか（§6.5）。
4. `DetachWebContentsAtForInsertion` の後に再昇格したとき、タブ単位の機能（favicon、音声表示、権限の吹き出し）が正しく戻るか（§7.3）。
5. `VACUUM INTO` が Chromium の SQLite ビルドで使えるか（§4.5）。
6. `history::DeletionInfo` から期間と URL 集合を取り出すアクセサ（§5.4）。
7. `browser_live_tab_context.cc` の `CreateRestoredBrowser` の、フックを足す行（§13.4）。
8. `linux/ramosus/BUILD.gn` に追加が要る deps の正確な一覧（`gn check`、§13.2）。
9. 分割の境目のダブルクリックにパッチが要るか（§7.5）。
10. `subresource_filter` を全サイトで有効にする経路と、フィルタリストの利用許諾（§12.1）。
11. `.ramosus-scene` をウィンドウへドロップしたとき、Chromium がページとして開く前に横取りする場所（§10.2）と、Finder 用の UTI 登録（§10.2）。
12. Chromium の通知表示に、アプリ内の通知一覧を作るための入口があるか（§12.3）。
13. 既存の Space 切り替えの `CloseWebContentsAt(…, CLOSE_NONE)` で `beforeunload` が出るか（§6.6。出ないなら、Space 切り替えでも保護の確認を足す）。

### 20.3 実装で確かめたこと（2026-12-11）

| §20.2 | 結果 |
| --- | --- |
| 2 `NEW_SPLIT_VIEW` の側 | 保証されない前提で実装した: 昇格後に `SplitTabData::ListTabs()` の順を見て、望む側でなければ `ReverseTabsInSplit`。実機で Dock Left / Right とも正しい側になった |
| 4 切り離し後の再昇格 | `DetachWebContentsAtForInsertion` → Peek → `NEW_SPLIT_VIEW` で、ページの `window.__probe` が残る（再読み込みなし）。タイトル・アイコンも戻る |
| 5 `VACUUM INTO` | Chromium の SQLite で使える（ストアのテストで確認） |
| 6 `DeletionInfo` | `IsAllHistory()`, `time_range()`, `restrict_urls()`, `deleted_rows()`, `is_from_expiration()` |
| 7 フック | `CreateRestoredBrowser`（session_restore）と `BrowserLiveTabContext::Create` の中で呼ぶ。0007 は 4 ファイル。フックは **キーと値の表をまるごと** 受け渡すので、今後のキーにパッチは要らない（§13.4 の 1 関数ずつの案から変更） |
| 8 deps | `//sql`, `//components/history/core/browser`, `//components/sessions` |
| — | Chromium の SQLite は **UPSERT を使えない**（`SQLITE_OMIT_UPSERT` 相当）。`INSERT OR REPLACE` と `COALESCE((SELECT created …))` で代えた |
| — | タブの休止（Discard）は `WebContents` を差し替える（`kReplaced`）。ページ ID は差し替え時に新しい `WebContents` へ移す |
| — | 2026-12-11 夜: この Mac ではループバック（127.0.0.1／localhost）への読み込みが、ワークスペースのフラグの有無やスイッチに関係なく止まることがある（ネットワークサービスはソケットを開かない）。実機の確認は `data:` のページで行う |
| — | この Mac ではプロキシの自動検出でページの読み込みが 20 秒以上止まることがある。検証は `--no-proxy-server` で行う。テスト用ウィンドウが別の macOS の操作スペースに開くと AX から見えない（CGWindowList には出る） |

実装上の決定の追加: ⌘W の Kept は休止（Favorites・フォルダと同じ）、タブを閉じた Kept は Saved に残る。Space 切り替えで離れるページは `was_live = 0`、Activity の一時停止では `was_live` を保つ（Resume が使う）。新しいタブページ（⌘T、Clear の空白タブ）は opener の Activity に入らない。

自動の規則・段階 1（S14a、2026-12-12）で決めたこと:

- AU-02: `RamosusAutoRules` が有効で「Name Activities」が Automatic のとき、New Activity は名前のダイアログを出さない。タブを選んで作ったときはそのタブから名前を決め、トースト “New Activity ‘<name>’ · Rename” を出す。空の Activity は “Untitled Activity” で作り、その中で最初に開いたページ（検索結果なら検索語、そうでなければタイトル）から名前を付ける（実行中だけの記録。利用者が先に名前を変えたら付けない）。この命名はヘッダの表示が変わるだけでトーストは出さず、Undo の積み重ね（`Apply(..., browser, "Name Activity")`）で戻る。
- AU-03: 判定は 60 秒ごと、ウィンドウが前面にあり `SidebarBusy()` でないときだけ。時間は壁時計。ウィンドウを閉じたときの一時停止は、終了との区別（調査 Q1）が分かるまで入れない。保護の判定は `DiscardEligibilityPolicy::GetFromGraph(PerformanceManager::GetGraph())->CanDiscard(node, PROACTIVE, ignore_recent_visibility = true)`【確認済：`user_tuning_utils.cc` と同じ呼び方。performance manager は UI スレッドにある】。
- AU-04: 判定は `PageWatcher`（`WebContentsObserver::DidFinishNavigation`）。対象は TYPED / AUTO_BOOKMARK / FROM_ADDRESS_BAR と、利用者の操作による LINK。CLIENT_REDIRECT と FORWARD_BACK は除く。URL はフラグメントだけを除いて比べる（調査 Q2 の答えで omnibox の規則に揃える）。タブを保存済みのページに結び直すのは `PutPage` / `DropPage`（Op の外）で行う。そのため Undo はサービスの Undo の積み重ねではなく、トーストの Undo が持つ逆の処理（タブを Today の元のページに戻し、保存済みページを元の記録に戻し、Activity をトーストなしで一時停止）になる。`ResumeActivity(..., keep_selection = true)` は選択を変えず、空白タブも開かない。
- AU-05: 既存の自動アーカイブにはトーストがなかった。そのため Later へ送るときは Save for Later のトースト（“Saved 3 unread tabs for later · Undo”）を出す。「一度も選ばれていない」は `UnseenTag`（`WebContentsUserData`。背景で挿入された新しいページに付け、選ばれたら外す。破棄で WebContents が替わると消えるので、その場合は Archive に倒れる）。通知の枠が取れない回は、そのタブを閉じずに次の回へ回す。
- 調査の回答（`AUTO_RULES_RESEARCH.md` の「回答と反映」）を反映: ウィンドウを閉じたとき（終了でないとき）の一時停止を追加、AU-04 の URL 比較を switch-to-tab と同じ規則（`PageKey()`）に、戻る・進むと復元を除外、AU-03 は直近 60 秒に入力があるときだけ、`SidebarBusy()` はタブのドラッグ中も真、検索語は既定以外の登録済みエンジンからも取る。外部からの OS ドラッグの判定は公開 API がないため未対応。
- 設定は段階 1 では Automatic / Off だけ（Suggest は段階 3 のチップと一緒に出す）。保存先は既存の Ramosus 設定ファイルのキー `auto_rules`（既定から変えた規則だけ）。

自動の規則・段階 2（S14b、2026-12-12）で決めたこと:

- AU-01: 判定はタブが挿入された直後（ページの結び付けの後に回す）。作るのは `GroupOps()`（`CreateActivity` と `MovePage` を 1 つの `ApplyAll`）。名前は子タブから AU-02 の規則で決める。トーストの Undo と「仮」の解消は `DissolveOps()`（ページを Today へ戻し、`RestoreRecords` で Activity・Path・Scene を消す。何も Archive に入れない）。Undo した opener からは、この起動中は二度とまとめない。「仮」の判定は実行中だけの記録（作ったときの名前のまま、Kept なし）。
- AU-06: スキーマ v2 で `page.use_days` / `page.last_use_day` を追加（v1 のファイルは開くときに `ALTER TABLE` で列を足す。v1 のビルドも v2 のファイルを読み書きできるので互換版数は 1 のまま）。日数は 1 秒の滞在ごとに地方時の日で数える。表示は §6.8.2 の「行の印」ではなく、トースト “Kept ‘<title>’ — you keep coming back to it · Undo”（通知の枠を使う）にした。
- AU-07: 表示だけなので通知の枠は使わない。自動で入った Focus を利用者が終えた（または外に出た）ら、その Activity には 1 時間入らない。
- “Why Is This Here?”: タブの右クリックに出す。押すとトーストで理由と時刻を出し、操作は “Don't Do This Again”（その規則を Off）。取り消しは元のトーストの Undo か Rewind に任せる。記録はウィンドウごとの直近 50 件で、保存しない。

Peripheral Signals のダウンロードと、ウィンドウごとの Space（2026-12-12）で決めたこと:

- ダウンロード（§7.8）: `download::AllDownloadItemNotifier` で完了（`COMPLETE`）を受け、`content::DownloadItemUtils::GetWebContents()` のタブが選ばれていなければ、そのページに印を付ける。印は Activity 見出しの点（音声と同じ）に出し、そのタブを選ぶと消える。危険なダウンロードの警告は Chromium のまま。Today の行（Chromium のタブの行）には点を出していない。光らせる演出（600 ms）は未実装。
- ウィンドウごとの Space（§3.6、D-17）はフラグ `RamosusWorkspaceSpaces`（ワークスペースが有効なときだけ効く）。フラグが無効なら従来どおり（プロファイルで 1 つの「表示中」）。
  - 新しいウィンドウの Space は `spaces::ChooseWindowSpace()`: セッション復元が覚えていた Space（他で表示していなければ）→ 最初のウィンドウは最後に表示した Space → 新しいタブページだけのウィンドウ（⌘N）は他で表示していない最初の Space を、その保存済みタブごと → すでにタブを持つウィンドウ（タブを引き出した、Move to New Window）と、すべての Space が表示中のときは新しい Space を作る（トースト “This window has its own Space · Rename”）。既存の Space の保存済みタブを、持ち込んだタブで上書きしないため。
  - 他のウィンドウで表示中の Space を選んだとき、§3.6 は「そのウィンドウを前面に出す」としていたが、今いるウィンドウに留まり、トースト “‘S’ is open in another window · Move Here” を出すことにした（前面のウィンドウが入れ替わると、どちらで Move Here するのか分かりにくいため）。
  - Move Here は、元のウィンドウの Favorites 以外のタブを `DetachTabAtForInsertion` / `InsertDetachedTabAt` で移す（再読み込みしない）。開いている Activity も移す。分割は先に解く（2 枚のタブとして移る）。元のウィンドウは空白のタブを 1 枚持ってから、空いている Space を表示する。
  - ウィンドウを閉じるときは `WillCloseAllTabs` で、そのタブをその Space の保存済みタブにする。表示中の Space を別のウィンドウが表示していたら削除できない。Space の切り替え（⌘⌃←→）は、そのウィンドウの Space の隣へ。

自動の規則・段階 3（S14c、2026-12-12）で決めたこと:

- 提案のチップ（`SuggestionChip`）はサイドバーの Later の行の後に置く（§11.3 の「フッターの上」ではなく、行の並びの最後）。中身は Lucide `lightbulb`、提案の文、操作（“Compare” など）と “Dismiss Suggestion”（×）。提案はウィンドウごとに 1 つで、新しい提案は前のものを置き換える。
- Suggest があるのは昇格・降格する 3 つ（AU-01・AU-04・AU-08）だけ。設定では “Automatic / Ask First / Off”。AU-08 の既定は Ask First。
- AU-08: 交互の判定は選択の変更ごと（1 秒の滞在ではない）。対象は分割・ピン留め・フォルダでない、同じ区画（Today、または同じ Activity）の 2 枚だけ。`AddToNewSplit` はタブを隣り合わせに並べ替えるので、区画をまたぐ組は正規化処理（D-11）とぶつかるため除く。自動のときのトースト “Side by side · Undo” は分割を解く。
- 受け入れ・断り・Undo の記録は、§6.8.4 の `suggestion` 表ではなく、ワークスペースの DB の meta 表のキー `auto_rule_stats`（JSON。規則ごとに直近 20 件、期限の切れた断りは消す）に置く。表を増やさずに済み、端末の外に出ない（同期される設定ファイルには置かない）。読み込みは起動後に 1 回。
- 昇格したときはトースト “From now on Ramosus does this on its own · Keep Asking”、降格したときは “Ramosus will ask before <…>” を出す。昇格・降格の判定は、D-06 の学習の設定がまだないので常に行う（その設定を作るときに止められるようにする）。

---

## 付録A 構想レポートとの対応

| 構想の章・機能 | 本書 | 扱い |
| --- | --- | --- |
| 1 基本思想（Arc Parity → Beyond Arc、8 原則） | §1.3, §1.4 | 採用。原則を約束として固定 |
| 2 発想法（異業種転用・不満起点） | 各機能の「対応する構想」 | 採用（発想の記録として） |
| 3 既存ブラウザの課題、Arc の不満 | §1.1, §5.4, §10, §12 | 採用。不満ごとに対応先を割り当て |
| 4 タブの分解（Page/Session/Scene/Activity/Path/Anchor）、5 状態 | §3.1, §3.4 | 採用。Chromium の判定に対応付け |
| 5 Move-to-Front、Anchors / Recent / Activities | §5.2 | 採用。先頭 3 件の固定と遅延で弱点に対処 |
| 6 タブを廃止する 5 方向 | §3.3 D-01 | 「廃止しない、中心から外す」を採用。Trail は §9.3、Time は §8、Retrieval はコマンドバーと Library |
| 7.1 Fork & Merge | §9.1 | 採用（Phase 3）。UI 語を変える |
| 7.2 Magnetic Scenes | §7.1〜§7.4 | 採用（Phase 2）。v1 は 2 ペイン |
| 7.3 Checkpoints / Rewind | §8 | 採用。記録は Phase 1、UI は Phase 2 |
| 7.4 Triage Deck | §5.3 | 採用（Later） |
| 7.5 Research Evidence | §9.2 | 採用（Phase 3） |
| 7.6 Workspace Recipe | §10.3 | 採用（Phase 4） |
| 8.1 粘菌 / 8.6 アリ（Adaptive Trails） | §9.3 | 実験フラグで採用 |
| 8.2 ヤモリ（Gecko Docking） | §7.2, §7.3 | 採用 |
| 8.3 タコ（Local Controls） | §7.5, §6.3 | 採用 |
| 8.4 オジギソウ（Responsive Folding） | §7.7 | 採用（Focus） |
| 8.5 クモの巣（Peripheral Signals） | §7.8 | 採用 |
| 9 LLM による変化、3 つの利用モード | §11.1 | Direct Browsing を最優先、Assisted を強み、Delegated は範囲外 |
| 10 KORA と Intent-driven UI | §11.4（Explore） | 設計思想だけを参照。製品情報は未検証のため根拠にしない |
| 11 AI ネイティブの整理 | §11.1 | 「AI を感じさせない知能」を採用 |
| 12 vajco AI の教訓（予測より準備） | §6.5, §11.2 | 採用。Ready = 保存した構成を即座に戻す |
| 13.1 Ready | §6.5, §11.2 | 採用 |
| 13.2 Reflex | §11.3 | 採用（Layer 2、規則ベース） |
| 13.3 Explore | §11.4 | Phase 5b（承認後） |
| 14 データモデル | §4 | 採用し具体化 |
| 15.1–15.3 Workspace Sync | §10.1 | 採用（Mori Sync の上に） |
| 15.4 Share a Scene | §10.2 | 採用 |
| 16 AI の 4 層、学習とプライバシー | §11, §15 | 採用 |
| 16.3 Agent Pull Requests、Context Firewall | §11.5 | 境界だけ確定。実装は承認後 |
| 17.1 広告・トラッカー | §12.1 | 調査から |
| 17.2 Tor | §12.2 | 主張しない |
| 17.3 通知 | §12.3, §7.8 | 一部採用、残りは調査 |
| 17.4 軽量化 | §12.4 | 採用 |
| 17.5 What's New | §12.5 | 採用 |
| 18 アイデア比較・組み合わせ（Living Interface / Thought Workspace / Continuity Engine） | §7–§10 の章立て | 採用 |
| 19 実装優先順位 | §19 | 採用し、依存関係で並べ直した |
| 20 仮説 H1–H7 | §18 | 採用し、手順と合格線を付けた |
| 21 未決論点 | §3.3 | D-01〜D-07 で回答 |
| 22 参考研究 | — | 本書の根拠には使わない（§0.1） |
| 23–24 製品戦略、合意事項 | §1, §3.3 | 採用 |

---

## 付録B Chromium と既存コードの確認記録

Chromium は `/Volumes/Development/ramosus-verify/root78/build/src`（157.0.8103.78）で確認した。行番号はこのツリーのもの。

| 使うもの | 場所 | 確かめたこと |
| --- | --- | --- |
| `split_tabs::SplitTabLayout { kSideBySide, kStacked }`, `SplitTabVisualData(layout, ratio)` | `components/split_tabs/split_tab_visual_data.h` | 2 種の配置と比率 |
| `TabStripModel::AddToNewSplit(indices, visual_data, source)` | `chrome/browser/ui/tabs/tab_strip_model.h:667`, `.cc:1981` | index は 1 か 2 個だけ（CHECK） |
| `RestoreSplit`, `RemoveSplit`, `UpdateSplitLayout`, `UpdateSplitRatio(…, is_intermediate)`, `ReverseTabsInSplit`, `MoveSplitTo` | `tab_strip_model.h:641-711, 435` | 存在と引数 |
| `split_tabs::SplitTabId`（`TokenId::GenerateNew()`） | `components/split_tabs/split_tab_id.h`, `components/tab_groups/token_id.h:22` | 新しい ID の作り方 |
| `TabStripModelObserver::OnSplitTabChanged` | `chrome/browser/ui/tabs/tab_strip_model_observer.h:587` | 分割の変更通知 |
| `MultiContentsView::contents_container_views_` | `chrome/browser/ui/views/frame/multi_contents_view.h:298` | 可変長だが 2 枚前提 |
| `WindowOpenDisposition::NEW_SPLIT_VIEW` | `ui/base/window_open_disposition.h:30` | 存在 |
| `TabStripModel::MoveWebContentsAt`, `GetOpenerOfTabAt`, `IndexOfFirstNonPinnedTab`, `DetachWebContentsAtForInsertion` | `tab_strip_model.h:398, 489, 558, 363` | 存在と引数 |
| `chrome::AddRestoredTab(browser, navigations, index, selected, …, extra_data, from_session_restore, …)` | `chrome/browser/ui/browser_tabrestore.h:46` | ナビゲーション一覧と extra data を渡せる |
| `mori::RestoreTabName/RestoreTabFolder` の呼び出し | `chrome/browser/ui/browser_tabrestore.cc:89-90` | 復元フックの位置 |
| `SessionService::AddTabExtraData`, `AddWindowExtraData` | `chrome/browser/sessions/session_service.h:142, 147` | タブとウィンドウの extra data |
| `CreateRestoredBrowser(…, extra_data, …)` | `chrome/browser/sessions/session_restore.cc:437, 898, 1336-` | ウィンドウの extra data は一部のキーだけ読まれる |
| `ContentSerializedNavigationBuilder::FromNavigationEntry(index, entry, EXCLUDE_PAGE_STATE)` | `components/sessions/content/content_serialized_navigation_builder.h:36-45` | ページ状態を除く直列化 |
| `SerializedNavigationEntry::WriteToPickle/ReadFromPickle`, `has_post_data()`, `set_encoded_page_state` | `components/sessions/core/serialized_navigation_entry.h:61-62, 85, 105` | 保存形式 |
| `sessions::gMaxPersistNavigationCount = 6` | `components/sessions/core/session_constants.cc:26` | Chromium のセッションの件数（本書は 50 件を使う） |
| `TabRestoreServiceHelper::kMaxEntries = 25` | `components/sessions/core/tab_restore_service_helper.h:70` | 今の Archive の上限 |
| `TabLifecycleUnitExternal::DiscardTab(reason, …)` | `chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h:41` | 休止 |
| `LifecycleUnitDiscardReason { EXTERNAL, URGENT, PROACTIVE, SUGGESTED, FROZEN_WITH_GROWING_MEMORY }` | `chrome/browser/resource_coordinator/lifecycle_unit_state.mojom:35-52` | 理由の値 |
| `DiscardEligibilityPolicy::CanDiscard`, `CanDiscardResult`, `GetFromGraph` | `chrome/browser/performance_manager/policies/discard_eligibility_policy.h:56-170`, `components/performance_manager/public/graph/graph_registered.h:115` | 休止してよいかの判定 |
| `CannotDiscardReason`（音声、キャプチャ、PiP、フォーム、編集、DevTools ほか） | `chrome/browser/performance_manager/policies/cannot_discard_reason.h:13-46` | 保護の理由 |
| `PerformanceManager::GetPrimaryPageNodeForWebContents`, `GetGraph` | `components/performance_manager/public/performance_manager.h:47, 54` | ページノードの取得 |
| `UserPerformanceTuningManager::PreDiscardResourceUsage` | `chrome/browser/resource_coordinator/tab_lifecycle_unit.cc:460-` | 休止時のメモリ推定 |
| `WebContents::WasDiscarded`, `IsCurrentlyAudible`, `IsBeingCaptured`, `HasPictureInPictureVideo`, `GetLastActiveTimeTicks`, `GetLastActiveTime` | `content/public/browser/web_contents.h:881, 961, 941, 973, 1021, 1027` | 状態の判定 |
| `NavigationController::NeedsReload`, `LoadIfNecessary` | `content/public/browser/navigation_controller.h:729, 604` | 未読み込みの判定と読み込み |
| `WebContentsObserver::DidFinishNavigation`, `OnVisibilityChanged`, `OnAudioStateChanged` | `content/public/browser/web_contents_observer.h:391, 674, 799` | 観測 |
| `download::DownloadItem::Observer::OnDownloadUpdated` | `components/download/public/common/download_item.h:135` | ダウンロード完了 |
| `HistoryServiceObserver::OnHistoryDeletions` | `components/history/core/browser/history_service_observer.h:72` | 履歴の削除への追従 |
| `sql::Database(options, tag)`, `Open`, `Execute`, `set_error_callback`, `DatabaseOptions::set_wal_mode` | `sql/database.h:470, 557, 720, 502, 169` | SQLite |
| `sql::Database::Tag` の検査 | `sql/database.h:442-456`, 生成 `out/Default/gen/sql/sql_name_variants.h:86`, `sql/BUILD.gn:8-14` | タグは `histograms.xml` の許可リスト |
| `sql::MetaTable::SetVersionNumber` | `sql/meta_table.h:103` | 版の記録 |
| `sql::IsErrorCatastrophic(int)` | `sql/error_delegate_util.h:30` | 破損の判定 |
| `base::ImportantFileWriter::WriteFileAtomically`, `ScheduleWrite` | `base/files/important_file_writer.h:80, 148` | 既存の JSON 保存 |
| `base::SequenceBound` | `base/threading/sequence_bound.h` | 存在 |
| `BASE_FEATURE(kName, base::FEATURE_DISABLED_BY_DEFAULT)` | `chrome/browser/ui/ui_features.cc:27` | 157 の 2 引数の形 |
| `ProfileObserver::OnProfileWillBeDestroyed`, `ProfileKeyedServiceFactory`, `ProfileSelections::BuildForRegularProfile` | `chrome/browser/profiles/profile_observer.h:31`, `profile_keyed_service_factory.h:56`, `profile_selections.h:94` | 寿命の管理 |
| `SessionRestore::IsRestoring(const Profile*)` | `chrome/browser/sessions/session_restore.h:122` | 復元の完了待ち |
| `base::Time::ToDeltaSinceWindowsEpoch` | `base/time/time.h` | 時刻の保存 |
| `blink::mojom::TextFragmentReceiver`, `LinkToTextMenuObserver` | `third_party/blink/public/mojom/link_to_text/link_to_text.mojom:42`, `chrome/browser/renderer_context_menu/link_to_text_menu_observer.h` | テキストフラグメント |
| `url_formatter::FormatUrlForSecurityDisplay` | `components/url_formatter/elide_url.h:83` | 安全な URL 表示 |
| `ui::ScopedClipboardWriter::WriteText/WriteHTML/WriteHyperlink` | `ui/base/clipboard/scoped_clipboard_writer.h:52, 57, 76` | 共有のコピー |
| `components/saved_tab_groups` | `components/saved_tab_groups/public/` | 不採用の代替案の存在確認 |
| `components/subresource_filter/tools/{ruleset_converter, indexing_tool}` | 同名ディレクトリ | 広告ブロック調査の材料 |
| Chromium の ⌘⇧ / ⌘⌥ の割り当て | `chrome/browser/ui/cocoa/accelerators_cocoa.mm` | §14.1 |
| Ramosus の macOS の割り当て | `chrome/browser/global_keyboard_shortcuts_mac.mm:118-136` | §14.1 |
| 縦タブ列の行の並び | `linux/patches/0007-ramosus-sidebar-rows.patch`（`unpinned_tab_container_view_layout.cc`） | タブでない行の差し込み |
| ページ・タブの右クリックのフック | `linux/patches/0018-ramosus-context-menus.patch` | `RestylePageMenu`, `ShowTabMenu` |
| Lucide の生成済みアイコン | `linux/ramosus/ramosus_lucide_icons.inc` | `layers`, `clock`, `history`, `rotate-ccw`, `route`, `inbox`, `archive`, `columns-2`, `share-2`, `lightbulb` あり。`quote`, `rows-2` なし（生成が要る） |

---

## 付録C UI の文言（英語、日本語の意味）

| 英語（UI） | 日本語の意味 | 使う場所 |
| --- | --- | --- |
| Activity / New Activity / New Activity with Tab(s) | アクティビティ／新規／タブから作る | §6 |
| Pause / Resume / Mark as Done | 一時停止／再開／完了にする | §6 |
| Keep in Activity / Remove from Activity | アクティビティに残す／外す | §6 |
| Saved · 9 / +N more | 保存済み 9 件／ほか N 件 | §6.3 |
| All Activities… | すべてのアクティビティ | §6.3 |
| Paused ‘X’ · Undo | X を一時停止しました · 元に戻す | §6.4 |
| 1 tab is still open | 1 枚はまだ開いています | §6.4 |
| Save for Later / Save Link for Later / Later | あとで / リンクをあとで / あとで | §5.3 |
| Saved 3 tabs for later · Undo | 3 枚をあとでに入れました · 元に戻す | §5.3 |
| Older than 30 days (14) / Archive All | 30 日より前（14 件）／すべてアーカイブ | §5.3 |
| Restore to ‘X’ | X に戻す | §5.4 |
| Resting | 休止中 | §3.4 |
| This page has unsaved input, so it stays open | 未保存の入力があるので開いたままにします | §3.4 |
| S is open in another window / Move Here | S は別のウィンドウで開いています／ここへ移す | §3.6 |
| Opens here / The page you were on | ここに開く／見ていたページ | §7.2（既存の文言） |
| Docked · Undo / Dock Left / Dock Right / Dock Bottom / Float | 貼りました · 元に戻す／左・右・下に貼る／浮かせる | §7.2–§7.4 |
| Focus on This Activity | このアクティビティに集中 | §7.7 |
| Rewind… / Open as New Activity / Restore Here / Restore Selected Pages / Keep This Point | 巻き戻し／新しいアクティビティとして開く／ここに戻す／選んだページを戻す／この時点を残す | §8 |
| History not kept | 履歴は残っていません | §8.4 |
| Explore Another Path / Main / Keep in Main / Close Path / Compare Paths… / Already in Main | 別の道を探す／メイン／メインに残す／道を閉じる／道を比べる／メインにあります | §9.1 |
| Keep as Evidence / Evidence / Conditions / Different conditions | 根拠として残す／根拠／条件／条件が違います | §9.2 |
| From here | ここからよく行く場所 | §9.3 |
| Share Scene… / Copy as Markdown / Save File… / Save as HTML… / This link has parameters — check before sharing | シーンを共有／Markdown でコピー／ファイルに保存／HTML で保存／パラメータがあります。共有前に確認してください | §10.2 |
| Open Scene File… / Open Scene from Clipboard | シーンファイルを開く／クリップボードから開く | §10.2 |
| Save as Recipe… / From Recipe | レシピとして保存／レシピから | §10.3 |
| ‘X’ was deleted on another device · Restore | X は別の端末で削除されました · 戻す | §10.1 |
| Compare side by side / This is in ‘X’ · Resume / Make an Activity from these 5 tabs? / 6 idle tabs · Save for Later? | 横に並べて比べる／これは X にあります · 再開／この 5 枚でアクティビティを作る？／使っていない 6 枚をあとでに？ | §11.3 |
| Learn from how I use Ramosus (on this Mac only) / Don't learn from these sites / Forget Learned Routes and Suggestions | Ramosus の使い方から学ぶ（この Mac の中だけ）／学ばないサイト／学んだ経路と提案を消す | §14.4 |
| Resting · 8 tabs · about 1.2 GB returned | 休止中 8 枚 · 約 1.2 GB を解放 | §12.4 |
| Ramosus couldn't read your Activities. A copy was kept. | アクティビティを読めませんでした。コピーを残しました | §4.5 |

アイコン（Lucide、ストローク 1.75）: Activity `layers`、Later `clock`、Rewind `history`、Path `route`、Archive `archive`、提案 `lightbulb`、横並び `columns-2`、共有 `share-2`。**生成が要るもの**: Evidence `quote`、縦積み `rows-2`（`tools/gen_lucide.py` と lucide-static 1.75.0 で `ramosus_lucide_icons.inc` を再生成し、契約テストで存在を確かめる）。
