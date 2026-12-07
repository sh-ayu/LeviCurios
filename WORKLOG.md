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
- [x] 本家 Curios API 忠実 UI へ刷新＋実 `UIControl` ツリー追従（一覧閉じ時はインベントリ左隣、一覧開き時はインベントリ右隣＋ポップアップ向き自動連動）
- [x] `client` ビルド成功（警告0・エラー0、SHA-256: `ED76583538F3AFA3DD095EA1C154A96D9DBF0D086CAF2C5CBCC6B663293C7A3B`）
- [x] `server` (BDS) ビルド成功（警告0・エラー0、SHA-256: `0CBA538BF0F5F4D226641BED73300CA3917241D6C9F3DCAD72F79D0A051AE8F5`、エクスポート確認）
- [x] `マイ1.26.60.05インスタンス\mods\LeviCurios` へ配置し SHA-256 一致を確認
- [x] `マイ1.26.60.05インスタンス` 起動ログ（`logs/latest.log`）にて `LeviCurios v1.0.0 loaded (abi=1, target=client)` / `LeviCurios enabled successfully.`（エラー・警告なし）を確認
- [x] 実機での本家 Curios 風 UI（プレイヤー枠左上ボタン・一覧開閉に連動した左右配置・18×18 スロット・部位シルエット）をユーザー確認済み
- [x] 公開リリース完了: `https://github.com/sh-ayu/LeviCurios` / タグ `v1.0.0`（`lip.toml` format=4 + `tooth.json` format=3 + `assets/icon.png` 512×512 + `README.md`/`README.ja.md`）
  - `LeviCurios-client-windows-x64.zip`: ZIP SHA-256 `BB15F6CE492CDF8A5028DDD46B979D6E3212A5E997C5A5862DCC5558B4377629`（ダウンロード＆内容照合一致）
  - `LeviCurios-server-windows-x64.zip`: ZIP SHA-256 `227FCE60A6CE3F6D89C1067D0D043B3DA3C79A65570BC58C43D86A5EF01F8362`（ダウンロード＆内容照合一致）
  - `assets/icon.png` raw URL HTTP 200 確認済み（LeviMC カタログ掲載は公式 Discover に委任）

## 未確認（残確認項目）
- [ ] 実機での装備着脱・方式A スロットクリック選択ポップアップ（`Artifacts` 移行後に実アイテムで確認）
- [ ] 専用サーバー（BDS）実機環境での起動・バニラクライアント／コンパニオンクライアント混在接続確認
- [ ] 後続ステップ: 別スレッドで `Artifacts` を `LeviCurios` 依存へ移行（移行時にプレビュー用 `slotOverrides` を `{}` へ戻す）
