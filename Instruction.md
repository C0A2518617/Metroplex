# Metroplex Asset Builder 仕様書

> この文書はAsset Builderの長期製品仕様を定義する。
> 現在の実装順序と完了判定は `metroplex_tasks.md` のPhase 1を正とし、
> Phase 1で明示的に延期した項目は未実装でもPhase 1未完了とは扱わない。

# 0. Phase 1実行契約 — Screenshot-ready Authoring

## 0.1 目的

Phase 1では、既存の「単一OBJをゲーム内でPreview / Save / Publishする」vertical sliceを、
**撮影用の建物・駅部品・都市小物を反復制作できる最小authoring workflow**へ引き上げる。

完全な3D DCC、最終製品の独立アプリ化、任意Mesh編集はPhase 1の完了条件に含めない。
ただし、Phase 1で追加するProject、Geometry、Material、Validation、Buildのcoreは、
後から独立アプリへ移せるようゲーム進行・World Save・WebView DOMから分離する。

## 0.2 Phase 1の必須範囲

### Project / Build

* `New / Save / Save As / Load` が実際の編集Projectに対して動作する
* 編集Projectは `.massetproj`、Runtime Assetは `.masset` として分離する
* 保存済みProjectが再起動後のAsset Browserに表示され、再編集できる
* 旧Asset Builder documentと `.mplxasset` published revisionは読込互換を維持する
* Runtime formatの生成は共有Compiler Interfaceを唯一の実装とし、UIから独自encodeしない
* Publish済み `(UUID, revision)` のimmutabilityを維持する

### Geometry Authoring

* Box / Plane / Cylinderを追加できる
* 1 Assetに複数Objectを保持できる
* Objectを一覧から選択、複製、削除できる
* Position / Rotation / ScaleをXYZ数値で編集できる
* 選択Objectのaxis-constrained MoveをViewportで操作できる
* 1D / 2D Arrayをinstanceとして作成し、countとspacingを再編集できる
* OBJをImported Mesh Objectとして追加できる

任意parenting、Vertex / Edge / Face編集、Extrude / InsetはPhase 1では要求しない。
Hierarchy UIはProject root直下のObject一覧とArrayの親子表示まででよい。

### Material

* 複数Materialを作成、複製、削除できる
* Object単位でMaterialを割り当てられる
* Base Color、ReflectionまたはMetallic、Roughness、Emissionを編集できる
* Texture参照がProjectへ保存され、PreviewとBuild後Runtimeの双方で表示される
* Missing Textureと不正なMaterial値をValidationで検出する

Face単位Material PaintとTexture画像編集はPhase 1では要求しない。

### Preview / Validation

* Metroplex Runtime rendererを使って編集中AssetをPreviewできる
* Perspective CameraのOrbit / Pan / Zoomが動作する
* Day / Nightを切り替え、Emissionを確認できる
* Asset TypeをBuilding / Station Component / Prop / Vehicle / Infrastructureから選択できる
* ERROR / WARNINGを分けて表示し、ERRORがある場合はBuildを拒否する
* Triangles、Vertices、Materials、Instancesを表示する
* ProjectのUUID、Name、Asset Type、source dependenciesをRuntime Assetへ保持する

## 0.3 Phase 1で延期する項目

以下は長期仕様には残すが、Screenshot Buildの完了条件から外す。

* `MetroplexAssetBuilder.exe` としての独立hosting
* glTF / GLB / FBXの実Runtime importer
* 任意階層parentingと完全なMove / Rotate / Scale gizmo
* Face Material Paint、Texture Paint、UV編集
* Attachment Point、Collision Editor、LOD Editor
* Procedural Facadeと高度なMesh Editing
* Thumbnail自動生成と高度なAsset Browser検索
* 任意AssetのWorld Save永続配置
* Station / Train composition UI

Station / Train Builderは、Phase 1中もPublished Asset revisionを消費する側に限定し、
Asset Builderの画面へ編成・駅構成機能を追加しない。

## 0.4 Phase 1受入シナリオ

Phase 1は次のすべてを現HEADの実UIで完了した時点で `[x]` とする。

1. 新規ProjectからBoxとArrayを使い、5階以上の簡易Buildingを15分以内に作成する
2. Box / Plane / CylinderからStation ComponentとPropを各1件作成する
3. OBJを1件Importし、MaterialとTextureをPreviewへ反映する
4. Projectを保存し、ゲーム再起動後にAsset Browserから再読込して編集状態が一致する
5. Validationを通して `.masset` をBuildし、Runtime Previewへ読込む
6. Validation ERRORを意図的に発生させ、Buildが拒否されることを確認する
7. Building / Station Component / Propの3 Assetを同一Preview Sceneで昼夜確認する
8. `web-ui-release` build、Asset Builder unit tests、関連CTestをすべて通す

目視結果、所要時間、生成Asset、Build/Test結果を `metroplex_tasks.md` に記録する。

# 1. 概要

**Asset Builder** は、Metroplex向けの建物・車両・駅部品・道路付属物・Props等を制作するための**独立した外部アプリケーション**とする。

目的はBlender等の汎用DCCを置き換えることではなく、

> **「Metroplexで使える都市Assetを、専門的な3D知識が少なくても高速に量産できる」**

ことにある。

Metroplex本体とは分離し、既存の

`assets_source/ → metroplex_asset_compiler → assets/*.masset → Runtime`

というAsset Pipelineへ接続する。

Metroplex本体はC++20・DirectX 12を中心としたdependency-lightな構成を維持し、Asset Builder固有の編集機能をRuntimeへ持ち込まない。

---

# 2. 基本方針

## 2.1 外部アプリケーション

最終製品のAsset Builderは以下の独立実行ファイルとして提供する。

`MetroplexAssetBuilder.exe`

Metroplex本体を起動しなくてもAssetを制作・保存・検証できること。

ゲーム本体と共有するのは必要最低限のAsset定義、Material定義、serialization、preview rendering等とする。

Phase 1に限り、既存のMetroplex内WebViewパネルを移行用hostとして使用してよい。
この例外はUI hostだけに限定し、Asset Project、Geometry、Material、Validation、Compiler Interfaceを
`engine/app/main.cpp` 固有の状態やゲームのWorld Saveへ追加してはならない。

---

## 2.2 非破壊編集

Asset Builderのプロジェクトファイルには可能な限り**編集可能な元データ**を保持する。

最終Runtime Assetとは分離する。

例：

`station_building.massetproj`

↓

`metroplex_asset_compiler`

↓

`station_building.masset`

`.masset` はRuntime向けデータであり、原則として編集用データとして扱わない。

---

# 3. 対象Asset

初期バージョンでは以下を対象とする。

### Building

住宅、商業、オフィス、工業、公共施設、駅ビル等。

### Vehicle

鉄道車両、自動車、バス、トラック等。

### Station Component

ホーム、屋根、柱、階段、エスカレーター、改札設備、駅名標等。

### Prop

街灯、標識、信号機、ベンチ、樹木、フェンス、広告等。

### Infrastructure Component

橋脚、防音壁、架線柱、トンネル設備等。

将来的には船舶・航空機などにも拡張可能なAsset Type体系とする。

---

# 4. UI構成

基本UIは以下とする。

```text
┌──────────────────────────────────────────────────────────┐
│ File Edit View Create Tools Build                       │
├─────────────┬────────────────────────────┬───────────────┤
│             │                            │               │
│ Hierarchy   │                            │ Inspector     │
│             │        3D Viewport         │               │
│ Asset       │                            │ Transform     │
│ Objects     │                            │ Material      │
│             │                            │ Properties    │
│             │                            │ Metadata      │
├─────────────┴────────────────────────────┴───────────────┤
│ Materials / Textures / Asset Browser                    │
├──────────────────────────────────────────────────────────┤
│ Status / Validation / Build Output                      │
└──────────────────────────────────────────────────────────┘
```

Viewportを最大領域とし、UIによって3D編集領域を過度に圧迫しない。

---

# 5. 3D Viewport

最低限以下に対応する。

* Perspective / Orthographic Camera
* Orbit
* Pan
* Zoom
* Object Selection
* Multi Selection
* Move
* Rotate
* Scale
* Local / World Axis
* Grid
* Grid Snap
* Rotation Snap
* Scale Snap
* Vertex / Edge / Face表示
* Bounding Box表示
* Collision表示
* Origin表示

Metroplex Runtimeと可能な限り同じMaterial・Lighting PipelineでPreviewする。

これにより、

**Asset Builderでは綺麗だったのにゲーム内では全く違う**

という問題を防ぐ。

---

# 6. Primitive Modeling

Asset Builder単体で簡単なAssetを0から作れるようにする。

初期Primitive：

* Box
* Plane
* Cylinder
* Sphere
* Cone
* Prism

各Primitiveについて、

* Position
* Rotation
* Scale
* Dimensions
* Segments

を変更可能とする。

特に都市Asset制作で多用する**Box操作を最優先**する。

---

# 7. Mesh Editing

最低限以下を提供する。

* Vertex選択
* Edge選択
* Face選択
* Move
* Rotate
* Scale
* Extrude
* Inset
* Duplicate
* Delete
* Merge
* Separate
* Flip Normal

ただしBlender級のMesh Editorを目標にはしない。

Asset Builderは、

**Box Modeling + Material + Repetition**

によって都市Assetを高速制作することを主眼とする。

---

# 8. Repeat / Array

都市Assetでは同じ構造が大量に繰り返されるため、重要機能として実装する。

例えば窓1枚を作成し、

```text
Horizontal Count: 8
Horizontal Spacing: 3.0m

Vertical Count: 12
Vertical Spacing: 3.2m
```

とすることでビル壁面を生成できる。

対象例：

* 窓
* バルコニー
* 柱
* ドア
* ホーム柵
* 枕木
* 座席
* 車両窓
* 照明

可能であれば実Mesh複製ではなくInstanceとして保持する。

---

# 9. Material System

Materialには最低限以下を持たせる。

```text
Base Color
Base Texture

Metallic
Roughness

Normal Map

Emission Color
Emission Texture
Emission Strength

Alpha Mode
Double Sided
```

Metroplex RuntimeのMaterial仕様と1:1対応させる。

---

# 10. Material Paint

Asset Builderの重要機能とする。

ユーザーはMaterialを選択し、**3Dモデルへ直接塗る**ことができる。

Paint対象：

* Face
* Region
* Brush

例えば、

```text
Concrete
Glass
Steel
Painted Metal
Asphalt
Brick
Roof
Emission Window
```

などのMaterial Presetを用意する。

「テクスチャ画像を作ってUV展開して貼る」という工程を必須にしない。

---

# 11. Texture Paint

より詳細なAsset制作向けにTexture Paintを提供する。

基本ツール：

* Brush
* Eraser
* Fill
* Rectangle
* Line
* Color Picker

Layer：

```text
Base Color
Roughness
Metallic
Emission
```

高度な画像編集ソフトを再実装することは目的としない。

---

# 12. Procedural Facade

Building制作の高速化機能として、Facade Generatorを将来的な主要機能とする。

壁面を指定して、

```text
Floor Height: 3.2m
Floors: Auto

Window Width: 1.8m
Window Height: 2.0m
Horizontal Spacing: 0.8m

Ground Floor Style: Commercial
Upper Floor Style: Office
```

等から外壁を自動生成する。

これによって単純な箱から都市用Buildingを短時間で制作可能にする。

---

# 13. Vehicle制作支援

Vehicle Assetには専用Metadataを持たせる。

例：

```text
Vehicle Type
Length
Width
Height

Front
Rear

Wheel / Bogie Positions

Door Positions
Passenger Capacity
Seat Capacity
```

鉄道車両では追加で、

```text
Pantograph Position
Coupler Position

Destination Display
Service Display

Headlight
Taillight
Interior Light
```

等のAttachment Pointを設定可能にする。

---

# 14. Dynamic Display

Assetの一部Material/Textをゲーム側から変更できる仕組みを持つ。

用途：

### Railway

* 行先
* 種別
* 路線名
* 車両番号

### Building

* 店舗名
* 企業名
* 看板
* 広告

### Station

* 駅名
* 番線
* 行先案内

Asset BuilderではDynamic Surfaceを指定する。

例：

```text
Dynamic Surface
Type: DestinationDisplay
ID: front_destination
```

RuntimeがそのSurfaceへ文字・Texture等を供給する。

---

# 15. Attachment Point

Assetへ論理的な接続点を設定できる。

例：

```text
door_01
door_02

wheel_front
wheel_rear

coupler_front
coupler_rear

platform_connection
roof_attachment

light_front_left
light_front_right
```

Position / Rotationを持つ。

Station BuilderやVehicle Systemから利用可能とする。

---

# 16. Collision

Collision Editorを搭載する。

対応：

* Box Collider
* Sphere Collider
* Capsule Collider
* Convex Hull
* Mesh Collision

都市Assetでは可能な限り単純Colliderを推奨する。

ViewportではCollision GeometryをOverlay表示可能とする。

---

# 17. LOD

Assetは複数LODを保持可能とする。

```text
LOD0
LOD1
LOD2
LOD3
```

Viewportで各LODを切り替えて確認できる。

また、

```text
Generate LOD
```

による自動簡略化を将来的に提供する。

都市圏全体を描画するMetroplexではLODをAsset仕様の標準機能として扱う。

---

# 18. Night Preview

都市景観確認用としてLighting Preview Modeを持つ。

```text
Day
Sunset
Night
Overcast
Custom
```

NightではEmissionを確認可能とする。

建物窓、駅照明、車両室内灯、看板等の確認に使用する。

---

# 19. Import

外部DCCとの併用を可能とする。

最低限、

**glTF 2.0 / GLB**

を主要Import形式とする。

必要に応じてOBJ等を追加する。

FBXについてはライブラリ依存・ライセンス・実装コストを考慮し、必須要件とはしない。

Import後はMetroplex AssetとしてMaterial、Collision、Metadata、Attachment Point等を設定できる。

つまり、

```text
Blender
   ↓
GLB
   ↓
Asset Builder
   ↓
Metroplex Metadata
   ↓
.masset
```

を正式な制作経路として認める。

---

# 20. Asset Metadata

Assetには共通Metadataを持つ。

```text
UUID
Name
Asset Type
Author
Description

Version
Revision

Tags

Bounding Box
Origin

Dependencies
```

ゲーム内部では原則として表示名ではなくUUIDでAssetを識別する。

---

# 21. Building Metadata

Buildingでは追加情報として、

```text
Footprint
Entrance Points
Service Points
Road Connection

Zone Compatibility

Residential
Commercial
Office
Industrial
Civic
Station
```

等を設定可能とする。

ゲームロジックそのものをAssetへ埋め込まず、Runtime側のBuilding Definitionとの境界を明確にする。

---

# 22. Validation

Export前に自動Validationを行う。

例：

* Missing Material
* Missing Texture
* Invalid Normal
* Zero Scale
* Missing Origin
* Missing Collision
* Invalid Attachment Point
* Invalid LOD
* Excessive Polygon Count
* Missing Dependency
* Duplicate UUID

Severity：

```text
INFO
WARNING
ERROR
```

ERRORが存在する場合はRuntime Asset Buildを拒否できる。

---

# 23. Performance Budget

Asset Typeごとに推奨Budgetを定義する。

Validation画面で、

```text
Triangles
Vertices
Materials
Textures
Texture Memory
Instances
LOD Count
Estimated GPU Memory
```

を表示する。

単純な「Polygon数」だけではなく、都市全体で大量配置した場合のコストを意識できるUIにする。

---

# 24. Asset Compiler連携

既存の `metroplex_asset_compiler` をAsset Builderから直接呼び出せるようにする。

UI：

```text
Build Asset
Build & Validate
Build & Launch Metroplex
```

内部的には、

```text
Asset Builder
      ↓
source project
      ↓
metroplex_asset_compiler
      ↓
.masset
```

という責務分離を維持する。

Asset Builder自身がRuntime binary formatを独自実装しない。

---

# 25. Metroplex Preview

可能であれば、

```text
Build & Preview
```

を実装する。

AssetをBuildした後、Metroplex Runtime rendererを使用したPreview Sceneへロードする。

Preview Scene：

* Ground
* Road
* Railway
* Platform
* Generic Buildings
* Human scale reference
* Vehicle scale reference

これにより実際の都市内でのサイズ感を確認できる。

---

# 26. Undo / Redo

編集操作はCommand単位でUndo/Redo可能とする。

最低限：

```text
Ctrl+Z
Ctrl+Y
```

対象：

* Transform
* Mesh Editing
* Material Assignment
* Paint
* Metadata
* Attachment Point
* Collision

---

# 27. Autosave / Recovery

編集中ProjectについてAutosaveを行う。

異常終了時にはRecovery Projectを提示する。

Runtime Assetではなく編集ProjectをRecovery対象とする。

---

# 28. Project Directory

推奨構成：

```text
assets_source/
└── buildings/
    └── office_001/
        ├── office_001.massetproj
        ├── model.glb
        │
        ├── textures/
        │   ├── basecolor.png
        │   ├── normal.png
        │   └── emission.png
        │
        └── preview.png
```

Build後：

```text
assets/
└── buildings/
    └── office_001.masset
```

Compiled AssetはGit管理対象外としてよい。

---

# 29. Asset Browser

ローカルAssetを一覧表示する。

検索：

```text
Name
Type
Tag
Author
UUID
```

Filter：

```text
Building
Vehicle
Station
Prop
Infrastructure
```

Thumbnailを自動生成する。

---

# 30. Station Builderとの境界

**Asset Builderは駅そのものを都市上に建設するツールではない。**

Asset Builder：

```text
ホーム
屋根
柱
階段
エレベーター
改札
駅舎
駅ビル
看板
```

を制作する。

Station Builder：

```text
2面2線
2面4線
島式
頭端式
地下駅
高架駅
複層駅
駅ビル
```

等をMetroplexの実際のRail Network上で組み合わせる。

したがって、

> **Asset Builder = 部品を作る**

> **Station Builder = 部品から駅を作る**

という責務分離とする。

---

# 31. Road Builderとの境界

Road BuilderはCorridor/交通インフラのゲーム内Definitionを編集する。

Asset Builderは、

* 信号機
* 街灯
* ガードレール
* 標識
* 防音壁
* 橋脚

等の**見た目の構成部品**を制作する。

道路Network Geometryや交通ルール自体はAsset Builderの責務外とする。

---

# 32. 技術構成

推奨：

```text
MetroplexAssetBuilder.exe

C++20 Core
├─ Asset Data
├─ Serialization
├─ Geometry
├─ Material
├─ Validation
└─ Compiler Interface

Editor
├─ WebView2 UI
└─ Native DX12 Viewport

Shared
└─ Metroplex Rendering / Asset definitions
```

UIはHTML/CSS/JavaScriptを使用可能とする。

3D Viewport、Picking、Geometry処理、Asset処理等はNative側で行う。

Web UIとNative側は明確なAPI境界を設ける。

---

# 33. 製品MVP

最初からBlender代替を作らない。

ここでいう製品MVPは長期のv0.1であり、Screenshot BuildのPhase 1とは別のmilestoneである。
Phase 1の完了条件は本書0章を参照する。

**Asset Builder v0.1**では以下だけを完成させる。

1. Project作成・保存・読込
2. Box / Plane / Cylinder生成
3. Move / Rotate / Scale
4. Hierarchy
5. Material作成・割当
6. Base Color / Metallic / Roughness / Emission
7. Face単位Material Paint
8. Duplicate / Array
9. GLB Import
10. Asset Type / Metadata
11. Attachment Point
12. Box Collision
13. Validation
14. `.masset` Build
15. Thumbnail生成
16. Metroplex Runtime相当Preview

これだけで、

**簡単な建物・駅部品・Props・単純な車両**

をAsset Builder単体で制作可能にする。

---

# 34. v0.2以降

v0.2：

* Extrude
* Inset
* Texture Paint
* Advanced Collision
* LOD
* Vehicle専用Editor
* Dynamic Display

v0.3：

* Procedural Facade
* Window Generator
* Balcony Generator
* Roof Generator
* Automatic LOD
* Asset Template

将来：

* Workshop連携
* Asset Package
* Dependency Management
* Community Asset
* Batch Processing
* Procedural Building Kit

---

# 35. 非目標

Asset Builderでは以下を当面実装しない。

* Blender級のMesh Modeling
* Sculpting
* Character Modeling
* Character Animation制作
* 高度なUV Editor
* 本格的なRigging / Animation Timeline
