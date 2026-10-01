# 旧Visual Review入口

本体は `tools/visual_review/` へ移動した。このディレクトリの `check.py` / `check.bat` / `check.sh` は互換ラッパー。

元の `01.webp` / `02.webp` は `out/visual_review/legacy-inputs/` に移動。このディレクトリで `check.bat -i 01.webp -t chkdensity` は引き続き使用できる。

新しい入口はルートの `dev.bat visual <preset> -i <画像>`。詳細は `scripts/README.md` と `tools/visual_review/README.md`。
