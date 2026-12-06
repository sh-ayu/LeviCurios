# LeviCurios

Minecraft Bedrock Edition 1.26.60 / LeviLamina 26.60.10 向けの汎用アクセサリスロット共通ライブラリ MOD（Curios / Trinkets 相当、`client` / `server` 両対応）です。

## 主な機能

- **動的スロット登録制**: 各対応 MOD が必要なスロット種別・枠数を宣言し、最大値＋管理者 `config.json`（`slotOverrides`）で解決します。
- **完全 NBT 永続化 & ワールド分離**: `ItemStack` を SNBT 形式で丸ごと保存（エンチャント・カスタム名・Lore・独自NBTを維持）。ワールド ID 単位（`data/worlds/<worldId>/players/<uuid>.json`）で保存を分離し、MOD を一時的に外した場合も未登録アイテムを消さずに保護します。
- **安定した 2 層 API**:
  - `include/levicurios/CAbi.h`: DLL 境界を跨いでも ABI 破損しないバージョン付き C ABI（`levi_curios_get_api`）。
  - `include/levicurios/Api.hpp`: `.lib` リンク不要（`GetProcAddress` 自動解決）なヘッダオンリー C++20 ラッパー。
- **統一 UI & バニラ互換**:
  - クライアント MOD 導入時: インベントリ横の Curios 風サイドパネル（多 MOD スクロール対応・折りたたみ・ツールチップ・ワンクリック着脱）と HUD ミニバー。
  - バニラクライアント / BDS: `/curios`（エイリアス `/acc`）コマンドと `SimpleForm` UI、右クリック装備。
  - 同期パケットは `Optional = true` のため、バニラクライアント混在サーバーでも安全に動作します。

## ビルド

```powershell
# 単体テスト
xmake f -m release --target_type=client -y
xmake build levicurios_tests
xmake run levicurios_tests

# クライアント向け DLL + ZIP
xmake f -m release --target_type=client -y
xmake build LeviCurios

# サーバー (BDS) 向け DLL + ZIP
xmake f -m release --target_type=server -y
xmake build LeviCurios
```

## 利用側 MOD からの使い方

1. 利用側 MOD の `manifest.json` に依存を追加します：
   ```json
   "dependencies": [
     { "name": "LeviCurios", "version": ">=1.0.0" }
   ]
   ```
2. `include/levicurios/CAbi.h` と `include/levicurios/Api.hpp` を参照し、`enable()` でスロットとアイテムを登録、`disable()` で RAII ガードを破棄します。

## ライセンス

MIT License
