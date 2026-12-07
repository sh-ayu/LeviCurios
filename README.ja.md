# LeviCurios

[English](README.md)

![LeviCurios icon](assets/icon.png)

Minecraft Bedrock Edition **1.26.60** / **LeviLamina 26.60.x**（`client` / `server` 両対応）向けの汎用アクセサリスロット共通ライブラリ MOD（Curios / Trinkets 相当）です。

## 主な特徴

- **動的スロット登録制**: 各対応 MOD が必要なスロット種別と最低枠数（`head`, `necklace`, `back`, `body`, `belt`, `hands`, `ring`, `feet`, `charm`, `curio` および独自種別）を宣言し、全 MOD の最大枠数＋管理者 `config.json`（`slotOverrides`）で解決します。
- **完全 NBT 永続化 & ワールド単位分離**: 装備中の `ItemStack` を完全な SNBT として保存し（エンチャント・カスタム名・Lore・耐久値・独自 NBT を保持）、ワールド ID ごとに `data/worlds/<worldId>/players/<uuid>.json` へ分離保存します。一時的に外した MOD の装備も消さずに休眠保持します。
- **DLL 境界に安全な 2 層 API（`.lib` リンク不要）**:
  - [`include/levicurios/CAbi.h`](include/levicurios/CAbi.h): バージョン付き C ABI（`levi_curios_get_api`）。
  - [`include/levicurios/Api.hpp`](include/levicurios/Api.hpp): `GetProcAddress` 自動解決・RAII `ModRegistration` 付きヘッダオンリー C++20 ラッパー（サーバー側＋クライアント同期クエリ両対応）。
- **本家 Curios 風インベントリ UI（`client`）**:
  - `UIControl` ツリーからプレイヤー枠の実座標を取得し、左上に小さな Curios 開閉ボタンを表示。
  - バニラ準拠のライトグレー窓・18×18 凹みスロット・10 部位シルエット（RP 不要）・バニラツールチップ・スクロールバーを搭載し、バニラインベントリと同じ操作（クリック／ドラッグで掴み・装着・スワップ、Shift+左クリックで即着脱、右クリックで ON/OFF 切替）に対応。
  - レシピ／クリエイティブ一覧が閉じているときはインベントリ左隣、開いているときはインベントリ右隣へ自動配置されます。
- **バニラクライアント・BDS 互換**:
  - 同期パケットは `Optional = true` のため、バニラクライアント混在サーバーでも安全に動作します。
  - `/curios`（エイリアス `/acc`）コマンド、`SimpleForm` 装備 UI、手持ち右クリック装備を標準提供します。

## インストール

対象: Minecraft Bedrock **1.26.60** (Windows x64) / **LeviLamina 26.60.7+**（`26.60.10` でビルド）

- **LeviLauncher**: [LeviCurios をインストール](levilauncher://install/github.com/sh-ayu/LeviCurios?version=1.0.1)
- **lip**:
  ```powershell
  lip install github.com/sh-ayu/LeviCurios
  ```
- **手動導入**: [Releases](https://github.com/sh-ayu/LeviCurios/releases) から `LeviCurios-client-windows-x64.zip`（クライアント用）または `LeviCurios-server-windows-x64.zip`（BDS サーバー用）をダウンロードし、`LeviCurios` フォルダを `mods/` に配置します。

> ※対応 MOD が 1 つも入っておらず `slotOverrides` も空の場合、バニラインベントリを邪魔しないようボタン・パネルは非表示になります。

## コマンド

| コマンド | 権限 | 内容 |
| --- | --- | --- |
| `/curios` (`/acc`) | 全員 | 装備スロット Form UI を開く |
| `/curios equip` | 全員 | 手持ちの対応アクセサリを装備 |
| `/curios unequip <slot>` | 全員 | 指定スロットの装備を外す（例: `head`, `hands:0`, `feet`） |
| `/curios toggle <slot>` | 全員 | トグル可能な装備の ON/OFF 切替 |
| `/curios list` | 全員 | 有効スロットと装備一覧を表示 |
| `/curios clear` | 全員 | 装備中のアクセサリをすべて外してインベントリへ戻す |
| `/curios reload` | OP | `data/config.json` を再読み込み |

## クレジット・ライセンス

Java 版 [Curios API](https://github.com/TheIllusiveC4/Curios) に着想を得た、完全新規実装の非公式 Bedrock 版ライブラリです（上流コード・アセットは一切含みません）。[MIT License](LICENSE) のもとで公開しています。
