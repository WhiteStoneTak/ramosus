# Identity・Context・Mode — Profile と Space の設計 v0.1（2026-12-12）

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
| **P2** 1 つのウィンドウの体験 | Spaces バーに全 Identity の Space を並べる（Identity ごとに小さな印）。別 Identity の Space を選ぶと、そのプロフィールのウィンドウを今のウィンドウと同じ位置と大きさで前に出し、今のウィンドウは隠す（ウィンドウの引き継ぎ） | 試作で確かめること: 隠し方（`orderOut` ／ 最小化 ／ 閉じてセッション保存）、Dock とアプリスイッチャーでの見え方、フルスクリーンとステージマネージャ |
| P2 | Space の一覧と検索 | Arc の問題②（Space が増えると探せない）。⌘K のコマンドバーと、名前付きの縦の一覧 |
| P3 リンクの振り分け | 外部から開いたリンクを、ルール（ドメイン、送り元のアプリ）で Identity と Space へ送る（Air Traffic Control） | 既存の「他のアプリからのリンク」（Little）を拡張する |
| P3 共有の選択 | Favorites をプロフィール間で共有するかを選べるようにする | Chromium は Cookie を共有できない。共有するのは Ramosus 側のデータ（Favorites、Spaces の設定）だけ |
| P4 タブ単位の Identity | 1 つの Space の中で、管理者・一般・未ログインのタブを並べる | Studio の Responsive Canvas と同じ、独立したセッション（`OTRProfileID::CreateUnique`）。開発者向け |
| P4 作業状態の復元 | Space に「どこまでやったか」「次にやること」「使っていたローカルサーバ」を持たせる | 既存の Activity、Rewind、Studio の Project Space と統合する |

## 4. Mode（Studio）との関係

- Create Space シートには、Studio を作ってから「Developer Mode」のスイッチを足す（ST0 以降）。動かないスイッチは置かない。
- Mode は Space に覚えさせる。たとえば「Ramosus」の Space では、localhost 以外のタブでも Studio のツールバーを出す。

## 5. 確かめたこと・確かめていないこと

- **確認済み**（Chromium 157 のヘッダ）: `ProfileManager::LoadProfileByPath`、`CreateMultiProfileAsync`、`profiles::OpenBrowserWindowForProfile`、`ProfileAttributesStorage`、`ProfileAttributesEntry::{GetName, GetPath, IsOmitted}`。
- **確認していない**: P2 のウィンドウ引き継ぎが macOS でどう見えるか（試作が要る）。Dia の内部の仕組み（オーナーの資料では公開ガイドの記述のみ）。
