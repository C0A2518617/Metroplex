> 保存済みのSteamworks説明・監査記録。設定監査は2026-09-16、文書再構成は2026-10-23。2026-10-31の整理でも外部サイトの現況は確認していません。本文の「現在」「CURRENT」「未登録」は当時の状態です。発売対象の確定と後続仮案との差分は [リリース](../05_リリース.md#発売対象の確定) を参照してください。

# Steamworksに公開した情報(日本語で書かれているが、サイトでは文字だけ多言語対応)
注意: 以下は当時Steamworks上で公開・設定していた情報と製品への約束を保持する記録で、現行コードの仕様書ではない。
当時は、公開済みだが未実装の項目を2026-11-20の製品版までに実装するリリース要件としていた。採用する発売範囲はリリース文書で照合し、ここに記録した公開要件を文書移動だけで取り消さない。

## 情報
| ラベル | 情報|
|:---|:---|
| パートナーID | 381184 |
| 会社名? | Infinite Error Industries |
| ゲームID | 5143900 |
| リリース日 | 2026-11-20 14:12 JST（Steamworks指定日。顧客表示は「近日登場」） |
| 値段 | 発売予定 $9.99 / ローンチ10%OFF。ただしSteamworksのPackage価格は未設定・未承認 |

### 説明(AI用)
``` bbCode
[h2]新宿から東京へ。マンハッタンからニューヨークへ。[/h2][p][/p][p][b]8000万人を実証したMetroplexは、大昔に流行った「統計型」の都市シミュレーションを現代に復活させます。[/b][/p][p][/p][p]最新のCPUと並列処理に最適化し、大都市の中心街だけではなく、その周囲に広がる郊外、工業地帯、ベッドタウン、衛星都市までを同時にシミュレート。[/p][p][/p][p]一つの街を作るのではありません。[/p][p][/p][p][b]都市圏を作るゲームです。[/b][/p][h2]本作の特徴[/h2][h2]1. 2026年トップクラスの大規模都市シミュレーション[/h2][p][/p][p]近年の都市シミュレーションでは、一人一人の市民をかなり細かくCPUで計算することがあります。[/p][p][/p][p]しかし、大企業は知らないでしょうが、[b]一般人のPCはスパコンじゃないんです。[/b][/p][p][/p][p]Metroplexはそこから設計を始めました。[/p][p][/p][p]本作は個々の市民すべてを常時追跡するのではなく、人口、雇用、移動、経済などを統計的に扱います。そのため人口が倍になったからといって、計算負荷まで単純に倍になるわけではありません。[/p][p][/p][p][b]目標は、100万人の都市を作ることではありません。[/b][/p][p][b]1000万人、5000万人、その先まで遊べることです。[/b][/p][p][/p][p]実際、以下の画像では2019年発売の12コアCPU [b]Ryzen 9 3900X[/b]を使用し、[b]人口8000万人の都市を約48 FPS、シミュレーション速度x13.9[/b]で実行しています。[/p][p][img src="{STEAM_APP_IMAGE}/extras/screenshot_2026-09-14_210752"][/img][/p][p]以下の写真を見ると、CPUとGPUにはまだ余裕が残っています。[/p][p][/p][p]7.7GBのメモリ使用量も、巨大都市を遊ぶ際の一つの参考になるでしょう。[/p][p][/p][p][b]8000万人は目標ではありません。実際に動かした数字です。[/b][/p][p][img src="{STEAM_APP_IMAGE}/extras/tskmgr"][/img][/p][p][/p][h2]2. あなたが作ったものが、次の問題を作る[/h2][p][/p][p]線路を一本引きました。[/p][p][/p][p]通勤時間が短くなりました。[/p][p][/p][p]それだけでしょうか？[/p][p][/p][p]便利な場所には人が集まります。人口が増えれば顧客が増え、店舗やオフィスが成長します。新しい雇用が生まれれば、さらに人が集まります。[/p][p][/p][p]そして数十年前には十分だった道路も駅も、いつの間にか足りなくなります。[/p][p][/p][p][b]今日の解決策が、明日のボトルネックになる。[/b][/p][p][/p][p]交通、人口、雇用、土地利用、経済、インフラはそれぞれ独立した数字ではありません。一つを変えれば、別の場所に影響が現れます。[/p][p][/p][p]それを眺め、原因を探し、また都市を作り替える。[/p][p][/p][p]それが市長、あなたの仕事です。[/p][p][/p][p]以下は、成長した都市で過熱していく道路混雑のヒートマップです。[/p][p][img src="{STEAM_APP_IMAGE}/extras/screenshot_2026-09-11_173345"][/img][/p][h2]3. 結構なんでもできるグラフビューワ[/h2][p][/p][p]都市シミュレーションには、やっぱり[b]折れ曲がる線[/b]が必要です。[/p][p][/p][p]Metroplexでは、現在の建築数、人口、電力需要と消費量、おおよその世代別人口、生産額など、都市のさまざまな統計をグラフとして確認できます。[/p][p][/p][p]単に毎月の絶対値を見るだけではありません。[/p][p][/p][p]表示期間を限定したり、先月比の変化率を表示したり、長期間にわたる都市の変化を振り返ったりできます。[/p][p][/p][p]「あの鉄道を作ってから人口が増えた」[/p][p][/p][p]「この辺から何かがおかしい」[/p][p][/p][p]「なぜか去年から工業が死んでいる」[/p][p][/p][p]そんな疑問を数字で追いかけられます。[/p][p][/p][p]さらに[b]CSV出力[/b]にも対応。[/p][p][/p][p]自分で分析してもいいですし、表計算ソフトに放り込んでもいいですし、最近の超知能に分析させて、あなたの都市について自分より詳しく語らせてもいいでしょう。[/p][p][/p][p]以下は、人口1000万人まで成長した都市がインフラ不足によって急速に人口を失っていく様子です。[/p][p][/p][p][b]美しい右肩上がりなのに、人口は減っているようですね。[/b][/p][p][img src="{STEAM_APP_IMAGE}/extras/screenshot_2026-09-12_222902"][/img][/p][h2]本作のもっとマイナーで楽しいところ[/h2][h2]1. CityFeed[/h2][p][/p][p]青い鳥が「仕事が余っている」「火事だ」「道路が混んでいる」と一日中騒いでいても困りますよね？[/p][p][/p][p]市長の仕事は911の責任者ではありません。[/p][p][/p][p][b]街の責任者です。[/b][/p][p][/p][p]そこでMetroplexでは、都市の状況を少し奇妙なニュースとしてお届けします。[/p][p][/p][p]「電車の混雑率、前年度比4%成長」[/p][p][/p][p]「カラスの置き石が減少。大気汚染が電車を守る」[/p][p][/p][p]「住宅価格高騰。市民、隣町を発見」[/p][p][/p][p]そんなユーモアに富んだ記事が、あなたの善政や悪政を勝手に報道します。[/p][p][/p][p]大丈夫。[/p][p][/p][p]記事を押せば、大事な情報は[b]多分[/b]載っています。[/p][p][/p][p]以下は、このゲームに登場するニュースの一例です。[/p][p][/p][p]わかりやすいね？[/p][p][/p][h2]2. 信用連動型の債券発行[/h2][p][/p][p]「ああ、大都市になったのに借金の選択肢が3つしかないよ！」[/p][p][/p][p]それは大変だ。[/p][p][/p][p]Metroplexでは、必要なときに借り、余裕ができたら返すことができます。[/p][p][/p][p]ただし、好きなだけ借りられるわけではありません。[/p][p][/p][p]借入可能額や条件は[b]都市の信用[/b]によって変化します。[/p][p][/p][p]健全な財政と成長を維持していれば有利な条件で資金を調達できます。[/p][p][/p][p]逆に、あなたが信用に足りない人間なら、高い金利を要求されるでしょうね。[/p][p][/p][p]それは辛いことだ。[/p][p][/p][p]でも、これくらいの方がハラハラして楽しいですよね？[/p][p][/p][p][b]最初の1年を乗り切ったら、あとは国庫に金が積み上がっていくだけのゲームなんておかしいですから。[/b][/p][p][/p][p]借金してインフラを作り、そのインフラで都市を成長させ、成長によって借金を返す。[/p][p][/p][p]成功すれば投資です。[/p][p][/p][p]失敗すれば借金です。[/p][p][/p][h2]3. 開発者もプレイヤーです。[/h2][p][/p][p]この世にはたくさんのゲームがあります。[/p][p][/p][p]そして時々、[/p][p][/p][p][b]「これ、作った人は本当に自分で遊んだのか？」[/b][/p][p][/p][p]と思うゲームもあります。[/p][p][/p][p]Metroplexは開発者自身の趣味そのものでもあります。[/p][p][/p][p]巨大都市を実際に作って、壊して、直して、また作る。その中で面倒だった操作や、「これワンタップでできないの？」と思った部分には、できるだけ専用の機能を用意しています。[/p][p][/p][p]例えば――[/p][p][/p][p][b]「都市に戻る」[/b][/p][p]デカすぎるマップで迷子になっても、ワンタップで都市の中心へ戻れます。[/p][p][/p][p][b]「俯瞰モード」[/b][/p][p]巨大都市を見るたびにスクロールを延々と往復する必要はありません。ワンタップで都市圏を見渡し、もう一度押せば元の視点へ。[/p][p][/p][p][b]「種別シート」[/b][/p][p]各駅停車を基本に、快速、急行、特急などの列車種別を追加できます。同じ場所に線路を何本も引き直す必要はありません。一つの鉄道網を、さまざまなサービスが共有します。[/p][p][/p][p]そして――[/p][p][/p][p][b]「前面展望モード」[/b][/p][p][/p][p]走っている電車に寄生して、自分で作った都市を端から端まで駆け巡れます。[/p][p][/p][p]1000万人都市でも、5000万人都市でも、8000万人都市でも。[/p][p][/p][p]高層ビルの中心街を抜け、住宅地を走り、郊外へ向かい、遠く離れたベッドタウンまで。[/p][p][/p][p]自分が何時間もかけて作った巨大都市を、一本の列車から眺めることができます。[/p][p][/p][p][b]ローポリゴンです。[/b][/p][p][/p][p]他にも、巨大都市を巨大都市のまま遊ぶための便利機能を多数追加予定です。[/p][p][/p][h2]Build a city. Connect a region. Create a metropolis.[/h2][p][/p][p]Metroplexは、一つの美しい中心街だけを作るゲームではありません。[/p][p][/p][p]中心街、郊外、工業地帯、ベッドタウン、衛星都市。[/p][p][/p][p]鉄道と道路。[/p][p][/p][p]人口と雇用。[/p][p][/p][p]成長と混雑。[/p][p][/p][p]投資と借金。[/p][p][/p][p]それら全部がつながって、一つの巨大な都市圏になっていくゲームです。[/p][p][/p][p][b]あなたのPCが許すところまで、街を広げてください。[/b][/p]
```
### 説明(short)
```
新宿から東京へ。マンハッタンからニューヨークへ。
8000万人を実証したMetroplexは、大昔に流行った「統計型」の都市シミュレーションを現代に復活させます。
最新のCPUと並列処理に最適化し、大都市の中心街だけではなく、その周囲に広がる郊外、工業地帯、ベッドタウン、衛星都市までを同時にシミュレート。
```

### 動作環境
Steam上の見出しは **Minimum / Recommended** とする。「最高」や「ROM」は使わない。

|部品|Minimum|Recommended|
|:-|:-|:-|
|OS|64-bit Windows（具体的な最低バージョンはSteamworks未入力）|Windows 11 64-bit|
|CPU|Steamworks未入力。コード上は64-bitプロセッサ必須。製品名は最低PC実機試験後に確定する|AMD Ryzen 9 3900X 12-Core|
|RAM|8 GB|16 GB|
|GPU|Steamworks未入力。コード上はDirectX 12対応GPU（D3D feature level 11_0以上）必須。製品名は最低PC実機試験後に確定する|NVIDIA GeForce RTX 3080 10 GB|
|DirectX|12|12|
|Storage|1 GB available space|4 GB available space|

* Steam公開ページは両欄に「64 ビットプロセッサとオペレーティングシステムが必要です」を表示している。
* 操作は現状 Keyboard + Mouse。SteamworksのController Supportは未設定。
* Ryzen 9 3900X / RTX 3080で人口8,000万人を約48 FPS、シミュレーション速度x13.9で動かした値は大都市検証の参考であり、Minimum要件ではない。
* 本番HUDは Microsoft Edge WebView2 Evergreen Runtime を使用する。現在の配布物はSDKのstatic loaderとライセンス／NOTICEを含むが、Evergreen Runtime本体は同梱しない。Runtimeがない場合はネイティブUIへフォールバックする。リリース前に、Steamの初回セットアップ等でRuntimeを導入するか、フォールバックを正式サポートとして扱うかを決める。
* 現在の実装: JA / EN
* Steamworks公開予定: アラビア語を除くSteam対応言語
* Release blocker: 公開しているInterface言語を11/20までに実装
* no-anticheat

### RELEASE REQUIREMENT
- アラビア語を除くSteam登録Interface言語
- 列車種別シート
  - Local
  - Rapid
  - Express
  - Limited Express
- Steam実績
- --steam 起動設定

### CURRENT
- 日本語
- 英語
- Local / Rapid

## Steamworks公開状態監査（2026-09-16 JST）

この節はChromeでApp ID `5143900` のSteamworksと公開ストアページを読み取り確認した結果。Steamworks側の設定変更は行っていない。管理画面には**未公開のストア変更あり**と表示されているため、「公開中」と「保存済みだが未公開」を区別する。

### 1. Steamworks公開状態

|項目|状態|
|:--|:--|
|Store Page|**Approved / Coming Soon公開済み**。ランディングは「リリースの承認済み」「ストアプレゼンス：公開中」。公開ページは「近日登場」。保存済みの未公開変更が別途ある|
|Build|**未アップロード**。SteamPipeには作成済みbuildが0件で、default branch配信もbuild review提出も未実施|
|Release date|`2026-11-20 14:12 JST`。顧客表示は日付ではなく「近日登場」|
|Demo|なし。Demo App IDなし、公開状態なし、Demo用Launch Optionもなし|
|Steam Playtest|使用していない。Playtest Appなし|
|アプリ状態|`prerelease`。Steamworksの対応OSはWindows / 64-bit only|

### 2. Package / Depot / SteamPipe

|種類|ID / 状態|
|:--|:--|
|Store package|`1781300` Metroplex。非表示、リリース日空欄、価格未設定。App `5143900` とDepot `5143901` を含む|
|Beta Testing package|`1781299` Metroplex for Beta Testing。これはPackageであり、SteamPipeのbeta branchではない|
|Developer Comp package|`1781298` Metroplex Developer Comp|
|Depot|`5143901` Metroplex Content。上記3 packageから参照|
|Depot filter|全言語、**すべてのOS**、すべてのアーキテクチャ、All platform。Steamworksアプリ自体はWindows 64-bit onlyだが、DepotはWindows限定に絞られていない|
|default / beta branch|buildが0件のため、default branchに載ったbuildなし。beta/private branchに割り当てられたbuildもなし|
|SteamPipe current build|**なし**。build pageは「このアプリ用に作成されたビルドがありません」|

### 3. Launch Options

* Install folder: `Metroplex`。
* Launch Optionは0件。通常起動の実行ファイル／コマンド自体がSteamworksに未登録。
* `--steam` は**未設定**。正本の「`--steam` はダッシュボード作業」は未完了のまま。
* Demo自体がないためDemo用起動オプションもなし。
* コード側は通常起動をstandalone、`--steam` をSteam初期化、`--steam-probe` を接続診断として実装済み。これはDashboard登録完了を意味しない。

### 4. Achievements

SteamworksのAchievements pageは**実績数0**。schema未登録・未公開で、公開ストアの「Steam実績」Featureも未選択。コード／登録用アセット側のみ10実績が完成している。

|#|API Name|コード|Steamworks schema|公開|
|:-:|:--|:--:|:--:|:--:|
|1|`MP_FIRST_100`|DONE|未登録|未公開|
|2|`MP_POP_1000`|DONE|未登録|未公開|
|3|`MP_POP_10000`|DONE|未登録|未公開|
|4|`MP_POP_100000`|DONE|未登録|未公開|
|5|`MP_POP_1M`|DONE|未登録|未公開|
|6|`MP_POP_10M`|DONE|未登録|未公開|
|7|`MP_POP_80M`|DONE|未登録|未公開|
|8|`MP_SERVICE_PROGRAM`|DONE|未登録|未公開|
|9|`MP_RAIL_PROGRAM`|DONE|未登録|未公開|
|10|`MP_TRAFFIC_PROGRAM`|DONE|未登録|未公開|

正本は `engine/game/achievement_catalog.h`。登録原稿と20個のlocked/unlocked iconは `docs/steam_achievements/` にある。`registration.json` はSteamworksの一括import形式ではない。

### 5. Store assets

|項目|状態|確認内容|
|:--|:--:|:--|
|Header Capsule|DONE|920 x 430、英語base assetあり|
|Small Capsule|DONE|462 x 174、英語base assetあり|
|Main Capsule|DONE|1232 x 706、英語base assetあり|
|Vertical Capsule|DONE|748 x 896、英語base assetあり|
|Library Capsule|DONE|600 x 900、英語base assetあり|
|Library Header|DONE|920 x 430、英語base assetあり|
|Library Hero|DONE|3840 x 1240、英語base assetあり|
|Library Logo|DONE|1280 x 720、英語base assetあり|
|Screenshots|DONE|11枚、各画像は全年齢対象に設定|
|Trailer|**TODO**|0件。Build checklistにも「予告編のアップロード」が未完了|

Steamworksのアセットチェックは Store / Screenshot / Library の3区分がすべて `✔`。Broadcast assetsは任意の「推奨」。

### 6. Steam Store設定

* Genre: Indie / Simulation / Strategy。Primary genreはSimulation。
* Tags（16件）: Management, Transportation, Resource Management, Level Editor, Economy, City Builder, Stylized, 3D, Singleplayer, Sandbox, Moddable, Building, Trains, Simulation, Strategy, Indie（公開ページの日本語表示では「管理、輸送、資源管理、レベルエディター、経済、街づくり、スタイライズド、3D、シングルプレイヤー、サンドボックス、MOD導入可能、建設、鉄道、シミュレーション、ストラテジー、インディー」）。
* Players: **Single-playerのみ**。
* Published feature: **Family Sharing**。未リリースのため「プロフィール機能制限」も表示される。
* Steam Achievements: 未選択。schemaも0件。
* Steam Cloud: 未選択・未設定。byte quotaは`0`、file quotaは空、Auto-Cloud pathなし。
* Controller Support: 未設定。公開ページにもcontroller対応表示なし。現在の操作正本はKeyboard + Mouse。
* Early Access: **OFF**。通常のComing Soon製品であり、Early Access質問も未記入。
* OS: Windowsのみ、64-bit only。macOS / Linux / AndroidはOFF。

### 7. Content Survey / Rating

* Content Surveyは**提出済み／Active**（ID `798013`、最終更新 8月24日 16:55）。生成レーティングが保存されている。
* 自動生成レーティング: Brazil `L`、Germany `全年齢`。ゲームがComing Soonのため、レーティングはリリースまでストアページに表示されない。
* ESRB / PEGI / CERO等の正式なレーティング機関による手動登録はなし。
* mature content: 暴力、ゴア、ヌード、性的内容、薬物、賭博、ゲーム内購入、チャット等はすべて未申告（該当なし）。Mature Contentの5大カテゴリーもすべてOFF。
* Generative AI: **Yes**（事前生成コンテンツ、説明 `Used for Textures.`）。ゲームプレイ中のライブ生成はNo、外部AIサービス接続もNo。

### 8. Support

* Steam SupportのSupport website URL / email / phoneはすべて**未入力**。
* ゲーム内の **Credits & Support** は、診断フォルダーを開く、診断概要をコピー、同梱 `SUPPORT.md` を開く機能を実装済み。診断は自動送信しない。
* GitHub issue URL: <https://github.com/C0A2518617/Metroplex/issues>
* TODO: Steam Support website URLに上記Issuesまたは専用support pageを登録する。GitHub Issuesを直接使う場合でも、個人情報を含み得るログを公開issueへ貼る前に確認する注意書きを維持する。Support emailを使う場合は別途運用先を決める。

### 9. Pricing

* 発売計画: base price **$9.99**、launch discount **10%**。
* Steamworksのlaunch discount設定は10%、期間7日間。
* 開始予定: `2026-11-20 14:12 JST`（指定release dateと同時）。終了予定: `2026-11-27 14:12 JST`（7日後）。これはrelease dateと期間からの算出で、別個の割引scheduleとして表示されているわけではない。
* ただしPackage `1781300` の現在価格は**設定なし**で、承認された価格もない。したがって$9.99はまだSteamworks上の有効価格ではない。
* 価格提案が未作成なので、Steam推奨地域価格か独自地域価格かは**未選択／未確認**。

### 10. System Requirements

公開中のSteam Store値は上の「動作環境」表のとおり。重要な差分と扱いは以下。

* MinimumのCPU / GPU欄はSteamworks上で空。`?`を推測の製品名で埋めず、CPUは64-bit、GPUはDirectX 12 capable / D3D feature level 11_0以上という**コード上の下限**を記録した。発売用の具体的なCPU/GPU名は最低PC実機試験後に入力する。
* 見出しは **Minimum / Recommended**。Storage表記を使い、ROMとは書かない。
* DirectX 12と64-bit processor / operating systemは必須。
* 現在の公開値はMinimum 8 GB RAM / 1 GB Storage、Recommended Windows 11 / Ryzen 9 3900X / 16 GB RAM / RTX 3080 10 GB / 4 GB Storage。旧表のRecommended RAM 32 GB、Storage 8 GBとは一致しないため公開値へ合わせた。
* WebView2 Evergreenはゲームデータ容量とは別のランタイム依存。full Web UIの必須依存として配布方法を決め、Steam prerequisitesまたは初回起動導線で導入できる状態を検証する。未導入時のnative fallbackがリリース品質を満たすかも確認する。

### 11. 未公開情報 / TODO

- [ ] `web-ui-release`でshipping buildを作成し、SteamPipeへuploadする。
- [ ] buildをdefault branchへset liveし、必要なら別名のprivate beta branchを作る。
- [ ] Install/Launch Optionsへ通常起動exeと引数`--steam`を登録する。
- [ ] ゲームbuild reviewを提出し、承認を得る。
- [ ] 10実績をSteamworksへ登録してschemaをpublishし、Store FeatureのSteam AchievementsをONにする。
- [ ] $9.99の価格提案を入力し、地域価格をSteam推奨にするか独自にするか決め、承認を得る。
- [ ] Trailerをアップロードする。
- [ ] Steam Support URLまたはemailを登録する。
- [ ] Minimum CPU/GPUの具体的な製品名を最低PC実機試験で決め、Steamworksへ入力する。
- [ ] Depot `5143901`をWindows / 64-bit onlyへ絞るか、将来の共通DepotとしてAll OS / all architectureのままにするか決める。現時点のアプリ対応はWindows 64-bit only。
- [ ] Steam Cloudを製品要件に含めるならquota、file count、Auto-Cloud pathを設定してテストし、Store FeatureをONにする。使わないなら未対応を正本化する。
- [ ] Controller Supportを実装・テストするまでSteam Storeでは未対応のままにする。
- [ ] WebView2 Evergreen Runtimeの導入／修復手段とnative fallbackのサポート方針を確定する。
- [ ] 管理画面の未公開ストア変更をdiff確認し、意図した内容だけpublishする。
- [ ] 通常descriptionの追加ローカライズはこの監査では変更しない（依頼どおり据え置き）。
