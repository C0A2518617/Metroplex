# 夜景看板のアトラスと撮影

契約: [night-signage-contract-2026-11-12.md](../../docs/records/night-signage-contract-2026-11-12.md)。実在ブランド・既存キャラクターは禁止。看板ジェネレータは新規実装で、既存の japanese_signs / procgen signs は使用しない。

## 素材の取り込み

`assets_source/textures/signs/<種別>/*_v01.png` と同名の `.prompt.txt` を揃え、次を実行する。Python の追加パッケージ導入は不要（Pillow のみ）。

```powershell
python3 scripts/signs/pack_atlas.py
python3 scripts/signs/pack_atlas.py --check
.\build.bat build
python3 scripts/verify_bc7_textures.py --runtime build/web-ui-release/bin
```

未納品分のある開発中に限り `--placeholders` を付ける。番号付き色ベタを `out/signs_placeholder/` に作り、納品済みの画像を優先して不足スロットを埋める。最終画像への差し替えは再 pack と再ビルドだけ。通常実行は枚数不足・超過、寸法違い、prompt 不足をエラーにする。拡縮・切り抜きは行わない。入力は各種別でファイル名順になるため、納品完了後はファイル名を固定する。

生成先は `assets_source/textures/buildings/signs_atlas/`。`catalog.json` に出典・仮素材フラグ・セル矩形・半テクセル内側の UV・ページ SHA256 を記録し、`engine/assets/procgen/night_sign_atlas.inc` に C++ テーブルを生成する。manifest は該当行だけ更新する。

|種別|セル寸法|ページ内配置|枚数|ID|
|---|---|---|---|---|
|wall_h|1024×256|2×8|28|1442–1443|
|top_logo|1024×256|2×8|12|1444|
|vertical|256×1024|8×2|28|1445–1446|
|billboard|1024×576|2×3|14|1447–1449|
|station_big|1024×256|2×8|4|1450|
|window_room|512×512|4×4|10|1451|
|banner|256×1024|8×2|16|1452|

すべて 2048×2048。billboard 下端の 320px と最終ページの空きセルは暗色。セル間に余白を挟まない。看板の使用ページは 10 種、窓を合わせても 11 種で 14 種以下。window_room は別担当の窓描画用であり、本実装では窓へ割り当てない。

window_room は対向端の RGB 平均差を検査する（既定上限 32/255、`--seam-tolerance` で指定）。これは自動の継ぎ目検査であり、最終画像をタイル表示した目視確認も必要。`--check` は出力寸法・重複・ページハッシュ・セル数・UV テーブル行数・manifest を検査する。

製品ビルドの既存 BC7 コンパイラが `2048` の常駐寸法を読み、全 12 mip の `BC7_UNORM_SRGB` DDS を生成する。新しい 2048px の BC7/RGBA8 プールを追加し、ローカル RGBA fallback も同寸法を保持する。アトラスはビルドで縮小されない。シェーダーはセル内で mip footprint を clamp し、隣の絵や billboard の空き領域の混入を避ける。

11ページの BC7 全 mip は計約58.7MiB。既存のテクスチャプール予算256MiBは増やさず、現在の2冪容量拡張とLRUを維持する。

## 配置と予算

`procgen/night_signage.*` は full AssetDocument の壁／ガラスの箱から階ごとの露出面を探す。spec、保存形式、シミュレーションを変更しない。建物 seed と種類別プールからセルを決定し、LOD 間で同じ位置・絵柄を使う。商業・業務・複合のみ、建設中・放棄・焼損時は追加しない。

- high density と medium 商業を繁華街相当とする。正面（+Z）は従来通り、側面（+X）は空き幅3m以上で Wall / Billboard / TopLogo、1.5m以上で Vertical を追加する。それ以外は正面のみで、3階以上のテナントを間引く。
- 側面の空き幅は `graphics/night_signage_exposure.h` で既存32m空間索引を使って求める。道路の側面フラグ・区画隣接表はないため、周辺の区画矩形を建物の安全な包絡として使用する（空き区画も障害物扱い）。建物の配置中心・回転に変換し、全Box／配列を覆う壁奥行きの帯でクリップして、最寄りの障害物までの+X距離を得る。段差のある各壁面からの距離で判定する。包絡の外8mまでを探索し、角地の道路側もこの空き幅で判定できる。隣棟が区画内で後退している場合は実際より厳しくなる。
- 露出情報は保存しない。非同期では既存の不変ParcelBuildingSystemスナップショットからスレッドごとの索引を構築する。可変な道路・建物ポインタは渡さない。区画不足・不正形状・露出情報未指定時は側面なし。近隣区画の変更は露出結果を通じてタイルrevisionにも反映する。ギャラリーは周辺の根拠がないため正面のみ。
- wall_h は地上から最大10階、標準階高3.6m、各露出面の階あたり1〜2枚。大きな間口は幅8.4m以下のテナント区画に分け、階ごとに区画を選び、その幅の50〜90%を使用する。4:1を守り、1段は幅6.4m、2段時は幅4.2mまで。大型ビジョンと同じ高さの横看板は避ける。
- vertical は角寄りに0.8〜1.2m突出し、2〜3階ごとに連ねる。両面の文字はそれぞれ正立する。比率1:4。
- top_logo は36m以上の高層建物の上部に、各露出面1帯（high かつ70m以上は2帯）。幅は壁幅82%か14mまで。比率4:1。
- billboard は50m以上、または幅24m以上・高さ15m以上の商業施設を対象に、1〜3枚を先に確保。幅8〜20m、比率16:9。壁に8mの余裕がない場合は取り付けない。静止したアニメ調画像を表示し、点滅しない。
- banner は商業・業務・複合、高さ9m以上の正面にseedから0〜2枚。幅1.0〜1.4m、高さは幅×4。壁両端寄りで屋上縁、または標準階高3.6mの階上端から0.3m下がった位置を上端とし、壁から0.12m浮かせる。突出看板・ビジョン・ロゴ・他の垂れ幕と重ならず、全高を同じ連続壁面が支える位置だけに付ける。ベランダ面は上端が7.5mを超える位置を除外。上下に5cmの暗色棒、布は6mm厚。近距離のみ表示し、他の看板と同じ60枚予算・16頂点／36インデックスに含める。側面への垂れ幕追加は行わない。
- 地上／高架駅には庇の上に両側の station_big。大型コンコースには両側の billboard。地下駅には付けない。駅の既存名称表示は保持する。
- 1棟上限60枚。1枚16頂点・36インデックス・ライトボックス厚み0.15m、最大960頂点／2160インデックス。駅は最大4枚（64頂点）。追加 AssetObject、entity、instance、看板ごとの draw call は0。既存メッシュの頂点2400万・インデックス7200万の上限で打ち切る。全棟の本体→全棟の常設看板→近距離小看板→既存の装飾、の順に予算を使う。
- 幅4m未満の横看板と低密度の縦看板は NearDetails のみ。大型看板・ロゴ・繁華街の縦看板は CompactBase/FarBase にも残す。Combined は detail_focus の外で小看板を除外する。

看板面は明示的な authored_texture_id＋Sign material class。asset_material[8..15] はこの ID 範囲に限って発光倍率×16を持つ。`basic.hlsl` の既存 `nightFactor` により日没で点灯。横2.8、縦3.5、駅名4、ロゴ5、ビジョン6倍。垂れ幕は横看板のsignGainの0.25倍。ID1451は窓としてこの分岐から除外する。昼は通常の albedo。HDR のまま既存 bloom へ渡し、窓の在室・営業時間・航空灯の点滅から独立する。

## Claude が行う見た目の確認

本担当はゲームを起動しない。以下は撮影担当が実行する。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/mv/render_cut.ps1 -Cut night_signs -Json scripts/mv/night_signs.json -Overwrite
dev.bat sheet "out/mv/night_signs/*.png" --columns 3 --output out/sheets/night-signs.jpg
```

Hachiyo 既存の都心部カメラ座標を用い、22時固定・都市停止・180 settle frames。近景から中距離を通り、上空へ移る8秒の経路を1秒間隔で出力する。最初のフレームは `(3785,3085)`、高さ45m。JSON は既存撮影例からの座標なので、画面内に商業街が少ない場合は都心の商業／業務棟を捉えるよう調整する。

比較する点: 横看板の積層、縦看板の両面と角からの突出、上部ロゴ、ビジョンの16:9、遠景での残存、窓とは独立した発光と bloom、住宅に追加されないこと、壁からの浮き／潜り込み。昼比較は JSON を `out/` にコピーして start_hour を12、output_dirも変更して再撮影する。実画像の納品後は必ず再 pack し、番号仮画像のまま美観判定しない。

現在は軸に沿う Box の壁／ガラスが取り付け面の情報源。壁面オブジェクトを持たない純 ImportedMesh、回転・曲面のみの建物への追加は未対応。目視撮影は本担当では行わない。

## 実装時の検証（2026-11-12）

- `web-ui-release` 製品ビルド成功。BC7 全447スライスの寸法・mip検証成功。独立した DXC 検証8経路も成功。
- procgen_building、growable_presentation、authored_texture_transport、authored_texture_encoding、texture_pool_cache の5件成功。
- 現行カタログの対象439モデル（low95、medium203、high141）はすべて取り付け面を取得できた（単体CPUプローブ、seed42、scale1）。別の100 seedで住宅除外・決定性・比率・メッシュ予算・予算不足時の原子性を確認した。
- アトラス全96セルが入力画素と完全一致。寸法違いの入力拒否も確認。現時点は96セルすべて仮画像。
- 追加実行した asset_station_train と growable_physical_bounds は、看板検査に到達する前の既存資産公開処理で失敗。`unsafe or immutable published path` が原因で、変更前の親checkoutの両実行物でも同じ失敗を再現した。共有TEMPとworktree内専用TEMPの両方で再現。看板の変更と別の既存問題として残す。

ログは `out/signs-build-final.log`、`out/signs-required-tests.log`、`out/signs-bc7-validation.log`、`out/signs-catalog-probe.log`、`out/signs-probe.log`。追加テストと変更前の比較は `out/signs-tests-final.log`、`out/signs-bounds-test.log`、`out/signs-station-baseline.log`、`out/signs-bounds-baseline.log`。撮影・ゲーム起動・コミットは実施していない。

## 側面露出・垂れ幕追加の検証（2026-11-12）

- `web-ui-release` 製品ビルド完了、Web UI検証成功。依存ソースと既存BC7キャッシュは親checkoutの `build/` を使用。垂れ幕BC7を1スライス追加し、全448スライスの寸法・全mipを検証した。
- `pack_atlas.py --placeholders` と `--check` 成功。112セル／11ページ。既存96セル・10ページのハッシュは変更前と一致し、112セルすべてが入力画素と一致。垂れ幕16セルだけが仮画像。
- `test-related "texture_pool|night|procgen|growable|authored_texture"` の対象5件がすべて成功。追加実行した `growable_physical_bounds` は公開fixture作成で失敗。親checkoutの変更前実行物でも `unsafe or immutable published path` を再現した。
- `out/` の一時CPUプローブで200 seed×6段階の隙間について決定性・側面閾値・不明時抑止・垂れ幕0〜2枚・高さ条件・突出看板回避・予算不足時の原子性を確認。別の18ケースで回転、隣接区画の移動、タイル境界付近、不明スナップショットを確認。見た目を固定するテストは追加していない。
- 指定のLFSフィルタ無効オプション付き `git diff --check` 成功。ゲーム起動・撮影・コミットは行っていない。垂れ幕の実画像と目視確認はClaude担当。

ログ: `out/signs-side-build-final.log`、`out/signs-side-tests.log`、`out/signs-side-bounds-baseline.log`、`out/signs-side-bc7.log`、`out/signs-side-atlas.log`、`out/signs-side-probe.log`、`out/signs-exposure-probe.log`。
