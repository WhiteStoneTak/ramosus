# Ramosus Studio — 開発者モード設計書 v0.1（2026-12-12）

> 一般ユーザーには洗練されたブラウザ、開発者には開発環境。
> 目標は「Chrome DevTools より良い DevTools」ではない。DevTools を開かなくて済む開発体験を作ること。

この文書は、オーナーの構想（2026-12-12）を、Chromium 157.0.8103.78 の実際のソースと既存の Ramosus の部品に対応させた設計案である。
まだ実装はしていない。「確認済み」と書いたものは、検証ツリー（`/Volumes/Development/ramosus-verify/root78`）のソースで確かめた。

---

## 1. 原則

1. **タブ単位のモード。** 別アプリにはしない。開発対象のタブだけが Studio になり、隣のタブは普通のブラウザのまま。
2. **目的別の入口、技術別の出口。** 最初に見せるのは Design・Debug・Test の目的別の画面。ただし、いつでも Chromium の DevTools（⌘⌥I）に降りられる。DevTools は削らない。
3. **段階的に見せる（Progressive Disclosure）。** Level 0〜3。必要になるまで複雑さを出さない。これは一般のブラウジングと共通の原則である（`SPACING.md` の「密度は目的に従う」）。
4. **ページに触る変更はすべて一時的で、取り消せる。** CSS の編集も状態の再現も上書き（override）で行う。ソースコードは書き換えない。ソースに反映するのは、人がエージェントに渡したときか、明示的に書き出したときだけ。
5. **ルールで決まることはルールで判定する。** 「なぜこうなるのか」は、DOM・計算済みスタイル・レイアウトから決まるものを決定的に判定する。AI は、それで決まらないものにだけ使う（D-16 の承認が必要）。
6. **安全側を既定にする。** 開発者モードは、リモートデバッグポートを開かない。CORS・証明書検証・サンドボックスを無効にしない。外部（エージェント）との接続は、ペアリングとプロジェクトごとの許可を経てからにする。

## 2. 開発対象の判定（どのタブを Studio にするか）

| 対象 | 動作 | 理由 |
|---|---|---|
| `localhost`, `*.localhost`, `127.0.0.1`, `[::1]` | 自動で有効 | ループバックは自分の開発環境とみなしてよい |
| `*.test` | 設定で自動にできる（既定はオフ） | 開発用の予約 TLD だが、使い方は人による |
| `192.168.*`, `10.*`, `172.16–31.*`, `*.local` | 有効化を提案（チップで一度だけ） | ルーターや NAS の場合がある |
| 登録した URL のパターン（Vercel Preview など） | 自動で有効 | ユーザーが明示したもの |
| その他のサイト | ⌘⇧D（仮）または ⋯ メニューで手動 | 調査用 |

- 判定は純粋関数 `studio::IsDevTarget(url, rules)` にまとめ、単体テストを書く。
- 自動提案は「AU-xx 提案チップ」と同じ部品を使い、同じ 3 分の通知枠に従う。
- プライベート IP は自動で切り替えない（オーナー案のとおり）。

## 3. 画面の段階（Progressive Disclosure）

| Level | 見えるもの | 出し方 |
|---|---|---|
| 0 Preview | ページだけ | 既定 |
| 1 Developer Toolbar | ページカードの上端に 1 行：エラー数・警告数、ビューポート幅、Design / Debug / Test、Send to Agent | 開発対象のタブで自動 |
| 2 Contextual | 選んだ要素や問題に関係する情報だけを、その要素の近くにポップオーバーで出す（空間的な一貫性） | 要素を選ぶ、エラーを押す |
| 3 Studio | 右のパネル（Properties / Why / Timeline / States）と複数ビュー | ツールバーの展開、⌘⌥S（仮） |

- Level 1 の高さは 32pt。サイドバーの密度に合わせる。
- ツールバーとパネルは、Ramosus の glass と film の上に描く。Chromium の DevTools の見た目は持ち込まない。

## 4. 仕組み（確認済みの土台）

```
Ramosus Studio UI（Views: Toolbar / Inspector / Why / Timeline / Canvas）
        │
Studio Bridge（タブごとの StudioSession：権限・状態・イベントの統合・Undo）
        │  content::DevToolsAgentHost::GetOrCreateFor(WebContents)
        │  + AttachClient(StudioClient) / DispatchProtocolMessage   ← 確認済み
Chrome DevTools Protocol（プロセス内。ポートは開かない）
        │  DOM / CSS / Overlay / Runtime / Network / Fetch / Emulation /
        │  Page / Input / Accessibility / Animation / DOMSnapshot / Log   ← 確認済み
Chromium（Blink / V8 / ブラウザプロセス）
```

- **StudioClient**（`DevToolsAgentHostClient` を実装する）:
  - `MayAttachToURL`: 開発対象の URL に限る（第 2 節）。
  - `IsTrusted() = false`、`MayReadLocalFiles() = false`、`MayWriteLocalFiles() = false`、`AllowUnsafeOperations() = false`。いずれも確認済みの仮想関数。
- **ユーザーが DevTools を同時に開いた場合**: Chromium は 1 つのホストに複数のクライアントを付けられる。ただし、ドメインの有効化や Overlay は競合しうる。Studio は Overlay を CDP の `Overlay` 経由ではなく Ramosus の Views で描き、ページ側の状態をできるだけ変えない。
- **計測の負荷**: Network・Log・Runtime は、Level 1 以上のタブでだけ有効にする。タイムラインの記録は、録画ボタンを押している間だけ。
- **157 での注意**:
  - `Network.emulateNetworkConditions` は非推奨。`emulateNetworkConditionsByRule` を使う。
  - `Emulation.setLocaleOverride` は experimental。

## 5. 機能（オーナー案から、深掘りする 3 つ ＋ 土台）

### 5.1 Visual Inspector（Design）— 動いているアプリを Figma のように触る

- **選択と表示**: ページ上で要素を選ぶと、その box model（margin・border・padding・content）と Flex・Grid の線を Views のオーバーレイで描く（データは `DOM.getBoxModel`、`CSS.getComputedStyleForNode`）。
- **測る**: ⌥ を押している間、選択中の要素とポインタ下の要素の距離を表示する。
- **直す**:
  - margin・padding・gap はハンドルのドラッグで、radius・色・影・フォントはプロパティ欄で変える。
  - 変更は `CSS.setStyleTexts`（inspector stylesheet）による上書きで、Ramosus 側に Undo・Redo の履歴を持つ。
  - スナップは `SPACING.md` の尺度（4 / 8 / 12 / 16 / 24 / 32）と、ページ自身の CSS 変数（デザイントークン）に合わせる。
- **比べる**: 変更前と変更後を、ページ上で切り替えるか横に並べて比べる。
- **ソースへの対応**:
  - CSS ルールは `CSS.getMatchedStylesForNode` の `styleSheetId` → `sourceURL` / `sourceMapURL` で元のファイルを示す。
  - DOM 要素のコンポーネント位置は、ビルドプラグインの属性（例: `data-ramosus-src="src/Activity.tsx:24:5"`）があれば使う。
  - 将来、任意の Vite / Next 用プラグインを配る。
  - **未確認**: React 19 の内部から位置を取る方法は不安定なので当てにしない。
- 変更は「Send to Agent」（5.3）で渡すか、CSS の差分として書き出す。ソースを直接書き換えることはしない。

### 5.2 Why Inspector（Debug）— 「何が」ではなく「なぜ」

まず、ルールで判定できる診断から始める。

| 質問 | 使うデータ | 判定の例 |
|---|---|---|
| なぜ横にはみ出す？ | 子の `scrollWidth` と親の幅、`min-width`、flex の `min-width: auto` | 「flex 子の既定 `min-width: auto` が縮小を止めている → `min-width: 0` を試す」 |
| なぜ z-index が効かない？ | スタッキングコンテキストを作る祖先（transform・opacity・filter・position+z-index など） | 「祖先 .card が transform で新しい文脈を作っている」 |
| なぜ中央に来ない？ | 親の display と align・justify、子の margin、幅の決まり方 | 「親が block、子に幅指定なし」 |
| なぜクリックできない？ | `elementFromPoint` で上に重なる要素、`pointer-events`、`disabled`、`inert` | 「透明な .overlay が上を覆っている」 |
| なぜこの CSS が効かない？ | マッチしたルールの上書き関係、詳細度、`!important`、効かない組み合わせ（例: inline 要素への width） | 「`.btn` の padding は `.btn.primary` に上書き（詳細度 0,2,0）」 |

- 各診断は「観察 → 寄与した規則とソース位置 → 試すこと」の 3 行で出す。
- 断定できないときは「候補」と書く（オーナー案のとおり、因果は断定しない）。
- 判定ロジックは純粋関数にして、合成した DOM 断片で単体テストする。

### 5.3 Agent Collaboration — 見つける → 伝える → 確かめる

- **Send to Agent**: 問題の箇所を選んで一言書くと、次の **Handoff Bundle** を作る。
  - 選んだ要素（セレクタ、outerHTML の要約）、計算済みスタイル、親の構造
  - スクリーンショット（その要素の周り、ウィンドウ単位）
  - Console のエラー、関係する Network（同じ時間帯・同じ要素の操作）
  - ソースの候補（5.1）、ビューポート・カラースキーム・ロケール
  - 5.1 で行った上書きの差分（「これをコードに反映して」）
- **渡し方**（段階的に）:
  1. **クリップボード**: Markdown と画像ファイルのパス。どのエージェントでも使え、権限が要らない。
  2. **プロジェクトフォルダ**: ユーザーが Project Space（5.6）に紐づけて許可したフォルダの `.ramosus/handoff/<日時>.md` に書く。Claude Code にはそのパスを伝える。
  3. **ローカル MCP ブリッジ**（後の段階）: エージェントが起動する `ramosus-mcp`（stdio）が、Ramosus のプロフィール内の Unix ソケット（0600）に接続する。初回はブラウザ側で「この接続を許可しますか」というペアリングを要する。
     - 使えるのは開発対象のタブだけ。既定では読み取り専用（スクリーンショット・DOM・Console・Network の要約）。
     - クリックや入力などの操作は、その都度許可する。
     - リモートデバッグポートは使わない。
- **Visual Diff**: Send to Agent した時点の画面と DOM のレイアウトを保存しておく。HMR やリロードのあと、ピクセルの差に加えて要素ごとの位置・余白・フォント・色の差を出す。アニメーションと時刻の揺れは、比較条件（`Animation` を止める、時刻を固定する）を揃えてから比べる。
- **Session Memory**: 調べた問題を **Activity** として残す。既存の Activities・Evidence・Checkpoint をそのまま使う。再現手順、ログ、スクリーンショット、差分が Activity にまとまり、Pause・Resume・Share（10.2 の Scene の仕組み）で引き継げる。

### 5.4 State Simulator（Test）

- `Fetch.enable` のパターンと `Fetch.fulfillRequest` で、選んだリクエストに 401・429・500・遅延・オフラインを返す（確認済みのコマンド）。
- 「極端に長い文字」「大量データ」は、JSON レスポンスの加工（文字列を伸ばす、配列を増やす）として作る。
- シナリオは保存でき、ツールバーに「再現中」を常に表示する（直し忘れ防止）。

### 5.5 Unified Timeline（Debug）

- 録画中だけ、ユーザー操作（Ramosus 側で入力を観測）、Network、Console、例外、DOM の大きな変化（`DOM` の子ノード変化を要約）を 1 本の時間軸に並べる。
- 時間的に近いものを線で結ぶ。ただし「関連の候補」と表示する。

### 5.6 Project Spaces と Responsive Canvas

- **Project Space**: Space の種類の 1 つ。
  - ローカルサービス（`:5173`、`:3000` など）の生死を見張る。ループバックへの HEAD だけで、外部には出ない。
  - 関連リソース（リポジトリ、本番、ダッシュボード、ドキュメント）を並べる。
  - 許可したフォルダがあれば Git のブランチ名も出す（読み取りのみ）。
- **Responsive Canvas**: 同じ URL を複数のペインで表示する。
  - 各ペインは独立したセッション（`Profile::OTRProfileID::CreateUnique`、確認済み）を持てるので、左は管理者、右は一般ユーザーにできる。
  - カラースキームは `Emulation.setEmulatedMedia`、言語は `setLocaleOverride`、タイムゾーンは `setTimezoneOverride`、ネットワークは `emulateNetworkConditionsByRule` で変える。
  - スクロールの同期は任意。
  - 注意（オーナー案のとおり）: Chromium の上でのエミュレーションで、Safari や Firefox の確認の代わりにはならない。

### 5.7 後の候補

- **WebMCP Inspector**: Chromium 157 には experimental な `WebMCP` ドメインがある（確認済み）。ページがエージェントに公開するツールの一覧・呼び出し・応答を見られ、AI 時代の開発者向けの独自機能になりうる。
- その他: Component Inspector、Design Token Inspector、Animation Studio、Accessibility Lens、Layout Consistency、Bug Recorder、Clean Session（オーナー案の表のとおり。優先度は検証してから決める）。

## 6. 既存の Ramosus から使うもの

| Studio | 既存の部品 |
|---|---|
| Session Memory | Activities、Evidence（テキストフラグメント）、Checkpoint・Rewind、Share a Scene |
| Project Spaces | Spaces（ウィンドウごとの Space、D-17）、Spaces バーの並べ替え |
| 比較・並べて表示 | Peek、Split（横並び）、Scenes |
| 提案と通知 | 自動規則の提案チップ、3 分の通知枠、トースト＋Undo |
| 見た目 | film・glass、`SPACING.md` |
| 安全な外部連携の型 | Workspace Sync の暗号化、`SanitizeForShare`（Handoff Bundle からも秘密の値を除く） |

## 7. 安全とプライバシー

- **Handoff Bundle**: `SanitizeForShare` と同じ規則で、URL のクエリにある秘密（token・code など）、Cookie、Authorization ヘッダを除く。パスワード欄の値はスクリーンショットでも塗りつぶす。
- **一般サイト**: Studio は手動で有効にしたときだけ。自動では何も記録しない。
- **ブリッジ**: ループバックですらない Unix ソケットとペアリングに限り、タブとプロジェクトの範囲を超えない。監査ログを Settings に表示する。
- **一時的な変更**: 上書き・状態の再現・エミュレーションは、タブを閉じるか Studio を切ると消える。

## 8. 進め方（段階と完了条件）

既存の決まりどおり、すべて既定オフのフラグ `RamosusStudio` の後ろに置き、各段階を単体・契約・実アプリで確かめる。

| 段階 | 内容 | 完了条件 |
|---|---|---|
| **ST0** 土台 | 開発対象の判定、StudioSession と StudioClient（プロセス内 CDP）、Level 1 ツールバー（エラー数・幅・モード切り替え） | localhost で自動表示、一般サイトで出ない。DevTools と同時に開いて壊れない。単体テスト（判定）と契約テスト（ポートを開かない、権限が false） |
| **ST1** Visual Inspector | 選択、box model と Flex・Grid の表示、⌥ で測る、余白・radius・色の上書き編集、Undo、比較 | 合成ページで余白をドラッグして変え、Undo で戻る。ソースは変わらない |
| **ST2** Why Inspector | 5.2 の 5 つの診断（ルールベース） | 合成ページの各症状に対して正しい診断と「試すこと」が出る（単体テストと実アプリ） |
| **ST3** Agent | Handoff Bundle（クリップボード → プロジェクトフォルダ）、Visual Diff、Session Memory（Activity） | 選んで一言書くと Bundle ができ、秘密が除かれている。修正後に差分が出る |
| ST4 | State Simulator、Unified Timeline | 500 と 401 と遅延を再現し、タイムラインに並ぶ |
| ST5 | Responsive Canvas、Project Spaces | 2 ペインで別ログイン。ポートの生死の表示 |
| ST6 | ローカル MCP ブリッジ、WebMCP Inspector | ペアリング・範囲・監査の契約テスト |

**最初に作るもの（推奨）**: ST0 → ST1 → ST2 → ST3 の順。オーナーが深掘りしたい 3 つ（Visual Inspector・Why Inspector・Agent Collaboration）が、「見つける → 理解する → 直してもらう → 確かめる」という 1 つの流れとしてつながる。

## 9. 決めてほしいこと

1. **名前**: Ramosus Studio のままでよいか。
2. **最初の対象フレームワーク**: ソースへの対応（5.1）で、まず Vite + React を想定してよいか。
3. **エージェントへの渡し方**: 最初の段階はクリップボードとプロジェクトフォルダにとどめ、MCP ブリッジは ST6 に回す、という順でよいか。
4. **AI を使う診断**（5.2 の残り）: D-16 と同じく、オーナーの承認があるまで入れない、でよいか。

## 10. 未確認のこと

- React 19 でコンポーネントからソース位置を得る確実な方法。
- ユーザーの DevTools と StudioClient が同じタブに付いたときの、ドメインの有効化の競合の詳細。実装時に確かめる。
- 構想にあった「2026-12-11 付の Google の記事（DevTools からコーディングエージェントへの引き継ぎ）」は、ここでは確認していない。
