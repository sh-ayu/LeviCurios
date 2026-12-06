# LeviCurios (LeviLamina 26.60 Client + Server) 作業メモ

## 基本方針
- 役割: Curios / Trinkets 相当の汎用アクセサリスロット共通ライブラリ MOD
- 対象ライン: Minecraft Bedrock 1.26.60 / LeviLamina 26.60.10
- 構成: `client` / `server` (BDS) 両対応ビルド
- 配置先インスタンス: `%LOCALAPPDATA%\LeviLauncher\Instances\マイ1.26.60.05インスタンス\mods\LeviCurios`
- ABI / SDK 方式: C ABI v1 (`levi_curios_get_api`) + ヘッダオンリー C++20 ラッパー (`include/levicurios/Api.hpp`、`.lib` リンク不要)
- 保存方式: ワールド単位分離 (`data/worlds/<worldId>/players/<uuid>.json`) + `ItemStack` SNBT 完全保持 + 未登録MODアイテム休眠保護
- デフォルトクライアント装備Formホットキー: `K` (`VK_K` = `0x4B`, `config.json` で変更可能)

## 実装・検証済み
- [x] LeviMC カタログ重複なし確認（全165件）および SDK API 一次確認
- [x] 公開ヘッダ (`include/levicurios/CAbi.h`, `include/levicurios/Api.hpp`)・Core・Server Manager・Net・Commands・Client Overlay 実装
- [x] ホスト単体テスト (`levicurios_tests`: `Api.hpp` コンパイル＆ヌル安全性・スロット動的解決・NBT/休眠保護・ワールド分離・設定後方互換すべてパス、警告0)
- [x] `client` ビルド成功（警告0・エラー0、SHA-256: `9C342F7E3322DBA3E67F30F87A229497AA91B9D10B71CECF3BFB8097F63A65C7`、`levi_curios_get_api` / `ll_memory_operator_overrided` / `ll_mod_load` エクスポート確認）
- [x] `server` (BDS) ビルド成功（警告0・エラー0、SHA-256: `089D98DF7D4A930C895A92E8A858B0AC23C5838CF33C38F14D7C2645B842566D`、エクスポート確認）
- [x] `マイ1.26.60.05インスタンス\mods\LeviCurios` へ配置し SHA-256 一致を確認

## 未確認（残確認項目）
- [ ] `マイ1.26.60.05インスタンス` 起動ログでの `LeviCurios v1.0.0 loaded` / `LeviCurios enabled successfully.` 確認
- [ ] 実機での `/curios` コマンド・装備 Form・Curios サイドパネル（スクロール/折りたたみ/ツールチップ）・HUD ミニバー確認
- [ ] 専用サーバー（BDS）実機環境での起動・バニラクライアント／コンパニオンクライアント混在接続確認
- [ ] 後続ステップ: `Artifacts` を `LeviCurios` 依存へ移行（移行完了までは `Artifacts` 側も `K` キーを使用するため、同時導入時は `K` キーが両方反応する点に注意）
