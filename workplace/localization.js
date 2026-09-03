(() => {
  'use strict';

  const STORAGE_KEY = 'metroplex.ui.locale';
  const DEFAULT_LOCALE = 'ja-JP';
  const SUPPORTED = new Set(['ja-JP', 'en-US']);

  // Japanese remains the source language of the current Web UI. Keeping the
  // source phrase beside its translation lets legacy UI handlers recover the
  // semantic value even after the visible label has changed.
  const english = new Map(Object.entries({
    '都市サービス状態':'City Services', '都市フィード':'City Feed', '都市フィード · 最新情報':'City Feed · Latest',
    '都市アドバイザー':'City Advisor', '都市俯瞰':'City Overview', '都市俯瞰モード — クリックで戻る':'City overview — click to return',
    '都市の変化はまだありません':'No city updates yet', '情報ビュー':'Info Views', 'すべて':'All',
    '緊急':'Critical', '重要':'Important', '日常':'Routine', 'アドバイザー':'Advisor', '詳細を見る':'View Details',
    'チュートリアル':'Tutorial', 'スキップ':'Skip', '一時停止':'Pause', '再生':'Play', '早送り':'Fast Forward',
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
    '交通量・混雑':'Traffic / Congestion', '貨物流動':'Freight Flow', '経済活動':'Economic Activity',
    '生活インフラ':'Utilities', '教育':'Education', '地区':'Districts', '撤去':'Demolish', '予算':'Budget',
    '地区（開発予定）':'Districts (Planned)', '地区システムはWeb UIへ未接続':'District system is not connected to the Web UI',
    'この交通形態は現在のシミュレーションへ未接続です':'This transport mode is not connected to the simulation yet',
    'クリックして情報ビューを表示':'Click to open the relevant info view',
    'グラフ':'Statistics', '路線図':'Routes', 'マップ':'Map', '建設補助':'Construction Aids',
    'アクティビティ':'Activities', 'ランドマーク':'Landmarks', '公共安全':'Public Safety', '特殊建設':'Special Buildings',
    '追加アセットまとめ':'Additional Assets', '鉄道':'Rail', 'バス':'Bus', '警察':'Police', '消防':'Fire',
    '医療':'Healthcare', '電気':'Electricity', '上水':'Water', '下水':'Sewage', 'ゴミ':'Waste',
    '教育施設':'Education Facilities', '行政地区':'Administrative District', '用途ゾーン':'Land-use Zone',
    '単体撤去':'Single Demolition', '範囲撤去':'Area Demolition', '道路のみ':'Roads Only', '建物のみ':'Buildings Only',
    '全撤去':'Remove All', 'ネットワークのみ':'Networks Only', '単体':'Single', '範囲':'Area', '建物':'Building',
    '自然':'Nature', 'その他':'Other', '施設':'Facility', '産業':'Industry', '線路':'Track', '電線':'Power Line',
    '車線':'Lane', '交差点':'Intersection', '歩道':'Sidewalk', 'インフラ':'Infrastructure',

    '自由':'Unzoned', '低密度':'Low Density', '中密度':'Medium Density', '高密度':'High Density',
    '低密度複合':'Low-density Mixed Use', '観光':'Tourism', '一般工業':'General Industry', '倉庫':'Warehousing',
    '先端産業':'High-tech Industry', '特化':'Specialized', 'ゾーン開発':'Zone Development', '開発状況':'Development Status',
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
    '地上駅':'Ground Station', '高架駅':'Elevated Station', '地下駅':'Underground Station', '鉄道車庫':'Rail Depot',
    '鉄道路線':'Rail Service', '快速路線':'Rapid Service', '停留所':'Stop', 'BRT':'BRT', 'バス車庫':'Bus Depot',
    '路面電車':'Tram', '快速':'Rapid', '急行':'Express', '貨物':'Freight', '各駅停車':'Local',
    '運行中':'Active', '未接続':'Disconnected', '車庫未接続':'Depot Disconnected', '準備中':'Coming Soon',
    'この形態の路線はありません。':'There are no routes of this type.', '路線を作成':'Create Route', '路線を確定':'Confirm Route',
    '新しい各駅停車':'New Local Service', '新しい快速':'New Rapid Service',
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
    '収入':'Revenue', '支出':'Expenses', '歳入':'Revenue', '歳出':'Expenses', '歳入・歳出':'Revenue & Expenses',
    '予算':'Budget', '変更はゲーム側の税収・需要計算へ反映されます。':'Changes affect the game’s tax revenue and demand calculations.',
    '用途別税率':'Tax Rates by Use', '税率':'Tax Rate', '維持費':'Maintenance',
    '維持費の個別設定はまだシミュレーションへ接続されていません。現在の実支出は「予算」タブで確認できます。':'Per-service maintenance controls are not connected yet. Current actual expenses are available in Budget.',
    'ゲーム内会計の最新値を表示します。':'Displays the latest live game accounts.', '現在の会計収支':'Current Operating Balance',
    '債務':'Debt', '債券市場':'Bond Market', '債務残高':'Debt Outstanding', '債務上限 $80.0M':'Debt Limit $80.0M',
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
    '実効予算が施設の処理能力と運営費へ反映されます。変更直後は移行中としてAdvisorが追跡します。':'Effective budgets control facility capacity and operating cost. The Advisor tracks changes while they phase in.',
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
    'アクセス':'Access', '公共交通':'Public Transit', '公害':'Pollution', '犯罪':'Crime', '騒音':'Noise',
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
    '住宅用途の求人。在宅雇用は未実装のため現在は0です':'Residential jobs. Home employment is not implemented, so this is currently zero.',
    '住宅用途の雇用。在宅雇用は未実装のため現在は0です':'Filled residential jobs. Home employment is not implemented, so this is currently zero.',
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
    '保存データ':'Saved Cities', '通常保存':'Normal Save',
    'オートセーブ':'Autosave', '利用可能':'Available', 'データなし':'No Save',
    '読み込むと、現在の未保存の変更は失われます。':'Loading discards unsaved changes in the current city.',
    '保存された都市はありません':'No saved city is available',
    '言語':'Language', '日本語':'Japanese', '英語':'English', '表示言語':'Display Language',
    '言語設定は自動的に保存されます。':'Language preference is saved automatically.',
    '都市生成設定':'World Generation', '都市生成設定 / WORLD GENERATION':'WORLD GENERATION',
    '地形プリセット':'Terrain Preset', 'ワールドシード':'World Seed',
    '再生成':'Reroll', '水位':'Water Level',
    '空の都市として開始します。道路、公共設備、ゾーンは引き継がれません。':'Starts a blank city. Roads, public services, and zones are not carried over.',
    '都市を作成':'Create City', '表示・操作・保存':'Display, Controls & Saves',
    '表示・操作・保存 / SYSTEM SETTINGS':'SYSTEM SETTINGS', '戻る':'Back',
    '表示モード':'Display Mode', 'UI密度':'UI Density', 'フルスクリーン':'Fullscreen', 'フルスクリーン —':'Fullscreen —', 'ウィンドウ':'Windowed',
    'グラフィック品質':'Graphics Quality', '垂直同期 / FPS':'Vertical Sync / FPS',
    'カメラ移動速度':'Camera Pan Speed', 'ズーム速度':'Zoom Speed', '操作':'Controls',
    'エッジスクロール':'Edge Scrolling', 'エッジスクロール —':'Edge Scrolling —',
    '音声':'Audio', '音声 —':'Audio —', 'オートセーブ間隔':'Autosave Interval', '秒':'sec',
    '変更は即時反映されます。F11でもフルスクリーンを切り替えられます。「保存」で次回起動時にも適用します。':'Changes apply immediately. F11 also toggles fullscreen. Choose Save to keep them for the next launch.',
    '設定を保存しました。':'Settings saved.', '無効':'Off',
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
    '鉄道用プリセット':'Rail Presets', '未生成':'Not Generated', 'プロジェクト':'Projects',
    'ビルド済みリビジョン':'Built Revisions', '名称未設定プロジェクト':'Unnamed Project', '名称未設定':'Unnamed',
    '待機中':'Idle', '準備完了':'Ready', '新規建物を押してください。':'Press New Building first.',

    'カメラ操作':'Camera Controls',
    'WASDまたは中ボタンドラッグで移動し、ホイールかQ/Eでズームしてください。':'Pan with WASD or middle-drag, then zoom with the mouse wheel or Q/E.',
    'WASDを押すか、マウスの中ボタンを押したまま動かします。':'Press WASD or hold the middle mouse button and drag.',
    'ホイールを回すか、Q/Eを押してズームを変更します。':'Scroll the wheel, or hold Q/E, to change zoom.',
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
    '下部メニューから財政を選びます。':'Choose Finances from the bottom menu.', '画面を開くだけで完了します。税率や予算を変更する必要はありません。':'Opening the screen completes this step; no tax or budget change is required.',
    '公共サービス':'Public Services', '公共施設を1つ建設してください。到達範囲と処理能力は別の指標です。':'Build one public facility. Coverage and capacity are separate measures.',
    '公共施設を開き、消防・警察・医療・教育から建設可能な施設を選びます。':'Open Public Services and choose an available fire, police, healthcare, or education facility.',
    '範囲内でも、利用者が多すぎると処理能力不足になります。':'Even within coverage, too many users can exceed capacity.',
    '鉄道路線を開設':'Open a Rail Service', '線路、2駅、車両基地を建設し、有効な普通列車の路線を作成してください。':'Build track, two stations, and a depot, then create a valid local rail service.',
    'まず地上線路を敷き、経路上に2駅を配置します。':'Lay ground track first, then place two stations along it.',
    '車両基地を接続し、路線作成で駅を順番に選びます。通常の接続条件も必要です。':'Connect a depot and select stations in order while creating the service. Normal connectivity rules still apply.',
    '線路沿いに駅を2つ配置してください。':'Place two stations along the track.', '鉄道網へ接続した車両基地を建設してください。':'Build a depot connected to the rail network.',
    '駅と線路を使い、有効な普通列車の路線を作成してください。':'Use the stations and track to create a valid local rail service.',
    'チュートリアル完了':'Tutorial Complete', '学んだ機能を使って、このまま都市を発展させられます。':'Use what you learned to keep developing the city.'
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
