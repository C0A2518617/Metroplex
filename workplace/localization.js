(() => {
  'use strict';

  const STORAGE_KEY = 'metroplex.ui.locale';
  const DEFAULT_LOCALE = 'ja-JP';
  const SUPPORTED = new Set(['ja-JP', 'en-US']);

  // Japanese remains the source language of the current Web UI. Keeping the
  // source phrase beside its translation lets legacy UI handlers recover the
  // semantic value even after the visible label has changed.
  const english = new Map(Object.entries({
    '美観優先：材質・反射・間接光・大気。RT/PT/FG不使用。GPU負荷増。':'Beauty first: materials, reflections, indirect light and atmosphere. No RT/PT/FG. Higher GPU cost.',
    'フィルム効果':'Film effects',
    'Cinematic専用：カメラブラー・微粒子・色収差。被写界深度はPhotoで調整。':'Cinematic only: camera motion blur, grain and chromatic aberration. Adjust depth of field in Photo.',
    '自前の発電能力':'Local generation capacity',
    '外部契約の供給能力':'External generation capacity',
    '自前の実発電量':'Local dispatched generation',
    '外部からの実受電量':'Imported power',
    '電力設備・送電線':'Power equipment and lines',
    '上水設備・管路':'Water equipment and pipes',
    '下水設備・管路':'Sewage equipment and pipes',
    'ごみ施設':'Waste facilities',
    '公園・広場':'Parks and plazas',
    '外部供給の契約料':'External utility contract',
    '直近会計のインフラ総費用':'Last accounted utility total',
    'インフラ診断':'Infrastructure diagnostics',
    'インフラ診断・問題箇所へ':'Infrastructure diagnostics / locate',
    '自前発電・外部受電':'Local generation and imports',
    'インフラ費用':'Infrastructure costs',
    '診断を取得中…':'Loading diagnostics…',
    '設備費は現在設備の月額、総費用は直近会計です。総費用には共通配給費も含むため、設備費の合計とは異なります。':'Equipment costs reflect current monthly charges; the total is from the last accounting period and also includes common distribution costs.',
    '電力需給':'Power supply and demand',
    '電力単位':'Power units',
    '供給可能な発電能力（外部含む）':'Available generation (incl. imports)',
    '実発電・受電量':'Dispatched generation / imports',
    '電力消費（到達分）':'Delivered power consumption',
    '電力需要':'Power demand',
    '電力不足':'Unserved power',
    '未使用の発電能力':'Unused generation capacity',
    '電力需要の内訳':'Power demand breakdown',
    '住宅の電力需要':'Residential power demand',
    '商業・オフィスの電力需要':'Services / office power demand',
    '工業の電力需要':'Industrial power demand',
    '上水需給':'Water supply and demand',
    '水量単位':'Water units',
    '給水可能量':'Available water supply',
    '水消費（到達分）':'Delivered water consumption',
    '水需要':'Water demand',
    '給水不足':'Unmet water demand',
    '取水能力':'Raw water source capacity',
    '浄水能力':'Water treatment capacity',
    '下水処理':'Sewage treatment',
    '下水発生量':'Sewage generated',
    '下水回収量':'Sewage collected',
    '下水処理量':'Sewage treated',
    '未処理の下水（未回収含む）':'Unhandled sewage (incl. uncollected)',
    '下水回収能力':'Sewage collection capacity',
    '下水処理能力':'Sewage treatment capacity',
    'ごみ処理':'Solid waste',
    '人相当':'Resident-equivalents',
    'ごみ発生量（人口換算）':'Waste generated (population equivalent)',
    'ごみ処理能力':'Waste processing capacity',
    '処理できるごみ量':'Waste handled by capacity model',
    'ごみ処理不足':'Unprocessed waste',
    '埋立施設の処理能力':'Landfill processing capacity',
    '焼却施設の処理能力':'Incinerator processing capacity',
    'インフラ充足率':'Utility service fulfillment',
    '電力充足率':'Power fulfillment',
    '上水充足率':'Water fulfillment',
    '下水処理率':'Sewage fulfillment',
    'ごみ処理充足率':'Waste fulfillment',
    '送電線・水道管の負荷':'Transmission and pipe load',
    '最大送電線使用率':'Peak power line utilization',
    '最大水道管使用率':'Peak water pipe utilization',
    '供給不足の影響人口':'Population with supply shortfall',
    '電力不足の影響人口':'Population with power shortfall',
    '給水不足の影響人口':'Population with water shortfall',
    '月ごとの時点値です（月間合計ではありません）。電力・水量はゲーム内単位で、MW・m³ではありません。発電能力と実発電・受電量には外部供給を含みます。':'Monthly snapshots, not monthly totals. Power and water use game units, not MW or cubic metres. Generation capacity and dispatch include external imports.',
    'ごみは人口換算の処理能力モデルです。処理量は能力から算出し、収集車の実績・埋立残量・累積ごみ量を表すものではありません。':'Waste uses a resident-equivalent capacity model. Handled waste is calculated from capacity, not measured truck collections, landfill space remaining or accumulated waste.',
    '効果音をテスト':'Test sound effect',
    '実際に読み込める形式はOBJです。GLB / glTF / FBXのインポートは未対応です。':'Only OBJ import is supported. GLB / glTF / FBX import is not implemented.',
    '公開済みアセットの配置は都市セーブに保存されます。装飾用で、人口・雇用・公共サービスは発生しません。別PCでは同じ公開済みアセットも必要です。':'Published asset placements are saved with the city. They are decorative: no population, jobs or services. The same published assets are required on another PC.',
    'Zoning density limit':'Zoning density limit',
    '需要はありますが、この用途の未建設区画がありません。道路沿いのゾーン追加を検討してください。':'Demand exists, but there are no unbuilt parcels for this use. Consider zoning more land along roads.',
    'この道路は撤去済みです。最新の交通レポートを確認してください。':'This road no longer exists. Open the latest traffic report.',
    '都市中心へ戻る':'Return to City Center',
    '今月の進行':'Current month progress',
    'グラフの表示方法':'Chart transformation',
    '実数・元の値':'Original values',
    '前月比成長率':'Monthly growth',
    '前月比の年率換算':'Annualized monthly growth',
    '前年同月比成長率':'Year-over-year growth',
    '元の値':'Original value',
    '前月比を12か月複利換算。予測でも前年同月比でもありません。':'Monthly growth compounded over 12 months. Not a forecast or year-over-year growth.',
    '前年の同じ月との増減率。13か月以上の履歴が必要です。':'Change from the same month last year. Requires at least 13 months of history.',
    '前月の値に対する増減率。指標の規模を揃えて比較できます。':'Change relative to the previous month. Compare trends across different-sized series.',
    '比較元が0以下・当月が負・履歴不足の場合は「—」。元が％の指標も相対変化率です。':'Shown as — for nonpositive baselines, negative current values or missing history. Percentage indicators also use relative growth.',
    '成長率を計算できる履歴がありません。表示期間・比較元の値を確認してください。':'No calculable growth in this period. Check the date range and baseline values.',
    'Props・街の装飾':'Props',
    '撮影色調・被写界深度（注視点に近い駅へピント）':'Photo colour grade and depth of field (focus on the station nearest the camera target)',
    'カーソルへピント・Shift＋クリックで撮影設定':'Focus at cursor · Shift + click for photo settings',
    '前方の詳細描画を4倍に拡張（GPU負荷増）':'4× forward detail distance (higher GPU cost)',
    '都市サービス状態':'City Services', '都市フィード':'City Feed', '都市フィード · 最新情報':'City Feed · Latest',
    '記事一覧 · このプレイの記録':'Article archive · this session',
    '都市アドバイザー':'City Advisor', '都市プログラム':'City Programs', 'Cityで解放':'Unlocks at City', '挑戦中':'Active', '達成':'Complete', '未解放':'Locked',
    '3か月':'3 months', '報酬':'Reward', '沿線黒字化':'Profitable Rail Corridor', '生活圏再生':'Livable Districts', '交通再編':'Moving City',
    '鉄道利用500人/時以上と健全財政を3か月維持':'Maintain 500+ rail riders/hour and healthy finances for 3 months',
    '生活サービス圏80%以上と健全財政を3か月維持':'Maintain 80%+ service coverage and healthy finances for 3 months',
    '最大道路混雑70%以下と健全財政を3か月維持':'Keep peak road congestion at or below 70% with healthy finances for 3 months',
    '地域需要 +5%':'Regional demand +5%', '建設費 -8%':'Construction cost -8%', '域外輸送力 +8%':'Export capacity +8%',
    '都市俯瞰':'City Overview', '都市俯瞰モード — クリックで戻る':'City overview — click to return',
    '都市の変化はまだありません':'No city updates yet', '情報ビュー':'Info Views', 'すべて':'All',
    '緊急':'Critical', '重要':'Important', '日常':'Routine', 'アドバイザー':'Advisor', '詳細を見る':'View Details',
    'チュートリアル':'Tutorial', 'スキップ':'Skip', '一時停止':'Pause', '再生':'Play', '早送り':'Fast Forward',
    'クレジット':'Credits', 'クレジット・サポート':'Credits & Support', 'クレジットとサポート':'Credits and Support',
    '制作・素材・依存関係 / CREDITS & LICENSES':'CREDITS & LICENSES',
    'ゲーム・エンジン':'Game & Engine', 'UIアイコン':'UI Icons', '音響':'Audio', 'バージョン':'Version', 'ビルド':'Build',
    '不具合を報告する / SUPPORT':'REPORT A PROBLEM / SUPPORT',
    '診断フォルダーを開く':'Open Diagnostics Folder', '診断概要をコピー':'Copy Diagnostic Summary',
    'サポートガイド':'Support Guide', '診断情報は自動送信されません。':'Diagnostics are never uploaded automatically.',
    '診断フォルダーを開きました。':'Opened the diagnostics folder.', '診断フォルダーを開けませんでした。':'Could not open the diagnostics folder.',
    'サポートガイドを開きました。':'Opened the support guide.', 'SUPPORT.mdを開けませんでした。':'Could not open SUPPORT.md.',
    '診断概要をクリップボードへコピーしました。':'Copied the diagnostic summary to the clipboard.', '診断概要をコピーできませんでした。':'Could not copy the diagnostic summary.',
    '再現手順、診断概要、metroplex.log を添えると調査が早くなります。ログやセーブ名にはWindowsユーザー名や都市名が含まれる場合があるため、共有前に内容を確認してください。ファイルは自動送信されません。':'Include reproduction steps, the diagnostic summary, and metroplex.log to speed up investigation. Logs and save names can contain your Windows user name or city names; review them before sharing. Files are never uploaded automatically.',
    '詳細な著作権表示と素材由来は、配布物の THIRD_PARTY_NOTICES.txt、licenses/、Audio-Provenance.txt に収録しています。':'Copyright, license, and asset provenance details are included in THIRD_PARTY_NOTICES.txt, licenses/, and Audio-Provenance.txt.',
    '停止（0キー）':'Stop (Key 0)', '停止 · 0キー':'Stop · Key 0',
    '1倍速（1キー）':'1x Speed (Key 1)', '1倍速 · 1キー':'1x Speed · Key 1',
    '2倍速（2キー）':'2x Speed (Key 2)', '2倍速 · 2キー':'2x Speed · Key 2',
    '10倍速（3キー）':'10x Speed (Key 3)', '10倍速 · 3キー':'10x Speed · Key 3',
    '実車 前面展望':'Actual Train Cab View', 'Vで戻る':'Press V to Return',
    '実車の前面展望':'Actual Train Cab View', '実車の前面展望 (V)':'Actual Train Cab View (V)',
    '列車の前面展望へ切り替え':'Switch to Train Cab View',
    '列車の前面展望（速度変更ではありません） (V)':'Train Cab View — not a speed control (V)',
    '前面展望 · 速度変更ではありません':'Cab View · Not a Speed Control',
    '朝':'Morning', '昼':'Day', '夕方':'Evening', '夜':'Night', '気温':'Temperature', '人口':'Population',
    '資金':'Cash', '収支':'Balance', '住宅':'Residential', '商業':'Commercial', '工業':'Industrial', 'オフィス':'Office',
    '道路':'Roads', 'ゾーニング':'Zoning', '地形編集':'Terrain', '建築':'Buildings', '交通':'Transport',
    '選択対象の詳細':'Selection Details', '詳細を閉じる':'Close Details',
    'チュートリアルを閉じる':'Close Tutorial',
    '関連する情報ビューを開く':'Open Related Info View', '周辺を情報ビューで確認':'View Area in Info View',
    '分析':'Analysis', '標準':'Normal',
    '分析表示に切り替える':'Switch to Analysis View', '標準表示に切り替える':'Switch to Normal View',
    '良好':'Good', '問題はありません':'No Issues Detected',
    '現在の利用状況と接続状態は良好です。':'Current use and connections are healthy.',
    '識別情報':'Identifiers',
    '建物':'Building', '区画':'Parcel', '道路区間':'Road segment', '鉄道駅':'Rail station',
    '鉄道車庫':'Rail depot', '公共施設':'Civic Facility', 'インフラ施設':'Utility Facility',
    'インフラ接続点':'Utility Node', 'インフラ網':'Utility network', '上水網の接続点':'Water network node',
    '浄水場':'Water plant', '下水処理場':'Sewage treatment plant', '発電所':'Power plant', '自治体':'Municipality',
    'ライフサイクル':'Lifecycle', '階数':'Floors', '床面積':'Floor area',
    '居住者':'Residential', '雇用':'Employment', '状態':'Condition', '課税標準':'Tax base',
    '築年数':'Age', '道路接続':'Road access', 'インフラ供給':'Utility service',
    '到達性':'Accessibility', '土地価格':'Land value', '面積':'Area',
    '地形適性':'Terrain suitability', '水面除外':'Water exclusion', '道路ID':'Road',
    '道路種別':'Profile', '延長':'Length', '容量':'Capacity', '旅客交通量':'Passenger flow',
    '貨物交通量':'Freight flow', '交通量 / 容量':'Volume / capacity', 'ホーム数':'Platforms',
    '駅アクセス':'Access', '毎時利用者':'Usage / hour', '待機旅客':'Waiting passengers',
    '路線数':'Services', '収容編成数':'Trainset capacity', '利用可能編成':'Available trainsets',
    '割当路線':'Assigned services', '有効':'Enabled', '供給 / 未充足':'Delivered / unmet',
    'カバー率':'Coverage', '上水供給':'Water service', '下水処理':'Sewage treatment',
    '電力供給':'Power service', '建物数':'Buildings', '空室率':'Vacancy',
    '開発活動':'Development activity', 'はい':'Yes', 'いいえ':'No',
    '消防':'Fire', '警察':'Police', '医療':'Healthcare', '教育':'Education',
    'ローカル':'Local', 'コレクター':'Collector', '幹線道路':'Arterial', '高速道路':'Highway',
    '建物の存続性が低下しています':'Building viability is falling',
    '入居率または建物状態が低下しています':'Low occupancy or poor condition',
    '交通アクセスや公共サービスを改善するか、再開発を待ってください':'Improve access and services, or allow redevelopment',
    '開発が制約されています':'Development is constrained',
    'インフラ供給が開発基準を下回っています':'Utility service is below the development threshold',
    'インフラの到達範囲または供給能力を拡張してください':'Expand utility coverage or capacity',
    '入居需要が弱い状態です':'Occupancy demand is weak',
    '交通アクセスが不足しています':'The parcel has poor transport accessibility',
    '道路または鉄道への接続を改善してください':'Connect the parcel to roads or rail',
    '区画を開発できません':'Parcel cannot develop', '利用可能な道路接道がありません':'No usable road frontage',
    '区画沿いに道路を建設してください':'Build a road along the parcel',
    '区画の大部分が水面です':'Too much of the parcel is water', '別の場所を選んでください':'Choose another site',
    '道路が混雑しています':'Road is congested', '交通需要が実用容量を超えています':'Traffic demand exceeds practical capacity',
    '道路容量を増やすか別経路を用意してください':'Add capacity or provide an alternate route',
    '駅が容量を超えています':'Station is over capacity',
    '待機旅客がホーム処理能力を超えています':'Waiting passengers exceed platform throughput',
    '運行頻度または駅容量を増やしてください':'Increase service frequency or station capacity',
    '交通量・混雑':'Traffic / Congestion', '貨物流動':'Freight Flow', '経済活動':'Economic Activity',
    '生活インフラ':'Utilities', '教育':'Education', '地区':'Districts', '撤去':'Demolish', '予算':'Budget',
    'クリックして情報ビューを表示':'Click to open the relevant info view',
    'グラフ':'Statistics', '路線図':'Routes', 'マップ':'Map', '建設':'Construction', '建設補助':'Construction Aids',
    '難易度':'Difficulty', '集落マイルストーン達成後に利用できます':'Unlocks after the Settlement milestone',
    'アクティビティ':'Activities', 'ランドマーク':'Landmarks', '公共安全':'Public Safety', '特殊建設':'Special Buildings',
    '追加アセットまとめ':'Additional Assets', '鉄道':'Rail', 'バス':'Bus', '警察':'Police', '消防':'Fire',
    '医療':'Healthcare', '電気':'Electricity', '上水':'Water', '下水':'Sewage', 'ゴミ':'Waste',
    '教育施設':'Education Facilities', '行政地区':'Administrative District', '用途ゾーン':'Land-use Zone',
    '単体撤去':'Single Demolition', '範囲撤去':'Area Demolition', '道路のみ':'Roads Only', '建物のみ':'Buildings Only',
    '全撤去':'Remove All', 'ネットワークのみ':'Networks Only', '単体':'Single', '範囲':'Area', '建物':'Building',
    '自然':'Nature', 'その他':'Other', '施設':'Facility', '産業':'Industry', '線路':'Track', '電線':'Power Line',
    '車線':'Lane', '交差点':'Intersection', '歩道':'Sidewalk', 'インフラ':'Infrastructure',

    '自由':'Unzoned', '低密度':'Low Density', '中密度':'Medium Density', '高密度':'High Density',
    '低密度複合':'Low-density Mixed Use', '超高密度':'Very High Density',
    'ゾーン開発':'Zone Development', '開発状況':'Development Status',
    '判定待ち':'Waiting for evaluation', 'ゾーンと道路沿い敷地を確認しています。':'Checking zones and roadside parcels.',
    'ゾーンがありません':'No zones', '道路に接していません':'No road frontage', '建築可能な敷地を作れません':'No buildable parcel can be formed',
    '開発判定中':'Evaluating development', '建設保留':'Development blocked', '開発圧力':'Development Pressure',
    '現在の開発圧力':'Current Development Pressure', '用途別の開発圧力 0–100。クリックで要因を表示':'Development pressure by use, 0–100. Click for factors.',
    '開発圧力不足':'Insufficient demand', '道路アクセス不足':'Insufficient road access', '接道不足':'Insufficient frontage',
    '電力・上下水不足':'Insufficient power/water/sewage', '地価不足':'Insufficient land value',
    'ゾーン用途の不一致':'Zoning mismatch', '用途不一致':'Use mismatch', '敷地面積不足':'Parcel too small',
    '貨物アクセス不足':'Insufficient freight access', '建設件数の上限':'Construction limit reached',
    '空室率':'Vacancy Rate', '接道':'Frontage', '敷地面積':'Parcel Area', '建設基準':'Development Threshold',

    '2車線':'Two-lane Road', '2車線 歩道':'Two-lane Road with Sidewalks', '4車線':'Four-lane Road',
    '砂利道':'Gravel Road', '一方通行':'One-way Road', '4車線 中央分離':'Four-lane Divided Road',
    '6車線':'Six-lane Road', 'バスレーン':'Bus Lane', '6車線 中央分離':'Six-lane Divided Road',
    '8車線':'Eight-lane Road', '高速道路':'Highway', 'ランプ':'Ramp', 'ジャンクション':'Interchange',
    '駐車場':'Parking', '路上駐車':'On-street Parking', '平面駐車場':'Surface Parking',
    '立体駐車場':'Parking Garage', '地下駐車場':'Underground Parking', 'Road Builderを開く':'Open Road Builder',
    '直線':'Straight', 'シンプルカーブ':'Simple Curve', '道路グリッド（3クリック）':'Road Grid (3 clicks)',
    'スナップ全体':'Master Snap', '道路ノード':'Road Nodes', '道路中心線':'Road Centerline', '直角':'Right Angle',
    '角度ガイド':'Angle Guide', '長さ':'Length', '座標グリッドへ吸着':'Snap to Coordinate Grid', '並行':'Parallel',
    '最大奥行':'Maximum Depth', 'ブラシ範囲':'Brush Radius', '位置スナップ':'Position Snap',
    '角度スナップ':'Angle Snap', '回転':'Rotate', 'スナップ':'Snap', '曲面':'Curve',
    'スナップ（線路端・駅番線）':'Snap (track ends/platform tracks)', '自動接続（2クリック）':'Auto-connect (2 clicks)',
    'Anarchy':'Anarchy', 'Anarchy · 配置制約を無視':'Anarchy · Ignore Placement Rules',
    '都市を読み込む':'Load City', '通常保存':'Normal Save',
    'オートセーブ':'Autosave', 'オートセーブ（最新）':'Autosave (Latest)',
    '都市名を検索':'Search City Name', 'セーブデータを検索':'Search Saved Cities',
    '保存種別で絞り込み':'Filter by Save Type', 'セーブデータの並べ替え':'Sort Saved Cities',
    'すべての保存':'All Saves', '更新日時：新しい順':'Modified: Newest',
    '更新日時：古い順':'Modified: Oldest', '人口：多い順':'Population: High to Low',
    '人口：少ない順':'Population: Low to High', '都市名順':'City Name',
    'このセーブデータを削除しますか？':'Delete this save?',
    '削除したデータは元に戻せません。':'Deleted save data cannot be recovered.',
    '削除する':'Delete', 'オートセーブ間隔を短くする':'Shorten Autosave Interval',
    'オートセーブ間隔を長くする':'Lengthen Autosave Interval',
    '無効／1／2／5／10／15／30／60分':'Off / 1 / 2 / 5 / 10 / 15 / 30 / 60 min',
    '利用可能':'Available', 'データなし':'No Data', 'バックアップ':'Backup',
    '旧セーブ（新方式へ移行）':'Legacy Save (Migrate on Load)',
    '読み込み':'Load', '読み込むと、現在の未保存の変更は失われます。':'Loading discards current unsaved changes.',
    '手動カーブ（始点→通過点→終点）':'Manual curve (start → control → end)',
    '盛る':'Raise', '削る':'Lower', '平坦化':'Level', '滑らか':'Smooth', '勾配':'Slope',

    '公園':'Park', '市民会館':'Civic Hall', '図書館':'Library', 'スポーツ施設':'Sports Facility',
    'タワー':'Tower', 'スタジアム':'Stadium', '博物館':'Museum', '交番':'Police Box', '警察署':'Police Station',
    '消防署':'Fire Station', '総合病院':'General Hospital', '小学校':'Elementary School', '中学校':'Middle School',
    '高校':'High School', '大学':'University', '石油発電所':'Oil Power Plant', '給水塔':'Water Tower',
    '下水処理場':'Sewage Treatment Plant', '焼却場':'Incinerator', '空港':'Airport', '港湾':'Harbor',
    '大学病院':'University Hospital', 'アセット一覧':'Asset List', '名前で検索':'Search by Name',
    '高圧電線':'High-voltage Line', '配電線':'Distribution Line', '変電所':'Substation', '火力発電所':'Thermal Power Plant',
    '風力発電所':'Wind Turbine', '太陽光発電所':'Solar Farm', '原子力発電所':'Nuclear Power Plant',
    '上水道管':'Water Pipe', '浄水場':'Water Treatment Plant', 'ポンプ場':'Pumping Station',
    '下水道管':'Sewage Pipe', '収集所':'Waste Collection Point', '埋立地':'Landfill',
    'リサイクルセンター':'Recycling Center', '診療所':'Clinic', '救急ヘリポート':'Emergency Heliport',

    '複線':'Double Track', '単線':'Single Track', '高架':'Elevated Track', '地下鉄':'Subway',
    '地上駅':'Ground Station', '高架駅':'Elevated Station', '地下駅':'Underground Station',
    'ローカル駅':'Local Station', '中央駅':'Central Station', '鉄道車庫':'Rail Depot',
    '3両・2面2線。地上・高架・地下は構造ボタンで選択します。':'3 cars, 2 platforms and 2 tracks. Choose surface, elevated or underground with Structure.',
    '10両・2面4線。長い用地が必要です。':'10 cars, 2 platforms and 4 tracks. Requires a long site.',
    '鉄道路線':'Rail Service', '快速路線':'Rapid Service', '停留所':'Stop', 'BRT':'BRT', 'バス車庫':'Bus Depot',
    '路面電車':'Tram', '快速':'Rapid', '急行':'Express', '貨物':'Freight', '各駅停車':'Local',
    '運行中':'Active', '運休中':'Suspended', '未接続':'Disconnected', '車庫未接続':'Depot Disconnected', '準備中':'Coming Soon',
    'この形態の路線はありません。':'There are no routes of this type.', '路線を作成':'Create Route', '路線を確定':'Confirm Route',
    '新しい各駅停車':'New Local Service', '新しい快速':'New Rapid Service',
    '新しい路線':'New Rail Line', '新しい路線（快速）':'New Line (Rapid)',
    '新しい路線を作る':'Create a New Line', '快速路線を作る':'Create a Rapid Line',
    '最初の駅の色付き停車ポイントをクリック':'Click the colored stop point at the first station',
    '路線開業の準備状況':'Route Opening Readiness', '線路':'Track', '2駅':'Two Stations',
    '車両基地':'Depot', '停車駅':'Stops', '開業して運行開始':'Open and Start Service',
    '標準車両1編成を自動配置して運行を開始':'Automatically assign one default trainset and start service',
    '路線は保存できます。運行には線路へ接続した車両基地が必要です':'The route can be saved. Service requires a depot connected to the track.',
    'この路線案を破棄':'Discard Route Draft',
    '最後に選んだ停車駅を戻す':'Remove Last Selected Stop', '選択済み停車ポイント':'Selected Stops',
    '2駅以上を接続した路線を確定':'Connect at least two stations, then confirm the route', '0 停車駅':'0 stops',
    '環状':'Loop', '総延長':'Total Length', '乗車時間目安':'Estimated Travel Time', '駅数':'Stations',
    '運賃':'Fare', '一日利用者':'Daily Riders', '一時間利用者':'Hourly Riders', '運行状態':'Service Status',
    '混雑率':'Congestion', '編集':'Edit', '編成':'Consist', '運休する':'Suspend', '運行開始':'Start Service',
    '列':'Columns', '列車を生成':'Generate Train', '列車を再読込':'Reload Train', '列車を削除':'Remove Train',
    '駅を生成':'Generate Station', '駅を再読込':'Reload Station', '駅を削除':'Remove Station',

    '予算を見る':'View Budget', '交通を見る':'View Transport', '住宅を増やす':'Add Housing',
    '公共交通を強化':'Improve Public Transit', '病院を拡張':'Expand Hospital', '因果関係':'Cause and Effect',
    'この条件に該当する提言はありません。':'No recommendations match these filters.',
    '会計期間収支':'Period Balance', '現在の会計収支':'Current Operating Balance', '実会計値から算出':'Calculated from live accounts',
    '財政':'Finance', '予算・方針':'Budget & Policy', '今月の収支':'This Month',
    '月次経常収支':'Monthly Recurring Balance', '会計期間':'Accounting Period', '進行中':'In Progress',
    '月初資金':'Opening Cash', '現在資金':'Current Cash', '月末予測':'Forecast Closing Cash',
    '今月の開始時点':'Start of This Month', '臨時収支 —':'One-time Net —', '経常収支 —':'Recurring Net —',
    '今月の資金移動':'Cash Movements This Month', '建設費':'Construction',
    '市債発行・借入':'Bond Issues & Borrowing', '準備金移動':'Reserve Transfers',
    '前月実績':'Previous Month Actuals', '経常収支':'Recurring Balance', '資金増減':'Cash Change',
    '月末資金':'Closing Cash', '今月の取引明細':'Transactions This Month', '0件':'0 transactions',
    '今月の臨時取引はありません':'No one-time transactions this month',
    '現在の税率と運営費による月次見込みです。建設費は含みません。':'Monthly forecast under current taxes and operating costs. Construction is excluded.',
    '税収・運営費・定期返済は月末に確定します。建設費、市債、繰上償還は実行時に資金へ反映されます。':'Taxes, operations, and scheduled debt payments post at month end. Construction, bond issues, and early redemption affect cash immediately.',
    '収入':'Revenue', '支出':'Expenses', '歳入':'Revenue', '歳出':'Expenses', '歳入・歳出':'Revenue & Expenses',
    '予算':'Budget', '変更はゲーム側の税収・需要計算へ反映されます。':'Changes affect the game’s tax revenue and demand calculations.',
    '用途別税率':'Tax Rates by Use', '税率':'Tax Rate', '維持費':'Maintenance',
    '維持費の個別設定はまだシミュレーションへ接続されていません。現在の実支出は「予算」タブで確認できます。':'Per-service maintenance controls are not connected yet. Current actual expenses are available in Budget.',
    'ゲーム内会計の最新値を表示します。':'Displays the latest live game accounts.', '現在の会計収支':'Current Operating Balance',
    '債務':'Debt', '債券市場':'Bond Market', '債務残高':'Debt Outstanding', '債務上限 $80.0M':'Debt Limit $80.0M',
    '債務上限':'Debt Ceiling', '債務上限 —':'Debt Ceiling —', '使用 —':'Used —',
    '発行可能額':'Available to Issue', '期間利払い':'Interest per Period', '残存':'Remaining',
    '状態':'Status', '債務 / 年間収入':'Debt / Annual Revenue',
    '発行済み市債なし':'No Bonds Issued', '発行済み市債はありません':'No bonds have been issued',
    '選択銘柄を繰上償還':'Redeem Selected Bond', '選択銘柄を借換':'Refinance Selected Bond',
    '銘柄を選択すると償還・借換えできます。':'Select a bond to redeem or refinance it.',
    '市債は固定利率です。発行額は現金へ入り、利払い・満期償還・繰上償還は実会計へ反映されます。':'Municipal bonds have fixed rates. Proceeds add to cash, while interest, maturity payments, and early redemption flow through the live accounts.',
    '月次負担':'Monthly Cost', '投資家需要':'Investor Demand', '提示金利':'Offered Rate', '格付け要因':'Rating Factors',
    '償還カレンダー':'Maturity Calendar', '新規発行':'New Issue', '市債を発行':'Issue Municipal Bond',
    '発行額':'Issue Amount', '利率':'Rate', '償還':'Repay', '繰上償還':'Early Repayment', '借換':'Refinance',
    '借入・借換・任意返済の操作はまだシミュレーションへ接続されていません。':'Borrowing, refinancing, and discretionary repayment are not connected to the simulation yet.',
    '財政健全度':'Fiscal Health', '財政ストレス':'Fiscal Stress', '投資家構成':'Investor Mix',
    '年金 42% · 銀行 31% · 個人 27%':'Pensions 42% · Banks 31% · Individuals 27%',
    '債務 —':'Debt —', '利息 — / 元金 —':'Interest — / Principal —', '準備金 —':'Reserves —', '収入 — / 支出 —':'Revenue — / Expenses —',
    '収入比 —':'Share of Revenue —', '残高':'Balance', '流動性':'Liquidity', '満期近':'Near Maturity',

    '表示期間':'Time Range', '直近12か月':'Last 12 Months', '直近3年':'Last 3 Years', '直近5年':'Last 5 Years',
    '直近10年':'Last 10 Years', '全履歴':'All History', '全市':'Citywide', '前期間比':'vs Previous Period',
    '表示範囲 —':'Scale —', '比較基準なし':'No Baseline',
    'グラフ上の月をクリックして比較基準を固定':'Click a month in the graph to pin the comparison baseline',
    '人口密度':'Population Density', '人口構成':'Population by Age', '労働市場':'Labor Market', '労働力人口':'Labor Force', '就業者':'Employed',
    '年少人口':'Children', '生産年齢人口':'Working-age Population', '高齢人口':'Senior Population',
    '失業者':'Unemployed', '失業率':'Unemployment Rate', '求人総数':'Total Jobs', '空き求人':'Job Vacancies',
    '住宅供給':'Housing Supply', '住宅容量':'Housing Capacity', '入居戸数':'Occupied Homes', '住宅空室率':'Residential Vacancy',
    '用途別空室率':'Vacancy by Use', '用途別開発圧力':'Development Pressure by Use', '建設保留敷地':'Blocked Parcels',
    '建設活動':'Construction Activity', '月間着工':'Starts This Month',
    '月間完成':'Completions This Month', '建設中':'Under Construction',
    '最大道路混雑率':'Maximum Road Congestion', '鉄道旅客数':'Rail Ridership', '手元資金':'Cash on Hand',
    '会計収支':'Operating Balance', '総人口':'Total Population', '混雑率':'Congestion',
    'ゾーニング':'Zoning', '求人・雇用':'Jobs & Employment', '求人 R':'Jobs R', '求人 C':'Jobs C',
    '求人 I':'Jobs I', '求人 O':'Jobs O', '雇用済 R':'Filled R', '雇用済 C':'Filled C',
    '雇用済 I':'Filled I', '雇用済 O':'Filled O', '住宅 合計':'Residential Total', '住宅 予定':'Residential Planned',
    '住宅 物件':'Residential Properties', '商業 合計':'Commercial Total', '商業 予定':'Commercial Planned',
    '商業 物件':'Commercial Properties', '工業 合計':'Industrial Total', '工業 予定':'Industrial Planned',
    '工業 物件':'Industrial Properties', 'オフィス 合計':'Office Total', 'オフィス 予定':'Office Planned',
    'オフィス 物件':'Office Properties', '交通量':'Traffic', '鉄道利用':'Rail Use', '歳入・歳出':'Revenue & Expenses',
    '都市総生産':'Gross City Product', '地価指数':'Land Value Index', '用途別地価指数':'Land Value by Use',
    '税率政策':'Tax Policy', 'サービス予算':'Service Budgets', '公共サービス予算':'Public Service Budgets',
    '政策成果':'Policy Outcomes', '治安成果':'Public Safety Outcome', '健康成果':'Health Outcome',
    '人的資本':'Human Capital', '消防サービス':'Fire Service', '警察サービス':'Police Service',
    '実効':'Effective', '実効 —':'Effective —',
    '決定値は保存され、実効値が毎月50%ずつ追従します。税収・需要への影響は実効値から計算されます。':'Targets are saved; effective values move 50% toward them each month. Revenue and demand use the effective values.',
    '変更すると、いつ・何が変わる?':'What changes, and when?',
    '決定値 → 実効値 → 次回会計 → 税収と需要、の順に反映します。':'The target flows to the effective value, next settlement, then revenue and demand.',
    '変更せず現在値を観察しても構いません。':'You may keep the current value and observe it.',
    '決定値 → 実効値 → 次回会計 → 能力・運営費・市民結果、の順に反映します。':'The target flows to the effective value, next settlement, then capacity, operating cost, and citizen outcomes.',
    '供給不足では、予算と施設容量の低い方が上限になります。':'During a shortage, the lower of funding and facility capacity sets the limit.',
    '利用料・給付の結果':'Fees and Benefits Results',
    '次回会計で収入、支出、受診控えへ反映します。':'Revenue, expense, and avoided visits update at the next settlement.',
    '変更しない選択もできます。受診控えは所得層ごとに異なります。':'You may leave these unchanged. Avoided visits differ by income tier.',
    '実効予算が施設の処理能力と運営費へ反映されます。変更直後は移行中としてAdvisorが追跡します。':'Effective budgets control facility capacity and operating cost. The Advisor tracks changes while they phase in.',
    '利用料・給付':'Fees & Benefits', '医療利用料収入':'Healthcare Fee Revenue',
    '生活支援支出':'Household Support Expense', '差引':'Net',
    '所得別 医療利用料':'Healthcare Fees by Income', '所得別 生活支援':'Household Support by Income',
    '低所得':'Low Income', '中所得':'Middle Income', '高所得':'High Income',
    '100%は現在の1受診あたり医療費に相当します。高い利用料ほど受診控えが増えます。':'100% equals the current cost per healthcare visit. Higher fees increase deferred care.',
    '市民1人へ毎月支給します。対象人口に比例して支出へ計上されます。':'Paid monthly per resident. Expense scales with the population in each income tier.',
    '利用料収入と給付支出は次の会計更新で反映されます。':'Fee revenue and benefit expense are posted at the next accounting update.',
    '所得階層ごとの人口・受診行動を使って月次収支を計算します。決定値には他の財政政策と同じ反映遅延があります。':'Monthly results use population and healthcare behavior by income. Targets have the same policy delay as other finance settings.',
    '実効 50%':'Effective 50%', '実効 100%':'Effective 100%', '実効 150%':'Effective 150%',
    '実効 $0':'Effective $0',
    '住宅 決定':'Residential Target', '住宅 実効':'Residential Effective', '商業 決定':'Commercial Target',
    '商業 実効':'Commercial Effective', '工業 決定':'Industrial Target', '工業 実効':'Industrial Effective',
    'オフィス 決定':'Office Target', 'オフィス 実効':'Office Effective',
    '住宅税 決定':'Residential Tax · Target', '住宅税 実効':'Residential Tax · Effective',
    '商業税 決定':'Commercial Tax · Target', '商業税 実効':'Commercial Tax · Effective',
    '工業税 決定':'Industrial Tax · Target', '工業税 実効':'Industrial Tax · Effective',
    'オフィス税 決定':'Office Tax · Target', 'オフィス税 実効':'Office Tax · Effective',
    '消防 決定':'Fire Target', '消防 実効':'Fire Effective', '警察 決定':'Police Target', '警察 実効':'Police Effective',
    '医療 決定':'Healthcare Target', '医療 実効':'Healthcare Effective', '教育 決定':'Education Target', '教育 実効':'Education Effective',
    '全用途平均':'All-use Average', '住宅地価':'Residential Land Value', '商業地価':'Commercial Land Value',
    '工業地価':'Industrial Land Value', 'オフィス地価':'Office Land Value',
    '月が進むと履歴を表示します':'History will appear after the city advances a month', '履歴なし':'No history',
    '履歴を蓄積中':'Collecting history', '人口 · 直近12か月':'Population · Last 12 Months',
    '年齢別（未接続）':'Age Groups (not connected)', 'GDP（未接続）':'GDP (not connected)',
    '地価（未接続）':'Land Value (not connected)', '気温（未接続）':'Temperature (not connected)',
    '年齢別人口は未接続':'Age-group population is not connected', 'GDP統計は未接続':'GDP statistics are not connected',
    '地価履歴は未接続':'Land-value history is not connected', '気温シミュレーションは未接続':'Temperature simulation is not connected',
    'シミュレーションと同期中':'Syncing with simulation', 'データ読み込み':'Import Data', 'CSVを読み込む':'Import CSV',
    'カスタムデータ':'Custom Data', '新しいデータを追加':'Add New Data', 'カスタム統計の追加は未接続':'Custom statistics are not connected',
    '名前':'Name', '式':'Formula', '新規Asset':'New Asset', 'ファイル':'File', 'プリセット':'Preset',
    'アクセス':'Access', '公共交通':'Public Transit', '公害':'Pollution', '犯罪':'Crime', '騒音':'Noise', '大気汚染':'Air Pollution', '水質汚染':'Water Pollution',
    '地価':'Land Value', '土地価格':'Land Price', '所得':'Income', '政治':'Politics', '成長':'Growth', '復興':'Recovery',
    '地形':'Terrain', '病院':'Hospital', '同期中':'Syncing',
    '一般':'General', '用途':'Use', '線形':'Linear', '一定':'Constant', '双方向':'Bidirectional',
    '半径':'Radius', '強さ':'Strength', '強い':'Strong', '減衰':'Falloff', '幅':'Width', '奥行':'Depth', '高さ':'Height',
    '方向':'Direction', '速度 (km/h)':'Speed (km/h)', '高架6m':'Elevated 6 m', '地下表示':'Underground View',
    '外壁':'Facade', '屋根':'Roof', '基礎':'Foundation', '色 R':'Color R', '色 G':'Color G', '色 B':'Color B',
    'オブジェクト X':'Object X', 'オブジェクト Y':'Object Y', 'オブジェクト Z':'Object Z',
    '回転 X':'Rotation X', '回転 Y':'Rotation Y', '回転 Z':'Rotation Z', 'Element幅 (m)':'Element Width (m)',
    '選択Element':'Selected Element', '道路名':'Road Name', '街区間隔':'Block Spacing',
    '道路グリッドの街区間隔':'Road-grid Block Spacing', '総幅: —':'Total Width: —', '未コンパイル':'Not Compiled',
    '道路を保存':'Save Road', '車線を追加':'Add Lane', '歩道を追加':'Add Sidewalk', '路肩を追加':'Add Shoulder',
    '中央帯を追加':'Add Median', 'プリセットを選ぶか、My Roadsから編集してください':'Choose a preset or edit one from My Roads',
    'Localから作成':'Create from Local', 'Collectorから作成':'Create from Collector',
    'Arterialから作成':'Create from Arterial', 'Highwayから作成':'Create from Highway',
    '2車線（中央線なし）':'2 lanes (no centerline)', '2車線（白線あり）':'2 lanes (with markings)',
    '4車線（白線あり）':'4 lanes (with markings)', '6車線（白線あり）':'6 lanes (with markings)',
    '8車線（白線あり）':'8 lanes (with markings)', '路面を+6mに設定（床版下は概ね5.5mで、一般道路を跨ぐための標準高さ）':'Set road elevation to +6 m (about 5.5 m clearance, standard for crossing normal roads)',
    '← 移動':'← Move', '移動 →':'Move →', '↶ 戻す':'↶ Undo', '↷ やり直す':'↷ Redo', '取消':'Cancel',
    '運行周期（計画値・折返し含む）':'Operating cycle (planned, including turnaround)',
    '輸送力利用率（利用者 / 毎時輸送力）':'Capacity utilization (riders / hourly capacity)',
    '閉じる':'Close', 'ウィンドウを固定':'Pin Window', 'クリックして改名':'Click to Rename', '街名':'City name',
    '交通路線':'Transit Routes', '鉄道車両':'Rail Vehicles', '交通 · Route 4':'Transport · Route 4',
    '雇用':'Employment', '貨物アクセス':'Freight Access', '電力・上下水':'Power / Water / Sewage',
    '水道ネットワーク':'Water Network', '電力ネットワーク':'Power Network', '建築・公共施設':'Buildings & Public Services',
    '行政区':'Administrative Area', '財政 · 全市':'Finances · Citywide', '鉄道車両':'Rail Vehicles',
    '銘柄':'Bond', '全銘柄 利払い':'All Bonds · Interest', '返済額':'Repayment', '使用 51.5%':'51.5% Used',
    '税収安定':'Stable Tax Revenue', '復興 2032':'Recovery 2032', '次の利払い 2030/11/01 · 特約: BBB+ 割れで +0.5%':'Next payment: 2030/11/01 · Covenant: +0.5% below BBB+',
    '市債利回り 4.2% は警告域':'Municipal bond yield of 4.2% is in the warning range',
    '補正の連発がリスクプレミアムを上げている。医療と交通は投資、減税と維持費カットは逆効果。':'Repeated corrections are raising the risk premium. Invest in healthcare and transport; tax cuts and maintenance cuts are counterproductive.',
    '輸出停滞に加え、通勤時間の悪化が求職圏を狭めている。職業訓練とバス接続が先に効く。':'Stagnant exports and longer commutes are shrinking the labor market. Job training and bus connections will help first.',
    '住宅 · Midtown':'Residential · Midtown', '雇用 · West Industrial':'Employment · West Industrial', '医療 · Central':'Healthcare · Central',
    'Midtown の住宅不足が成長を止めている':'Housing shortages in Midtown are limiting growth',
    'Central Hospital が定員の 118%':'Central Hospital is at 118% capacity', 'Route 4 が容量の 112%':'Route 4 is at 112% capacity',
    'West Industrial への通勤が乗用車に偏っている。車線追加より、バス本数と並行路線の方が効く。':'Commuting to West Industrial relies too heavily on cars. More buses and a parallel route will help more than extra lanes.',
    '価格は前月比 12% 上昇。低〜中密度住宅を Route 4 沿いに足さないと、税収の伸びより転出が先に来る。':'Prices rose 12% month over month. Without more low- and medium-density housing along Route 4, out-migration will outpace revenue growth.',
    '救急待ち 47 分。病床 320 のままだと、近隣の住宅を増やしても病院がボトルネックになる。':'Emergency wait time is 47 minutes. With only 320 beds, the hospital will remain a bottleneck as nearby housing grows.',
    '失業率が 8.4% まで上昇':'Unemployment rose to 8.4%',
    '5年':'5 Years', '10年':'10 Years', '20年':'20 Years', '$0/月':'$0/month',
    '1950/01 · 08:00 · 朝':'1950/01 · 08:00 · Morning', 'オブジェクト 0':'Objects 0',
    '蘇我':'Soga', '蘇我 2026':'Soga 2026', '蘇我 2026 満期':'Soga 2026 Maturity',
    '蘇我 2028':'Soga 2028', '蘇我 2028 満期':'Soga 2028 Maturity',
    '蘇我 2030':'Soga 2030', '蘇我 2030 満期':'Soga 2030 Maturity',
    '例: date, value':'e.g. date, value', '例: population.csv':'e.g. population.csv',
    '例: 子供 / 総人口':'e.g. Children / Total Population', '例: 年少人口比率':'e.g. Child Population Share',

    '一時停止中':'Paused', 'ゲームに戻る':'Return to Game', '設定':'Settings', '保存':'Save', '読み込み':'Load',
    '読み込み（準備中）':'Load (Coming Soon)', 'MOD（準備中）':'Mods (Coming Soon)', '終了':'Exit',
    'デスクトップへ戻る':'Exit to Desktop', 'タイトル画面へ戻る':'Return to Title', 'キャンセル':'Cancel',
    'Metroplex タイトル画面':'Metroplex Title Screen', '都市運営システム':'City Operations System',
    '都市を続ける':'Continue City', '都市を読み込む':'Load City', '新しい都市':'New City',
    'チュートリアルを選ぶ':'Choose a Tutorial',
    '学びたい内容を選択 / SELECT A COURSE':'SELECT A COURSE',
    '3ステップ · 約5分':'3 steps · about 5 min', '7ステップ · 約15分':'7 steps · about 15 min',
    '12ステップ · 約30分 · おすすめ':'12 steps · about 30 min · Recommended',
    '基本操作':'Basic Controls', '都市基盤':'City Foundations', 'はじめての都市':'Your First City',
    'カメラ、道路建設、住宅ゾーニング':'Camera, road construction, and residential zoning',
    '基本操作に加え、電気・上水・下水を整えて最初の住民を迎える':'Learn the basics, connect power, water, and sewage, then welcome your first resident',
    '都市基盤、調査、情報ビュー、財政、公共サービス、鉄道開業まで':'City foundations, inspection, info views, finances, public services, and opening a railway',
    '選んだコース用の新しい都市を作成します。通常の「新しい都市」ではチュートリアルは始まりません。':'Creates a new city for the selected course. A regular New City does not start a tutorial.',
    '保存データ':'Saved Cities', '通常保存':'Normal Save',
    'オートセーブ':'Autosave', '利用可能':'Available', 'データなし':'No Save',
    '読み込むと、現在の未保存の変更は失われます。':'Loading discards unsaved changes in the current city.',
    '保存された都市はありません':'No saved city is available',
    '言語':'Language', '日本語':'Japanese', '英語':'English', '表示言語':'Display Language',
    '言語設定は自動的に保存されます。':'Language preference is saved automatically.',
    '都市生成設定':'World Generation', '都市生成設定 / WORLD GENERATION':'WORLD GENERATION',
    '開始プラン':'Start Plan', '空の都市':'Blank City', '鉄道準備型':'Rail-Ready',
    '空の土地からすべてを建設します。':'Build everything from empty land.',
    '小さな道路、住宅ゾーン、電力・上水・下水と2か所の駅前候補を含みます。通常の資金・経済・解放条件で鉄道を目指します。':'Includes a small road, residential zones, power, water, sewage, and two station-site candidates. Reach rail under the normal economy and unlock rules.',
    '地形プリセット':'Terrain Preset', 'ワールドシード':'World Seed',
    '生成予定の地形プレビュー':'Generated terrain preview',
    '地形を解析中…':'Analyzing terrain…', '開始地点':'Starting location',
    '再生成':'Reroll', '水位':'Water Level',
    '空の都市として開始します。道路、公共設備、ゾーンは引き継がれません。':'Starts a blank city. Roads, public services, and zones are not carried over.',
    '都市を作成':'Create City', '表示・操作・保存':'Display, Controls & Saves',
    '表示・操作・保存 / SYSTEM SETTINGS':'SYSTEM SETTINGS', '戻る':'Back',
    '表示モード':'Display Mode', 'UI密度':'UI Density', 'フルスクリーン':'Fullscreen', 'フルスクリーン —':'Fullscreen —', 'ウィンドウ':'Windowed',
    'グラフィック品質':'Graphics Quality', '垂直同期 / FPS':'Vertical Sync / FPS',
    'パフォーマンス':'Performance', 'パフォーマンス表示':'Performance Overlay', 'FPS表示 OFF':'Show FPS OFF', 'FPS表示 ON':'Show FPS ON',
    'FPSとCPU/GPU時間を保存ボタンの左に表示':'Shows FPS and CPU/GPU time left of Save',
    '実効シミュレーション速度':'Effective simulation speed',
    '10倍速以上（3〜9キー）':'10× or faster (keys 3–9)', '10倍速（3キー）／20〜100倍速（4〜9キー）':'10× (key 3) / 20–100× (keys 4–9)',
    'カメラ移動速度':'Camera Pan Speed', 'ズーム速度':'Zoom Speed', '操作':'Controls',
    'エッジスクロール':'Edge Scrolling', 'エッジスクロール —':'Edge Scrolling —',
    '音声':'Audio', '音声 —':'Audio —', 'オートセーブ間隔':'Autosave Interval', '秒':'sec', '分':'min',
    '変更は即時反映されます。F11でもフルスクリーンを切り替えられます。「保存」で次回起動時にも適用します。':'Changes apply immediately. F11 also toggles fullscreen. Choose Save to keep them for the next launch.',
    '設定を保存しました。':'Settings saved.', '無効':'Off',
    'リセット':'Reset', 'リセットメニューを開く':'Open Reset Menu',
    '保存データの管理 / RESET':'SAVE DATA RESET',
    'ここでは都市のセーブデータだけを削除できます。言語、画面、音量、オートセーブ間隔などの設定は削除されません。':'Only city save data can be deleted here. Language, display, volume, autosave interval, and other settings are preserved.',
    'すべてのセーブデータ':'All Save Data', 'セーブデータをすべて削除':'Delete All Save Data',
    '通常保存、オートセーブ、バックアップを含む全都市が対象です。削除後の復元はできません。':'All cities are included, including manual saves, autosaves, and backups. Deleted data cannot be recovered.',
    '設定へ戻る':'Back to Settings', '確認 1 / 3':'Confirmation 1 of 3',
    'すべてのセーブデータを削除しますか？':'Delete all save data?',
    '通常保存、オートセーブ、バックアップを含む全都市が削除されます。':'Every city, including manual saves, autosaves, and backups, will be deleted.',
    '確認して次へ':'Confirm and Continue',
    'デモ終了':'Demo Complete', '都市運営デモはここまでです':'This concludes the city-management demo',
    '現在の都市を製品版へ引き継ぐか、タイトル画面へ戻れます。':'Continue this city in the full version, or return to the title screen.',
    'タイトルへ戻る':'Return to Title', '製品版で続ける':'Continue in Full Version',

    'アセット':'Assets', 'アセットビルダー · Phase 1':'Asset Builder · Phase 1',
    'アセットビルダーを閉じる':'Close Asset Builder',
    '直方体などを組み合わせ、側面・屋根・底面へ建物テクスチャを割り当てます。プレビュー検証後、変更不能な実行用リビジョンを作成します。':'Combine boxes and other primitives, assign building textures to sides, roofs, and bottoms, validate the preview, then build an immutable runtime revision.',
    '新規建物':'New Building', '最新プロジェクトを開く':'Open Latest Project', 'アセット種別':'Asset Type',
    '駅部品':'Station Part', '小物':'Prop', '車両':'Vehicle', '従来OBJの読み込み':'Import Legacy OBJ', 'OBJパス':'OBJ Path',
    '配置 X':'Position X', '配置 Z':'Position Z', '全体サイズ':'Overall Scale', '地面オフセット':'Ground Offset', '向き°':'Orientation°',
    'オブジェクト':'Object', '+ 直方体':'+ Box', '+ 平面':'+ Plane', '+ 円柱':'+ Cylinder', '複製':'Duplicate', '削除':'Delete',
    'オブジェクト名':'Object Name', '形状':'Shape', '直方体':'Box', '平面':'Plane', '円柱':'Cylinder',
    '位置 XYZ':'Position XYZ', '回転 XYZ':'Rotation XYZ', '寸法 XYZ':'Dimensions XYZ',
    '配列数 XYZ / 間隔 XYZ':'Array Count XYZ / Spacing XYZ', '側面':'Sides', '上面':'Top', '下面':'Bottom',
    '円柱分割数':'Cylinder Segments', 'マテリアル':'Materials', '外壁テクスチャ':'Facade Texture',
    '屋根テクスチャ':'Roof Texture', '基礎テクスチャ':'Foundation Texture', '反射率':'Reflectivity', '粗さ':'Roughness',
    '発光':'Emission', 'テクスチャ実寸(m)':'Texture Size (m)', '透過方式':'Alpha Mode', '不透明':'Opaque',
    'マスク / 切り抜き':'Mask / Cutout', '透過しきい値':'Alpha Cutoff', '両面表示':'Double-sided',
    'プロジェクト未選択':'No Project Selected', 'プレビュー / 検証':'Preview / Validate', 'プロジェクト保存':'Save Project',
    '別名保存':'Save As', '実行用にビルド':'Build Runtime Revision', '完成物を配置':'Place Built Asset',
    '鉄道用プリセット':'Rail Presets', '列車プリセット':'Train Preset', '未生成':'Not Generated', 'プロジェクト':'Projects',
    'ビルド済みリビジョン':'Built Revisions', '名称未設定プロジェクト':'Unnamed Project', '名称未設定':'Unnamed',
    '待機中':'Idle', '準備完了':'Ready', '新規建物を押してください。':'Press New Building first.',

    'カメラ操作':'Camera Controls',
    'WASDまたは中ドラッグで移動し、ホイールでズームしてください。Q/Eはカメラの水平回転です。':'Pan with WASD or middle-drag, then zoom with the mouse wheel. Q/E rotates the camera horizontally.',
    'WASDを押すか、マウスの中ボタンを押したまま動かします。':'Press WASD or hold the middle mouse button and drag.',
    'ホイールを回してズームを変更します。配置中は右ボタンドラッグで建物を自由回転できます。':'Use the wheel to zoom. While placing a building, right-drag freely rotates it.',
    'ホイールを回してズームを変更します。Q/Eを押すとカメラが水平回転します。':'Scroll the wheel to zoom. Press Q/E to rotate the camera horizontally.',
    '道路を建設':'Build a Road', '道路メニューで一般道路を選び、始点と終点をクリックしてください。':'Open Roads, choose a local road, then click its start and end points.',
    '下部の建設メニューから道路を選びます。':'Choose Roads from the construction menu below.',
    '一般道路を選んで2地点をクリックします。プレビューや取消だけでは完了しません。':'Choose a local road and click two points. A preview or cancellation does not complete the step.',
    '住宅ゾーンを指定':'Zone for Homes', 'ゾーニングを開き、道路沿いを住宅ゾーンに指定してください。':'Open Zoning and apply Residential zoning beside a road.',
    'ゾーニングを開いて住宅を選びます。':'Open Zoning and choose Residential.',
    'ゾーンは建設を許可します。実際の着工時期は需要・道路・インフラで決まります。':'Zoning permits development; demand, roads, and utilities determine when construction begins.',
    '電力網':'Electricity', '生活インフラから電力を選び、異なる2地点を送電線で接続してください。':'Open Utilities, select Power, and connect two distinct points with a power line.',
    '生活インフラを開いて電力を選びます。':'Open Utilities and choose Power.',
    '始点と終点をクリックします。送電線の建設に成功すると完了です。':'Click a start and end point. The step completes when the power line is built.',
    '上水道':'Water Supply', '生活インフラで上水を選び、異なる2地点の間に水道管を建設してください。':'Choose Water in Utilities and build a pipe between two distinct points.',
    '生活インフラを開いて上水を選びます。':'Open Utilities and choose Water.',
    '2地点をクリックします。管の接続と供給能力は別々に判定されます。':'Click two points. Network connection and supply capacity are evaluated separately.',
    '下水道':'Sewage', '生活インフラで下水を選び、上水とは別の下水管を接続してください。':'Choose Sewage in Utilities and connect a separate sewage pipe.',
    '生活インフラを開いて下水を選びます。':'Open Utilities and choose Sewage.',
    '2地点をクリックします。下水処理能力は上水供給とは別に必要です。':'Click two points. Sewage capacity is required separately from water supply.',
    'シミュレーション速度':'Simulation Speed',
    '0～9キー、または画面右下の停止・1倍・10倍ボタンで速度を変更してください。':'Use keys 0–9 or the lower-right Stop, 1x, and 10x buttons to change simulation speed.',
    '0は停止、1は1倍、2は2倍、3以降は10～100倍です。':'0 stops; 1 is 1x; 2 is 2x; keys 3–9 range from 10x to 100x.',
    '速度ボタンは画面右下にあります。':'Speed controls are in the lower-right dock.', '現在とは異なる速度を選びます。':'Choose a speed different from the current one.',
    '都市を調査':'Inspect the City', '調査ツールを選び、建物・道路・施設・インフラのいずれかを選択してください。':'Choose Inspect and select a building, road, facility, or utility.',
    '選択・調査':'Select / Inspect', '建設パネルを閉じて選択モードへ戻る':'Close construction and return to Select mode',
    '疑問符の付いた調査ツールを選びます。':'Choose the Inspect tool.', '何もない地面ではなく、既存の対象をクリックして詳細を開きます。':'Click an existing entity, not empty terrain, to open its details.',
    '情報ビューを開き、利用可能な診断オーバーレイを1つ有効にしてください。':'Open Info Views and enable one available diagnostic overlay.',
    '左上の情報ビューボタンを使います。':'Use the Info Views button in the upper left.', '開発、インフラ、交通、地価から確認するのがおすすめです。':'Development, utilities, traffic, and land value are good places to start.',
    '都市財政':'City Finances', '財政画面を開き、収入・経常支出・現金・準備金・債務を確認してください。':'Open Finances and review revenue, operating expenses, cash, reserves, and debt.',
    '財政画面を開いてください。画面内を順番に案内します。':'Open Finances. The tutorial will guide you through each section.',
    '収支、税率、サービス予算、市債を順に確認します。数値を変更する必要はありません。':'Review the balance, tax rates, service budgets, and municipal bonds in order. You do not need to change any values.',
    '予算タブでは、今期の収入と支出、手元資金、準備金を確認できます。次に「税率」を開いてください。':'The Budget tab shows current revenue, expenses, cash, and reserves. Next, open Tax Rates.',
    '黒字なら資金が増え、赤字なら減ります。税率を上げると収入は増えますが、需要に影響します。':'A surplus adds cash and a deficit reduces it. Higher taxes increase revenue but affect demand.',
    '税率タブでは住宅・商業・工業・オフィスの税率を調整できます。次に「維持費」を開いてください。':'The Tax Rates tab adjusts residential, commercial, industrial, and office taxes. Next, open Maintenance.',
    '税率は用途ごとの需要と税収へ反映されます。ここでは確認だけで進められます。':'Tax rates affect demand and revenue for each use. Viewing this tab is enough to continue.',
    '維持費タブのサービス予算は、消防・警察・医療・教育の能力と運営費を調整します。次に「債務」を開いてください。':'Service budgets under Maintenance adjust the capacity and operating cost of fire, police, healthcare, and education. Next, open Debt.',
    '予算を下げると支出は減りますが、施設の処理能力も下がります。到達範囲とは別の指標です。':'Lower budgets reduce expenses and facility capacity. Coverage is a separate measure.',
    '債務タブでは市債の発行、利払い、満期、繰上償還を管理できます。確認できたら財政画面を閉じてください。':'The Debt tab manages municipal bond issuance, interest, maturity, and early repayment. Close Finances when finished.',
    '市債は建設資金を先に得る手段です。返済額と利払いは将来の会計へ反映されます。':'Municipal bonds provide construction cash now. Principal and interest affect future accounts.',
    '下部メニューから財政を選びます。':'Choose Finances from the bottom menu.', '画面を開くだけで完了します。税率や予算を変更する必要はありません。':'Opening the screen completes this step; no tax or budget change is required.',
    '公共サービス':'Public Services', '公共施設を1つ建設してください。到達範囲と処理能力は別の指標です。':'Build one public facility. Coverage and capacity are separate measures.',
    '公共施設を開き、消防・警察・医療・教育から建設可能な施設を選びます。':'Open Public Services and choose an available fire, police, healthcare, or education facility.',
    '範囲内でも、利用者が多すぎると処理能力不足になります。':'Even within coverage, too many users can exceed capacity.',
    '鉄道路線を開設':'Open a Rail Service', '2駅と車両基地を先に配置し、接続口どうしを線路で結んで普通列車の路線を作成してください。':'Place two stations and a depot first, connect their throats with track, then create a local rail service.',
    'まず平坦で長い空き地にローカル駅を2つ配置します。':'First place two Local Stations on long, flat, clear sites.',
    '駅と車庫の接続口を線路で結び、路線作成で駅を順番に選びます。':'Connect the station and depot throats with track, then select stations in order while creating the service.',
    '線路沿いに駅を2つ配置してください。':'Place two stations along the track.', '鉄道網へ接続した車両基地を建設してください。':'Build a depot connected to the rail network.',
    '駅と線路を使い、有効な普通列車の路線を作成してください。':'Use the stations and track to create a valid local rail service.',
    '「駅・車庫」を開き、平坦で長い空き地にローカル駅を2つ配置してください。':'Open Stations & Depot and place two Local Stations on long, flat, clear sites.',
    '駅の両端には線路をつなぐ接続口があります。あとで線路を延ばせる空間を残してください。':'Each station has track throats at both ends. Leave room to extend track later.',
    '続けて「駅・車庫」で鉄道車庫を配置してください。':'Next, place a Rail Depot under Stations & Depot.',
    '車庫の短辺側に線路の接続口があります。駅へ線路を延ばせる空間を残してください。':'The depot throat is on its short side. Leave room to extend track toward a station.',
    '「線路」で複線を選び、駅の接続口どうしと車庫の接続口をクリックして鉄道網へつないでください。':'Choose Double Track under Track, then click the station and depot throats to connect the rail network.',
    '接続口へ近づけるとスナップします。赤いプレビューでは勾配、急カーブ、衝突など表示された理由を確認してください。':'Move near a throat to snap. If the preview is red, check the displayed cause such as grade, tight curve, or collision.',
    '「路線」を開き、「新しい路線を作る」から駅を順番に選んで開業してください。':'Open Services, choose Create a new line, select stations in order, then open the service.',
    '水色の停車ポイントを2駅分選び、「開業して運行開始」で確定します。':'Select the cyan stop points at two stations, then confirm with Open and Start Service.',
    'チュートリアル完了':'Tutorial Complete',
    '基本操作 完了':'Basic Controls Complete',
    'カメラ、道路、ゾーニングの基本操作を完了しました。次は都市基盤でインフラと住民の迎え方を学べます。':'You completed camera, road, and zoning basics. City Foundations teaches utilities and how to welcome residents.',
    'タイトル画面のチュートリアルから、都市基盤またははじめての都市を選べます。':'Choose City Foundations or Your First City from Tutorials on the title screen.',
    '都市基盤 完了':'City Foundations Complete',
    '道路、住宅、電気、上水、下水を整え、最初の住民を迎えました。':'You built roads and homes, connected power, water, and sewage, and welcomed your first resident.',
    '次は情報ビュー、財政、公共サービス、鉄道を含む「はじめての都市」に挑戦できます。':'Next, try Your First City for info views, finances, public services, and rail.',
    '基本操作は完了です。次は雇用、黒字化、交通容量、公共サービスを整えて都市を発展させましょう。':'The basics are complete. Next, develop your city by improving jobs, profitability, transport capacity, and public services.',
    '情報ビューで不足を探し、財政画面で毎月の収支を確認します。':'Use data views to find shortages and check the monthly balance in City Finances.',
    '鉄道は利用者数だけでなく、運行間隔と混雑率も確認すると改善点が見つかります。':'For rail, check headway and crowding as well as ridership to find what to improve.',
    '90°回転 (R)':'Rotate 90° (R)', '駅・車庫を90°回転 (R)':'Rotate station/depot 90° (R)',
    '運行を休止':'Suspend service', '運行開始':'Start service', '運行中':'In service', '運休中':'Suspended'
  }));

  // Exact translations take precedence. These fragments cover composed live
  // readouts without requiring every number/date combination in the catalog.
  const fragments = new Map(Object.entries({
    'チュートリアル ·':'Tutorial ·', '建設可能':'Buildable', '建設不可':'Cannot Build', '費用':'Cost',
    '棟を建設中':' buildings under construction', '棟が完成':' buildings completed', '建設保留：':'Development blocked: ',
    'まず住宅ゾーンが必要':'residential zoning is required first', 'セル':' cells', '区画':' parcels',
    'ゾーン ':'Zones ', ' · 接道 ':' · Frontage ', ' · 敷地 ':' · Parcels ', 'の開発圧力':' development pressure',
    '（基準':' (threshold ', '）· 空室率 ':' ) · Vacancy ', ' · 供給 電力':' · Services Power ',
    '供給 電力':'Services Power ', ' / 上水':' / Water ', ' / 下水':' / Sewage ',
    '電力':'Power', '上水':'Water', '下水':'Sewage', '住宅':'Residential', '商業':'Commercial',
    '工業':'Industrial', 'オフィス':'Office', '空室率':'Vacancy', '開発圧力':'Development Pressure',
    'オブジェクト ':'Objects ', '配置数 ':'Instances ', '頂点 ':'Vertices ', '三角形 ':'Triangles ', 'マテリアル ':'Materials ',
    '駅 ':'Station ', '列車 ':'Train ', '名称未設定':'Unnamed', 'プロジェクト':'Project',
    '始点を選択':'Select start', '通過点を選択':'Select control point', '終点を選択':'Select end',
    '建設準備':'Ready to build', '手動カーブ':'Manual curve', '自動カーブ':'Automatic curve',
    '番線へ単線接続':'Single-track platform approach', '位置待機':'Awaiting position snap', '角度待機':'Awaiting angle snap',
    '1点目: 始点を指定':'Point 1: choose start', '2点目: 幅を指定':'Point 2: choose width', '3点目: 奥行きを指定':'Point 3: choose depth',
    '線路 ·':'Track ·', '状態':'Status', '都市状態':'City status', '需要なし／未整備':'No demand / unavailable',
    '都市の変化':'City Update', '都市':'City', '都市状況を確認してください':'Review city conditions',
    '都市部分を直接操作できます · WebView UI':'Interact directly with the city · WebView UI',
    '勾配が急すぎます':'Slope is too steep', '形状が無効です':'Invalid geometry', '建設できない場所です':'Invalid location',
    '施設の大きさまたは位置が無効です':'Invalid facility footprint', '既存設備と干渉します':'Conflicts with existing infrastructure',
    '既存施設と重なっています':'Overlaps an existing facility', '資金が不足しています':'Insufficient funds',
    '公共施設・インフラ・鉄道施設の敷地にはゾーニングできません':'Public, utility, and railway facility sites cannot be zoned',
    '道路から遠すぎます':'Too far from a road', '線路が短すぎます':'Track is too short', '接続角度が急すぎます':'Connection angle is too sharp',
    '基準辺が短すぎます':'Reference edge is too short', '奥行きが短すぎます':'Grid depth is too short',
    '道路グリッドが大きすぎます':'Road grid is too large', '道路グリッドの形状が無効です':'Invalid road-grid geometry',
    'スナップ':'Snap', '勾配 ':'Grade ', '朝':'Morning', '昼':'Day', '夕方':'Evening', '夜':'Night',
    '収入':'Revenue', '支出':'Expenses', '利息 ':'Interest ', '元金 ':'Principal ', '使用 ':'Used ',
    '総延長 ':'Total length ', ' 路線':' service', '停車駅':'stops', '種別':'Type', '編成数':'Consists',
    '運用数':'In service', '乗降客数':'Passengers', '追加する':'Add', '路線情報':'Route Details',
    '表示範囲':'Scale', '比較基準なし':'No baseline', 'グラフをクリック':'Click graph',
    '比較基準':'Baseline', 'クリックで解除':'Click to clear', '期間外':'Outside range',
    '前月比':'vs previous month', '基準':'Baseline', '基準 ':'Baseline ',
    '基準月':'Baseline month', 'グラフ上の月をクリックして比較':'Click a month on the graph to compare',
    '都市統計':'CITY ANALYTICS'
  }));

  const reverseEnglish = new Map();
  for (const [ja, en] of english) if (!reverseEnglish.has(en)) reverseEnglish.set(en, ja);
  const textSources = new WeakMap();
  const attributeSources = new WeakMap();
  let observer = null;
  let applying = false;
  let preservingSources = false;

  const storedLocale = () => {
    try {
      const value = localStorage.getItem(STORAGE_KEY);
      return SUPPORTED.has(value) ? value : DEFAULT_LOCALE;
    } catch (_) { return DEFAULT_LOCALE; }
  };
  let locale = storedLocale();

  const translateString = (source, targetLocale = locale) => {
    const value = String(source ?? '');
    if (targetLocale === 'ja-JP') return reverseEnglish.get(value) || value;
    const exact = english.get(value);
    if (exact) return exact;
    let translated = value;
    [...fragments.entries()].sort((a, b) => b[0].length - a[0].length)
      .forEach(([ja, en]) => { translated = translated.split(ja).join(en); });
    translated = translated
      .replace(/([0-9,.]+)棟/g, '$1 buildings')
      .replace(/([0-9,.]+)人/g, '$1 people')
      .replace(/([0-9,.]+)駅/g, '$1 stations')
      .replace(/([0-9,.]+)本/g, '$1 roads')
      .replace(/([0-9,.]+)点/g, '$1 points')
      .replace(/([0-9,.]+)セル/g, '$1 cells')
      .replace(/([0-9,.]+)区画/g, '$1 parcels')
      .replace(/\/月/g, '/month');
    return translated;
  };

  const sourceString = value => reverseEnglish.get(String(value ?? '')) || String(value ?? '');

  const translateTextNode = node => {
    if (!node?.nodeValue || !node.parentElement ||
        ['SCRIPT', 'STYLE', 'TEXTAREA'].includes(node.parentElement.tagName)) return;
    let source = textSources.get(node);
    if (source === undefined) {
      source = sourceString(node.nodeValue);
      textSources.set(node, source);
    } else if (!preservingSources && node.nodeValue !== translateString(source) && node.nodeValue !== source) {
      // Application code replaced a previously translated live readout.
      source = sourceString(node.nodeValue);
      textSources.set(node, source);
    }
    const next = translateString(source);
    if (node.nodeValue !== next) node.nodeValue = next;
  };

  const translateAttributes = element => {
    const names = ['title', 'aria-label', 'placeholder'];
    let sources = attributeSources.get(element);
    if (!sources) { sources = new Map(); attributeSources.set(element, sources); }
    names.forEach(name => {
      if (!element.hasAttribute(name)) return;
      const current = element.getAttribute(name) || '';
      let source = sources.get(name);
      if (source === undefined || (!preservingSources && current !== translateString(source) && current !== source)) {
        source = sourceString(current);
        sources.set(name, source);
      }
      const next = translateString(source);
      if (current !== next) element.setAttribute(name, next);
    });
  };

  const translate = (root = document, preserveSource = false) => {
    applying = true;
    const previousPreserving = preservingSources;
    preservingSources = preserveSource;
    const nodes = [];
    if (root.nodeType === Node.TEXT_NODE) nodes.push(root);
    else {
      const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
      while (walker.nextNode()) nodes.push(walker.currentNode);
      if (root.nodeType === Node.ELEMENT_NODE) translateAttributes(root);
      root.querySelectorAll?.('*').forEach(translateAttributes);
    }
    nodes.forEach(translateTextNode);
    document.documentElement.lang = locale;
    preservingSources = previousPreserving;
    applying = false;
  };

  const setLocale = nextLocale => {
    const normalized = SUPPORTED.has(nextLocale) ? nextLocale : DEFAULT_LOCALE;
    if (normalized === locale) { translate(document, true); return; }
    locale = normalized;
    try { localStorage.setItem(STORAGE_KEY, locale); } catch (_) {}
    translate(document, true);
    document.dispatchEvent(new CustomEvent('metroplex:localechange', { detail:{ locale } }));
  };

  const api = {
    get locale() { return locale; },
    supportedLocales: ['ja-JP', 'en-US'],
    setLocale,
    translate,
    text: translateString,
    source: sourceString,
    number: value => Number(value || 0).toLocaleString(locale),
    formatDate: value => new Intl.DateTimeFormat(locale).format(value)
  };
  window.MetroplexI18n = api;

  const start = () => {
    translate(document);
    observer = new MutationObserver(records => {
      if (applying) return;
      records.forEach(record => {
        if (record.type === 'characterData') translateTextNode(record.target);
        record.addedNodes.forEach(node => translate(node));
        if (record.type === 'attributes') translateAttributes(record.target);
      });
    });
    observer.observe(document.documentElement, {
      subtree:true, childList:true, characterData:true, attributes:true,
      attributeFilter:['title', 'aria-label', 'placeholder']
    });
  };
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, { once:true });
  else start();
})();
