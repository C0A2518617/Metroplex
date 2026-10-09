# Modern Eaves / Yamate の住宅としての再修正

2026-10-09。対象は ID3 Modern Eaves Court Villa と ID4 Yamate Tile Gate Estate。
ユーザーから「日本らしさが薄い」「Two Tone Townhouse が目標」と修正を依頼された。
基準 HEAD: `70c03c784f97eefc34416cd3fecac0bc675dca94`。開始時の作業ツリーには両物件を含む未コミットの制作があった。

今回の参照は、その制作メッシュ・レビュー画像と ID44 のレビュー画像。
元の写真は今回の会話に添付されていないため、写真そのものを再確認したとは扱わない。
先行する [revision 2 の記録](photo_houses_modern_eaves_and_tile_gate.md)は履歴として残す。

![修正後の2棟](visual-reviews/estate-refinement-2026-10-09/after.jpg)

## 見た目の原因と直した関係

「日本らしい小物」を増やす前に、住宅の屋根・建具・床・外構のつながりを直した。
Two Tone Townhouse と同じ狭小住宅にする意図ではなく、実寸の部材と暮らしの動線が読めることを基準とした。

| 症状 | メッシュで確認した原因 | 修正 |
| --- | --- | --- |
| Yamate が段積みの箱に見える | 屋根が水平板の積み重ね | 実勾配の屋根面、丸瓦、瓦の継ぎ目、棟、破風、木の軒裏、雨樋へ置換 |
| 窓に奥行きがない | 開口全体を覆う一枚の「窓枠」 | 四辺枠・細い召合せ・奥まったガラス・室内の裏当てに分離 |
| Modern の中央が青い展示板に見える | 不透明ガラスと大きな発光板 | 既存の透過ガラス描画を使い、木の細い建具と実際の階段を見せる |
| Yamate の高台が浮いて見える | 薄い庭床、接地していない側壁 | 道路高さまで支持を補完。階段と車庫の内部は埋めない |
| 門が飾りの箱に見える | ベタ板の門扉・ネット | 細い格子の門扉と透ける練習ネットへ置換 |
| 玄関と道路が分断される | 独立した段差、屋内床までつながらない入口 | Yamate は連続する12段・踊場・玄関段、Modern は玄関土間段と歩行アプローチを構成 |
| 豪邸の記号が強く、住宅の尺度が薄い | 壁一面の光、粗い建具、設備の取り付き不足 | 控えめな照明、木の目隠し、窓の割付、樋の接続、ファン向きを調整 |

Yamate の擁壁はクリーム色の水平タイルと灰色の基部、Modern の門袖は濃灰のテクスチャへ整理した。
色だけを和風の根拠にせず、勾配・軒・門・高台と家の位置関係を優先している。

## 画像の条件

![同じ条件で再描画した旧版と修正版](visual-reviews/estate-refinement-2026-10-09/before-after.jpg)

この比較は旧 revision 2 と revision 3 の実メッシュを、同じ CPU レンダラー・カメラ・光・露出・32 samples・seed 44 で描いたもの。
変更した形状と素材が比較対象。修正版にはゲーム配置時の3点の生活小物も含まれる。
先行レビューの画像はテクスチャ実体が一部欠けていたため、その画像をそのまま before に使っていない。

新しい補助レンダラーは本番 manifest の GPU slice 順で使用テクスチャを読み、欠損・LFS pointer は失敗にする。
`texture-evidence.json` に対応を保存する。透過ガラス・影・照明は DX12 と完全同一ではないので、CPU 画像と実機を別々に確認した。

- CPU: 正面、斜め、背面、左右、屋根、視点高1.65mの透視投影、夜、Compact、Far。
- DX12: `web-ui-release` の実スクリーンショット。正面、斜め、背面、左右、屋根、低角度、夜。
- [Modern CPU 全方向](visual-reviews/estate-refinement-2026-10-09/house-3-cpu.jpg) / [Yamate CPU 全方向](visual-reviews/estate-refinement-2026-10-09/house-4-cpu.jpg)
- [Modern DX12 全方向](visual-reviews/estate-refinement-2026-10-09/house-3-dx12.jpg) / [Yamate DX12 全方向](visual-reviews/estate-refinement-2026-10-09/house-4-dx12.jpg)

ネイティブ画像の原寸 PNG、実行バイナリ hash、各画像 hash は出力先の `dx12/manifest.json` に残す。
CPU の画像は素材・形状を見るためのスタジオ照明。ゲームの夜景を CPU 画像の見え方だけで保証しない。

## 公開・旧保存・予算

UUID とカタログ84枠は維持し、両棟を **revision 3** として公開。
新規建設は修正版を使う。既に保存された revision 1 / 2 の建物は旧形状を使い続ける。
revision 2 のソースと `.massetproj` を保存し、カタログで解決した旧版と保存スナップショットの deterministic hash を照合している。
旧写真住宅も完成敷地として扱い、旧版を新規直接建設メニューへ混ぜない。

| 物件 | Near 頂点 | Compact | Detail | Far | 敷地・縮尺 |
| --- | ---: | ---: | ---: | ---: | --- |
| Modern | 10,870 | 6,078 | 4,792 | 6,638 | 15.0 × 13.0m、scale 1 |
| Yamate | 26,236 | 5,688 | 20,548 | 8,596 | 14.6 × 13.0m、scale 1 |

Near = Compact + Detail。表の Near/Compact/Detail は住宅本体で、別配置の生活小物は含まない。
Far < 9,000、Near < 50,000 を検査。瓦・網の反復も展開後の頂点を数えている。
大量配置の GPU frame time / VRAM の比較測定は今回の検証範囲に含まない。

## 編集元と再現

- 正本: `engine/assets/photo_house_3.cpp`、`photo_house_4.cpp`、共有する `estate_craft.h`。
- 履歴: `photo_house_3_revision2.cpp`、`photo_house_4_revision2.cpp`、`assets_source/projects/buildings/archive/*-revision2.massetproj`。
- 公開: `engine/assets/growable_buildings.cpp`。敷地契約と生活小物の登録は先行制作のものを維持。
- キャプチャ用のカメラ指定は `engine/app/main.cpp` の対象2棟限定の audit 引数。
- 現行 `.massetproj` は `metroplex_new_photo_houses_review` が正本から出力する。

```powershell
python3 scripts/dev_check.py build
build/web-ui-release/bin/metroplex_new_photo_houses_review.exe assets_source out/visual-reviews/estate-refinement
python3 scripts/review_estate_refinement.py --reuse-exports
python3 scripts/review_estate_refinement.py --reuse-exports --revision2 --views three-quarter front
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/capture_estate_refinement.ps1
python3 scripts/assemble_estate_review.py
```

Blender 4.3.2 / Cycles CPU、Windows / DX12。確認者はこの依頼を担当した Codex。
外部の別確認者によるレビューとは区別する。

## 検証結果

対象レビューでは、実三角形へのレイ検査による窓の抜け、勾配のある屋根、側壁の接地、階段各段の支持と頭上2m、
車庫内部の空き、回転配置、敷地内 bounds、自然選択、支払失敗の rollback、保存復元、旧版 hash、LOD の予算を確認する。
最終の `web-ui-release` ビルドと staged Web UI の検証は成功。
[ビルドログ](visual-reviews/estate-refinement-2026-10-09/final-build.log)。
全方向キャプチャに使用した実行ファイルの SHA256 が最終ビルドと一致することも照合した。

対象・周辺の14テストは **14 / 14 成功**。
[最終の対象 CTest ログ](visual-reviews/estate-refinement-2026-10-09/final-targeted-ctest.log)。
住宅レビュー、形状、preview、アセット操作、旧写真住宅、古い住宅街、直接建設、小物、基礎、
Two Tone Townhouse とその敷地、Piloti、配色の回帰を含む。
旧アパートの汎用ガラス検査は Sakura Walkup の revision 1 を明示し、
現行住宅の gallery 統合検査も維持した。履歴 hash の検査は削除せず、旧版へ向け直している。

先に実施した全212件では **201成功 / 11失敗**。
[全体 CTest ログ](visual-reviews/estate-refinement-2026-10-09/full-ctest.log)。
そのうち4件（asset preview / asset command / photo detached / older neighborhood）は、
カタログ差し替え後も旧版を現行モデルとして検査していた fixture を修正し、上記の最終再実行で成功した。
以下7件の失敗は残っており、全体が成功したとは扱わない。

- `metroplex_station_equipment_tests`: 吊り表示器と支持材の干渉。
- `metroplex_station_photo_details_tests`: 駅の写真ディテール検査。
- `metroplex_building_detail_tests`: 汎用境界4部品の前提。
- `metroplex_parcel_dressing_worker_tests`: 汎用住宅の地面仕上げの前提。
- `metroplex_tests`: 駅の面・頂点数など7 assertion。
- `metroplex_asset_station_train_tests`: 駅の頂点数上限。
- `metroplex_shinkyo_startup_regression`: 854×480 の HUD 配置・操作性判定。

駅・汎用住宅関連の同名失敗は [以前の baseline](visual-reviews/older-neighborhood-2026-10-08/baseline-ctest.log)にも存在する。
今回の開始状態には別の未コミット制作があり、未変更 HEAD を同条件で再実行していないため、
名前の一致だけで原因が同じと断定しない。全体試験を最終版でもう一周したという意味でもない。
