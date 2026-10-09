# Colonnade Wave Villa (Slot 2) & Ochre Louver House (Slot 36) 制作記録

2026-10-09。`docs/make_building.md`に沿って、未更新の低層住宅2件（`Canal Row House` [slot 2] および `Machiya Shop House` [slot 36]）を、ユーザー提供の2枚の写真に基づく戸建住宅へ更新した。

基準HEAD: `31a01c9f029f06d39b208281b7a2f1c79fb88a3f`。

---

## 1. 制作ブリーフ

### Slot 2: Colonnade Wave Villa (旧 Canal Row House)

| 項目 | 設計内容 |
|---|---|
| ゲーム用途 | Residential / Low / level 1（新しい経済機能は追加しない） |
| 原画像 | 写真2（夜景照明のネオクラシカル大邸宅）。波打つ天蓋、4本の巨大なフルーテッド装飾円柱、アイアンワーク門扉・手摺 |
| 観測 | 温白色の石造ファサード、有機的な曲線の波状キャノピー、4本の古典主義風円柱、豪華なアイアンワークバルコニー、正面の黒アイアン門扉と石造門柱、間接照明・ウォールランプ |
| 推定 | 敷地 13.8m × 12.6m（実寸比率と区画グリッドへの適合）。本体 11.2m × 8.2m、最高軒高 7.4m |
| 座標 | Y上、+Z道路、中心X/Z=0、地表Y=0 |
| 素材 | モルタル・石材（温白色）、アイアンワーク（黒金物）、ブルーグレー窓ガラス、室内カーテン、コンクリート舗装、庭石・植栽、照明発光部 |
| 縮尺 | 1固定。敷地縮小なし |

### Slot 36: Ochre Louver House (旧 Machiya Shop House)

| 項目 | 設計内容 |
|---|---|
| ゲーム用途 | Residential / Low / level 1（新しい経済機能は追加しない） |
| 原画像 | 写真1（和モダン2階建て住宅）。黄土色の左官土壁、2階正面の黒木製縦格子ルーバー、黒の段違い切妻屋根、和の表札を持つ焼杉板塀、秋の紅葉（モミジ） |
| 観測 | 落ち着いた黄土色の塗り壁、2階の繊細な黒格子ルーバー、シャープな黒破風と瓦屋根、左手の焼杉板塀と「和」表札、鮮やかな赤のモミジ、右手の土塀と緑の低木植栽、コンクリート駐車スペース |
| 推定 | 敷地 12.0m × 12.8m。本体 8.8m × 6.2m、最高屋根高 6.4m |
| 座標 | Y上、+Z道路、中心X/Z=0、地表Y=0 |
| 素材 | 黄土色漆喰土壁、焼杉材・黒木組み、黒瓦屋根、ガラス、コンクリート、砂利、紅葉（赤葉）・常緑低木、照明発光部 |
| 縮尺 | 1固定。敷地縮小なし |

---

## 2. 編集元とシステム接続

- `engine/assets/photo_house_2.h` / `.cpp`: Colonnade Wave Villaの正本形状・マテリアル・LOD定義。
- `engine/assets/photo_house_36.h` / `.cpp`: Ochre Louver Houseの正本形状・マテリアル・LOD定義。
- `engine/assets/photo_building_sites.h`:
  - `indices`: `{37, 1, 38, 43, 82, 83, 0, 2, 36}` にスロット2および36を追加。
  - `footprints`: スロット2（13.8 × 12.6m）、スロット36（12.0 × 12.8m）を登録。
  - 完成敷地契約、直接建設対応、LOD切り替えに対応。
- `engine/graphics/photo_detached_lot.h`:
  - `colonnade_villa`: 玄関脇に装飾植木鉢（Pot）を配置。
  - `ochre_louver_house`: 玄関アプローチ脇に装飾植木鉢（Pot）を配置。
- `engine/assets/growable_buildings.cpp`:
  - `replace_photo_detached_buildings`: slot 2, slot 36の公開revision 2を登録。
  - `reset_to_builtins`: 旧revision 1（Canal Row House hash: `9842006414649319894ULL`、Machiya Shop House hash: `11208344754685211518ULL`）をアーカイブに完全保存。
- 保存互換性:
  - 既存セーブデータでrevision 1がバインドされている区画は、旧来の寸法・形状のまま解決される。
  - 直接建設メニューからはrevision 1は除外され、新revision 2のみが提示される。

---

### 3. LOD設計とポリゴン予算

どちらの物件も、`Near`（Combined）、`CompactBase`、`FarBase`の3段階LOD構成を持ち、Farは専用の閉じた中実コア構造によって内部の筒抜けを防止している。また、小部材（手摺子、ルーバースラット、配管、室外機等）はNearDetailsに分離され、Complementary LOD（`Near = Compact + Detail`）を満たす。

| 物件 | Near（頂点数） | Compact（頂点数） | Detail（頂点数） | 判定 |
|---|---:|---:|---:|---|
| **Colonnade Wave Villa (Slot 2)** (改修後) | 14,020 | 6,708 | 7,312 | 合格（Complementary LOD完全一致: 6,708+7,312=14,020） |
| **Ochre Louver House (Slot 36)** | 8,328 | 3,088 | 5,240 | 合格（Complementary LOD完全一致: 3,088+5,240=8,328） |

---

## 4. Colonnade Wave Villa (Slot 2) 建築品質大幅改修（2026-10-09）

ChatGPT作成の基準住宅（`Two Tone Townhouse` [slot 44]）との品質格差を解消し、`docs/make_building.md`を遵守して正面・背面・左側面・右側面・屋根の全方向を個別レビュー・再設計した。

### 改修内容と建築的妥当性
1. **波状天蓋と主屋陸屋根の接合構造（屋根・庇・柱の支持関係の健全化）**:
   - 初期の全奥行き18段スラブ（側面から階段状に見えていた重大な破綻）を完全撤去。
   - 正面列柱（Z: 1.15〜2.45m）上のみに波状天蓋を集中させ、主屋上部は連続した防水コンクリート陸屋根（笠木付きパラペット、マンホール点検口、通気管）に変更。
   - 天蓋左右両端は古典主義的フリーズ・エンタブラチュア梁を介して主屋側面のパラペットおよびコーニスへ段差なく接続。
2. **2階バルコニー袖壁の構造的矛盾解消（中空浮遊壁の撤去と開放ポルティコ化）**:
   - 1階が吹き放ちの列柱ポーチであるにもかかわらず、2階両側面に2.8mの重厚な組積造盲壁が宙に浮いていた構造的不自然さを是正。
   - 盲壁を撤去し、正面と同じ意匠のロートアイアン（鍛鉄スクロール紋様・手摺子）リターン手摺および柱頭〜壁付ピラスターを結ぶ本格的な石造エンタブラチュア梁・アーキトレーブ梁を新設。側面からも列柱とバルコニーの美しい抜け感を実現。
3. **主屋全周の古典主義モールディング帯と隅柱（クオイン）**:
   - 腰壁台座帯（Foundation Plinth, Y=0.54m）、階間胴蛇腹（Belt Course, Y=3.60m）、屋根軒蛇腹（Crown Cornice, Y=6.60m）を正面・左右・背面の4面すべてにシームレスに周回。
   - 主屋4隅に古典主義的隅ピラスター（Quoin Pier）と笠木角冠石を設置し、パラペットの隙間・不自然な黒い溝を完全解消。
4. **側面・背面の開口部再設計（室内機能・採光・換気・プライバシー・隣棟配慮）**:
   - **左側面（サービス・主寝室ゾーン）**: 1Fフォーマルダイニング（大型上げ下げ窓＋ペディメント）、1Fキッチン（カウンター上の高窓換気窓）、1F勝手口（庇・沓脱石ステップ・框ドア）、2F主寝室シッティング（優雅な装飾窓）、2F主寝室専用バス（プライバシー高窓）、2Fゲスト寝室窓。
   - **右側面（サロン・書斎・ゲストゾーン）**: 1Fリビングサロン（採光窓）、1F書斎・ライブラリー（読書机用窓）、1Fパウダールーム（型板ガラス高窓）、2F洋室窓、2Fゲストバス高窓。
   - **背面（裏庭テラス・サロンゾーン）**: 1F中央に庭園テラスへ連続するフランス窓風のフレンチ観音開きドア（格子ガラス・蹴込板・真鍮ハンドル・ペディメント・左右ウォールスコンス照明）、1F朝食室窓、1F書斎背面窓、2F中央階段吹抜アーチ窓、2F左右寝室窓。
5. **生活設備・ユーティリティの整理と窓干渉解消**:
   - 従来背面窓に重なっていた給湯器を**左側面サービスエリア（勝手口横、Z=-4.52m）**へ移設。背面庭園テラスの美観とプライバシーを完全確保。
   - 左側面にエコジョーズ給湯器（排気フード・給水管・給湯管・ガス管）、電気メーター・引込配管、雨水竪樋（ホッパーヘッド・控え金物）。
   - 右側面にガスメーター、二系統マルチエアコン室外機（コンクリート基礎台・ファンガード・冷媒配管化粧カバー・壁面引込ベント）。
6. **敷地境界壁の完全収容**:
   - 敷地全周（左右・背面）に石笠木付き化粧組積造塀と重厚な角柱を配置。13.8m × 12.6mの敷地境界内（$|X| \le 6.85$m, $|Z| \le 6.25$m）に完全収容。

---

## 5. 歩行者動線・頭上クリアランス（Headroom >= 2.0m）

道路境界から玄関ドアに至るアプローチ動線、階段踏面、玄関踊場において、頭上2.0m以上のクリアランスを全領域で検証済み。

- **Slot 2 (Colonnade Wave Villa)**:
  - 道路境界から門扉通過部（X: -1.0〜1.0, Z: 5.6〜6.2）: 門扉を支柱側に開放配置し中央1.6m幅を完全確保。
  - 階段各段（Z: 3.2〜5.1）およびポルティコ（Z: 2.0〜2.8）: 天蓋下クリアランス >= 2.0m。
- **Slot 36 (Ochre Louver House)**:
  - 駐車スペース（Z: 2.8〜6.2）および道路〜門口（X: -0.8〜0.3, Z: 2.3〜6.2）: クリアランス >= 2.0m。
  - 玄関下段ステップ（Z: 1.85〜2.15）および玄関石敷き踊場（Z: 0.92〜1.70）: 軒下・玄関灯下クリアランス >= 2.0m。

---

## 6. テスト・検証

以下の自動テストおよび検証ツールによって品質を保証:
1. `metroplex_new_photo_houses_review`:
   - スロット2および36のドキュメント検証、`.massetproj`保存・読込roundtrip、ランタイムエンコード/デコードroundtrip。
   - 自然成長選択（指定寸法でのみ選択、アンダーサイズ区画での成長拒絶）。
   - 直接建設の価格・支払いロールバック・配置処理・不変条件検証。
   - セーブ/ロード永続化および旧セーブデータ（revision 1）の非移行検証。
   - 全LOD描画、敷地境界内収まり、頭上2.0mクリアランス検査。
2. CTest回帰テストスイート:
   - `metroplex_kansa_building_rebuild_tests`
   - `metroplex_asset_preview_tests`
   - `metroplex_photo_detached_review`
   - `metroplex_photo_palette_review`
   - `metroplex_direct_construction_tests`
   - `metroplex_older_neighborhood_review`
   - `metroplex_kawara_house_review`
   - `metroplex_new_photo_houses_review`
   全8テストがパス（100% passed）。

---

## 7. ビジュアルレビュー（Cycles CPU & Metroplex DX12 実機）

### Blender 4.3 Cycles CPU レンダリング
[`docs/visual-reviews/new-photo-houses-2026-10-09/`](visual-reviews/new-photo-houses-2026-10-09/):
- `colonnade-wave-villa-review.jpg`: 10面総合レビューシート（正面・斜め・背面・屋根伏図・左側面・右側面・街路目線・夜景・Compact・Far）
- `colonnade-wave-villa-front.png`: 正面立面正射投影
- `colonnade-wave-villa-three-quarter.png`: 俯瞰鳥瞰パース
- `colonnade-wave-villa-rear.png`: 背面庭園立面正射投影
- `colonnade-wave-villa-roof.png`: 屋根伏図・敷地配置正射投影
- `colonnade-wave-villa-left.png`: 左側面立面正射投影（サービス・主寝室側）
- `colonnade-wave-villa-right.png`: 右側面立面正射投影（サロン・書斎側）
- `colonnade-wave-villa-street.png`: 道路アイレベルパース
- `colonnade-wave-villa-night.png`: 夜間ライトアップ照明検証
- `colonnade-wave-villa-compact.png`: 中景 Compact LOD
- `colonnade-wave-villa-far.png`: 遠景 Far LOD（中実遮光コア構造）
- `two-houses-lineup.png`: Slot 2 と Slot 36 の並び比較

### Metroplex DX12 実機キャプチャ
[`out/visual-reviews/villa-dx12/`](../../out/visual-reviews/villa-dx12/):
- `three-quarter.png`: 正面斜め屋根監査カメラ（昼）
- `rear.png`: 背面斜め屋根監査カメラ（昼）
- `night.png`: 正面斜め夜間監査カメラ（21:00）
- `night-rear.png`: 背面斜め夜間監査カメラ（21:00）
