# 高密度オフィス10棟の再制作

2026-10-11。基準 `7adc41f1526fe51efa52b2449bae2a7e35535dfe`、作業ブランチ `codex/systems-visibility-review`。
対象10棟を同じID・UUID・Office/High・level 3のまま公開revision 2へ更新する。
旧revision 1は元の生成経路を互換カタログへ保持する。配置済み建物の形・敷地・色・scaleを変更しない。

## 制作ブリーフ

[制作教科書](make_building.md)、[実装](make_building_implementation.md)、[事例](make_building_cases.md)、
[テンプレート](make_building_templates.md)、[低密度](low_office_rebuilds.md)、[中密度](medium_office_rebuilds.md)を使用した。
ルートAGENTS.mdと適用対象 `.agents/skills` は本checkoutに存在しない。
`tools-external/model-workbench/AGENTS.md` は今回編集しない別ツールの範囲である。
Two Tone Townhouseの知見は、原寸開口・深い玄関・意味別素材・完成敷地・支持の一致へ適用した。
新規添付写真や実在資料は使用していない。年代感、寸法、背面、設備配置はゲーム用の設計仮定であり、
実測・特定建物の再現・法規適合を主張しない。

|ID|名称|完成敷地m|主要な識別特徴|
|---:|---|---|---|
|28|Metroplex Tower|30×30|石調の本社塔、広い基壇、縦ピア、上部設備|
|29|Aurora Corporate|26×30|細身のガラス塔、非対称の機械室冠、軽い低層部|
|34|Civic Step Offices|32×32|幅の広い公共系オフィス、三段の後退、テラス|
|35|Gateway Twin Offices|32×28|高さの異なる双塔、低い連結基壇、正面広場|
|47|Station Side Offices|18×24|駅前の細長いビル、細かな縦割り、背面サービス|
|48|Business Street Slab|30×24|横長の旧来型業務ビル、太い水平帯、広い低層窓|
|72|Business Garden Court|26×28|高い後棟、低い二翼、入口につながる中庭|
|77|Aster Blade Offices|18×24|細身の縦フィン、片側の連続したサービス壁と冠|
|78|Nami Crown Offices|24×26|段階的に細くなる三層の冠、ガラスの塔|
|79|Mirai Exchange|28×28|高い公共ロビー、非対称の後退、片側の低い付属棟|

編集元は `engine/assets/high_office_a.cpp` / `high_office_b.cpp` / `high_office_c.cpp`。
各棟の寸法、入口・設備・内部表現の範囲は[A群](high-office-a-2026-10-11.md)、
[B群](high-office-b-2026-10-11.md)、[C群](high-office-c-2026-10-11.md)に記録する。
高層部は階数と窓列の全組合せへ小物を増やさず、連続したガラス・帯・縦材へまとめる。
近景の入口と遠景の塔・屋上へ頂点予算を配分する。家具付き全階内装や全館内の移動機能は範囲外。

## 統合契約

- 1単位=1m、Y上、+Z道路。全完成敷地が原寸scale 1。自然選択・直接建築とも不足敷地へ縮小しない。
- `high_office_rebuilds.h`から既存`photo_building_sites`契約へ登録し、Office用途を明示する。
  名称のphoto/住宅は用途を意味しない。経済モデルや課金の正本を追加・変更しない。
- 自転車と鉢は`residential_props`の共有形状。棟別座標を`photo_detached_lot`の共通plannerへ登録し、
  本体と同じ支持高・回転・境界を使う。支持・全敷地の境界条件を満たさない小物は省略する。
- 各棟3配色。外壁・帯・建具を意味別slotで組み、ガラス・設備・舗装・発光は保護する。
  UUIDと保存seedから選択し、カメラ・時刻・LODで再抽選しない。Farも解決済み素材を受け取る。
- 旧版を新規選択へ再露出しない。低・中密度、住宅、工業、駅、経済システムの無関係な改修は行わない。

## 再現と受け入れの範囲

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_high_office_review -j4
build/web-ui-release/bin/metroplex_high_office_review assets_source out/visual-reviews/high-offices
python3 scripts/review_high_offices.py --reuse-exports --comparison --palettes --samples 32
python3 scripts/review_high_offices.py --reuse-exports --comparison --before --samples 32 --views front three-quarter rear
python3 scripts/review_high_offices.py --archive-only
ctest --test-dir build/web-ui-release --output-on-failure -j4
```

productionで配置・保存した本体・完成敷地・共有小物のメッシュを撮影する。
配色比較は本体＋建築外構、旧版比較は旧revisionの保存された敷地である。
昼夜・Near/Compact/Far・旧新版の対応する画像ではカメラ条件を固定する。
Linux Blender/Cycles CPU画像はWindows/DX12本番の証拠と区別する。
夜の発光はCPU近似であり、nativeの部屋別点灯・時刻マスク・反射の受け入れではない。
画像生成AI、evaluate系bat、tools/visual_review/check.bat、ユーザーのローカルGemini APIは使用しない。

## 単体メッシュ予算

最終production経路の本体メッシュ。共有小物はNear/Compactに別途合成し、保存と非同期workerまで検査する。
DetailはNearを分割した近距離専用部分。Farはガラス、主要な屋上設備、塔の輪郭を維持する。

|ID|編集object|Near頂点|Compact頂点|Detail頂点|Far頂点|
|---:|---:|---:|---:|---:|---:|
|28|140|8304|5264|3040|6288|
|29|141|9432|4672|4760|6672|
|34|213|10920|7080|3840|9288|
|35|158|12936|7556|5380|8952|
|47|115|8904|5984|2920|6192|
|48|111|8184|4424|3760|5664|
|72|281|12240|6880|5360|11136|
|77|207|10152|5532|4620|9264|
|78|259|11904|6284|5620|11016|
|79|264|11760|6180|5580|10872|

## 検証記録

[検査の範囲](visual-reviews/high-offices-2026-10-11/validation-scope.md)、
[集約検査と基準比較](visual-reviews/high-offices-2026-10-11/VALIDATION.md)、
[実画素レビューと修正履歴](visual-reviews/high-offices-2026-10-11/CPU_REVIEW.md)を参照。
専用検査は旧revisionの保持、原寸自然成長、有料直接建築と失敗rollback、回転、支持、ゴースト、
保存復元、同期・実非同期経路、3配色、Near/Compact/Far、建設中表示を扱う。

最終変更後のLinux集約は **187件中170成功・既存16失敗・1未実行、新規失敗0**。
同条件の基準は186件中169成功・16失敗・1未実行で、追加した高密度専用reviewが成功した。
関連8試験も全成功。既存17件の失敗・未実行理由は、checkoutパスと日時だけを正規化して全文一致する。
全91 IDの旧154revisionについて文書・Near全属性のhashが完全一致し、対象10棟revision 2だけが追加された。

全targetビルドは終了1：Windows専用の `metroplex` / `metroplex_render_benchmark` が `Windows.h` 不在で失敗する。
CTestは既存失敗を含み終了8であり、全体合格とはしていない。建物テクスチャの実体138件を基準・変更後で揃え、
他カテゴリの未取得LFS素材とmetric-only fontという条件も保持した。テスト閾値・既存期待hashは緩めていない。

[10棟一覧](visual-reviews/high-offices-2026-10-11/high-offices-overview.jpg)と、棟別の昼夜・LOD・配色・旧版比較画像を検証記録に保存する。
Libraryへ新規保存済み：[high-offices-overview.jpg](https://chatgpt.com/api/library/files/libfile_56acfbb72af481919b0381bdc3fcbe75/download)、`library_file_id=libfile_56acfbb72af481919b0381bdc3fcbe75`、返却された版は `0`。
[保存確認と一覧画像SHA256](visual-reviews/high-offices-2026-10-11/library-delivery.json)。
