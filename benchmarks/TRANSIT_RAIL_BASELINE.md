# Transit Rail Baseline

基準シナリオはA-B-Cの3駅、2 edge、Local 4編成、Rapid 2編成の共有corridorである。`RailNetwork::tick`のheadway、waiting time、capacity、load factor、rail V/C、candidate limits、overloadを記録する。

期待される不変条件:

- `validate_invariants()` がtrue。
- headway、waiting、capacity、load factorが有限値。
- RapidのStop/Pass patternがLocalから独立している。
- visual mesh生成前後でRail state hashが不変。
- Save/load continuation後のstate hashが一致。

拡張ベンチマークは16/128/1024駅で、operations CPU、Rail RAM、候補評価数、congested edges、visible/cull trainsを記録する。
