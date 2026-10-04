# PV用都市マップ

`--pv-map=tokyo` と `--pv-map=new_york` は、PV撮影専用の静的都市シーンです。建物、道路、地上鉄道の配置はOpenStreetMapの形状データを加工したオフライン資産から描画します。ゲーム内での建設、交通、人口シミュレーション用マップではありません。

```powershell
python3 scripts/dev_check.py build
./scripts/pv_city.ps1 -Map tokyo -View street -Mode Play -Zoom -Hour 19
./scripts/pv_city.ps1 -Map new_york -View second -Mode Play
./scripts/pv_city.ps1 -Map tokyo -View wide -Mode Capture -OutputRoot out/pv-review-01
```

`street` は新宿 O-Guard 付近の近景、`hero` は新宿西口の俯瞰、`second` は渋谷、`wide` は新宿と渋谷を含む引き画です。東京の `-Zoom` / `--pv-zoom` は近景から広域へ420フレームでカメラを補間します。`-CaptureFrame` / `--pv-capture-frame=` でその途中を静止画にできます。ゲーム実行ファイルでは `--capture-x=`, `--capture-z=`, `--capture-height=`, `--capture-yaw=`, `--capture-pitch=`, `--capture-target-height=` で画角を調整でき、`--pv-capture=<bmp path>` でUIなしの1920×1080 BMPを撮影して終了します。昼夕夜は `--time-of-day=` で指定します。

新宿の近景には高架構造を追加しています。看板表示、地表、建物ファサードは試作段階であり、販売用PVの採用画としては未承認です。画面全体を見て実写資料の街路感や地名の判別性を確認してください。

## データと加工

- 出典: [© OpenStreetMap contributors, ODbL 1.0](https://www.openstreetmap.org/copyright)。取得日時、範囲、件数、SHA-256は `assets_source/geodata/pv_tokyo.json` と `pv_new_york.json` に記録。
- 建物フットプリントを最小面積の回転矩形へ近似し、登録された `height` または `building:levels` を高さに使います。高さ未登録の場合はPV用の地区別推定値を使います。各矩形の幅・奥行・向き・最大高さを維持したまま、R（住宅）・C（商業）・O（オフィス）それぞれに Low（18m未満）/ Mid（18〜55m未満）/ High（55m以上）の9モデルを当てます。屋根、段状後退、低層部、窓の描き方は用途と都市で変えています。精密な実在建物モデルではありません。
- 写真資料を確認して、新宿の西口高層群、都庁双塔、コクーンタワー、およびマンハッタンのダウンタウン／ミッドタウン二峰、著名建物の高さを補正しています。既存OSM建物の外形寸法は動かさず、都庁の塔だけ元フットプリント内に補助形状を追加しました。出典と補正は `scripts/pv_tokyo_style.py` と `scripts/pv_new_york_style.py` に記録しています。
- 公開データの範囲は新宿〜渋谷とマンハッタン南部〜ミッドタウン〜対岸の撮影核です。その外側は、10〜20km級の引き画で市街地が途切れないよう、低層の背景建物を決定論的に生成します。ソース形状と生成物の件数はメタデータで分けています。
- 新宿中央公園、明治神宮、Central Parkの緑地は、OSMの境界を細い地面帯へ変換しています。取得した境界は `out/pv_osm_cache/*_park.json` と `tokyo_meiji.json`、識別子とハッシュは各資産メタデータに記録しています。
- ハドソン川とイースト川は地理的な回廊に沿うPV用の幅付き水面で、測量した岸線ではありません。鉄道は地上の線形を描画し、列車運行は再現しません。
- 実行時にネットワーク接続は不要です。`python3 scripts/build_pv_city_maps.py` は取得済みの `out/pv_osm_cache/*.json` を入力にして資産を再生成します。更新時のみ `--download` を使い、建物・道路をOverpass、公園境界をNominatimから取得します。Python依存は `requests` と `shapely` です。

PVのクレジットまたは公開説明文に「© OpenStreetMap contributors (ODbL 1.0)」と [著作権ページ](https://www.openstreetmap.org/copyright) へのリンクを含めてください。加工データの再配布時にもODbLの条件を維持してください。
