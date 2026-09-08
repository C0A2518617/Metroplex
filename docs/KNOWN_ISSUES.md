# Known Issues

Current for Metroplex 0.1.0 on 2026-09-08.

## 日本語

- 完全な製品UIにはMicrosoft Edge WebView2 Evergreen Runtimeが必要です。初期化、画面遷移、profile保存に失敗した場合は原因を表示し、機能を絞ったnative復旧UIへ切り替わります。
- 内部の20万人試験では、開発者向けx100指定は応答性を保つものの実効約x50です。このリリース候補で通常操作用として扱う速度はx1、x2、x4、x10です。
- 最低対象Windows 11 PC、物理画面の表示倍率150%、初見5人による確認はリリース判定に残っています。内部自動試験だけでこれらを合格とはしません。
- 完全版チュートリアルが教える鉄道は各駅停車1路線です。快速、急行、運賃戦略、複雑な運行系統、信号運転はこのコースの対象外です。
- asset authoring形式のglTF、GLB、FBXはmetadata契約のみです。現在preview importできるのはOBJです。利用者によるasset公開やWorkshop配布は発売機能ではありません。

## English

- The full player interface requires Microsoft Edge WebView2 Evergreen Runtime. Supported Windows 11 installations normally include it. If initialization, navigation, or profile storage fails, Metroplex reports the reason and falls back to the smaller native recovery interface.
- At the internal 200,000-resident test size, the developer x100 speed preset remains responsive but advances at about x50 in the measured workload. Normal x1, x2, x4, and x10 play are the supported interactive speeds for this release candidate.
- The Windows 11 minimum-hardware, physical 150% display-scale, and five-person first-time-player qualification checks remain release gates. Internal automated checks do not replace those external tests.
- The complete tutorial teaches one local rail service. Rapid, Express, fare strategy, advanced service patterns, and signal operation are available systems but are not covered by that course.
- glTF, GLB, and FBX entries in the asset authoring format are metadata contracts only. OBJ has the current preview importer. Player-created asset publishing and Workshop distribution are not release features.

When reporting a new problem, follow `SUPPORT.md` and state whether it differs from an item above.
