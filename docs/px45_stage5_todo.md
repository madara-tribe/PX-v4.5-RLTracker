# PX4.5 段階 5 の To-do(実機で RL を動かす)

段階 4 で、px2 は方策を読み、学習と違う設定では起動を止め、補正 0 では PD と同じに動くことまで確かめた([px45_test_todo.md](px45_test_todo.md))。
段階 5 で初めて、**方策の補正でサーボを動かす**。判定の基準とやり直しの条件は、シミュレーター(px-mujoco。非公開のリポジトリ)の `docs/RL-Todo.md` の段階 5 と「決まった値」。上から順に行う。

**段階 5 は 2026-12-19 に終わった。結論は下の「結論」。** 記録は `docs/data/real/2026-12-19/`。

実行する場所の印: 🖥 Mac、🟩 Jetson(コンテナの外)、🐳 コンテナの中(`/ros2_ws/work` = `SeamlessTrack/`)。

## 結論(2026-12-19)

**性能テストに合格した。PD よりは良い場面があり、予測つき PD(PX4.4 の既定)には届かなかった。** PX4.5 はここで区切る(既定は予測つき PD のまま。RL は `POLICY` で選べる)。

性能テストは「人にカメラを向け続けられるか」。四足歩行ロボットの「箱を乗り越えられるか」と同じく、目的の動きができるかを見る。

| 見たこと | 結果 |
| --- | --- |
| 性能テスト(倍率 1.0、S1〜S3 × 3 回 = 9 本) | **合格**。見失い(WATCH に戻る)0、検出できたフレーム 100%、目で見ても問題なく追えた。推論 平均 0.18 ms |
| 5-2 倍率を上げる(0.3 → 0.5 → 1.0) | **合格**(台を 1.00 m にしたあと) |
| PD と比べる | S2 で良い(3.77° 対 4.35°、−0.58°、−13%)。S3 はほぼ同じ(3.35° 対 3.44°。1 本ごとのばらつき 0.3〜0.6° より小さい差)。S1 の指令の変化は PD の 1.31 倍(基準 2 の 1.5 倍以内) |
| 予測つき PD と比べる(実機版の F3) | **届かない**。S2 で +1.57°(3.77° 対 2.20°)、S3 で +1.15°(3.35° 対 2.20°)。前から決めていた「やり直し」の条件(S3 で死帯 1.0° 以上悪い)に当たる |

予測つき PD との差の原因(わかっていること):
- **学習の範囲の外の観測。** 実機の入力に、学習で見ていない値があった。台の高さ(縦の指令角)は 1.00 m に合わせて直した。人の箱の幅は、実機がシミュレーションの約 2 倍(画像の幅の 18% 対 9%)で、まだ直していない。実機では横の補正が小さいまま(行動の大きさの平均 0.20、シミュレーションは 0.68)。記録の箱の幅を 0.51 倍にして流し直すと 0.53〜0.63 に戻る(閉じたループではないので参考)
- **シミュレーションでも、予測つき PD を大きくは超えていない。** シミュレーションの S2 は RL 2.61° 対 予測つき PD(シミュレーション最良)2.75°、S3 は 1.93° 対 1.13°。学習の範囲を広げれば実機の差は縮むと考えられるが、予測つき PD を超えられるかは、確かめていない仮説として次の版に持ち越す

やり直しは PX4.5 ではしない(2026-12-19 に決定)。次の版での手は (1) シミュレーションの人の幅を実機に合わせ、箱の幅・台の高さ・チルトの角度をばらつかせて学習し直す (2) 予測つき PD を土台にする (3) 特権の先生。(1) の前に、補正 0 の記録で「観測が学習の範囲に入っているか」を確かめる道具を作る(縦の角度も箱の幅も、補正 0 の記録で見つけられた)。

## 0. 全体の流れ

| # | やること | 場所 | 目安 | 状態 |
| --- | --- | --- | --- | --- |
| 5-0 | 準備(新しいスクリプトを送ってビルド) | 🖥 → 🐳 | 15 分 | 済み |
| 5-1 | 使う ONNX を決め、推論の時間を書く | 🖥・🐳 | 15 分 | 済み(`policy_v2_s1.onnx`。推論 平均 0.18 ms・最大 0.29 ms) |
| 5-2 | 補正の倍率を 0.3 → 0.5 → 1.0 と上げる | 🐳 | 半日 | 済み(2026-12-19。台を 1.00 m にして撮り直し、全部合格) |
| 5-3 | PD、予測つき PD、RL を S1〜S3 で比べる(27 本) | 🐳 | 1 日 | 済み(2026-12-19。判定は「やり直し」の条件に当たる。下の「結論」) |
| 5-4 | 方策を TensorRT で動かす | — | — | **やらない**(2026-12-18 に決定。下の 5-4) |
| 5-5 | まとめる(判定、PX4.4 との比較表、文書) | 🖥 | 半日 | 済み(2026-12-19) |

## 共通の決まり

- **人までの距離は 2 m**(2 m 以外では止まった人の前で揺れるおそれ。シミュレーションで 1.5・3・4 m のとき PD の 4〜11 倍)。台の向き、横の目標(主点)は同じ日の中で変えない
- **記録は `bench/px45_record.sh <設定> <場面> <回>` で撮る**。名前は `<設定>_<場面>_<回>.csv` になり、同じ名前があれば止まる(上書きしない)

  | 設定 | 中身 | 起動のしかた(スクリプトが付ける) |
  | --- | --- | --- |
  | `live` | PD | `PREDICT=false`(Kd 0.3、死帯 1.0) |
  | `fin` | 予測つき PD(PX4.4 の既定) | 何も付けない |
  | `rl0` | 方策 倍率 0(= PD。行動は記録される) | `POLICY=… POLICY_SCALE=0` |
  | `rl03` / `rl05` / `rl` | 方策 倍率 0.3 / 0.5 / 1.0 | `POLICY=… POLICY_SCALE=…` |

  場面(`docs/03_commands.md` の 10-3 と同じ): `s1` = 横(+1.2 m)から歩いて来て正面で止まり、20 秒立つ。`s2` = 2.0 m の線の上を普通の速さ(0.74 m/s くらい)で ±1.5 m 往復(4 往復)。`s3` = ゆっくり(0.52 m/s くらい)で 3 往復。回: `a`、`b`、`c`
- 線と台の向きの準備も 10-3 と同じ。Ctrl+C はログに `pipeline start` が出てから押す
- **集計と判定は `python3 bench/px45_compare.py <フォルダ>`**。横のずれ(検出したフレームの平均と 95% 値)、指令の変化 / 秒、WATCH に戻った回数、補正の大きさ、推論の時間の表と、5-2・5-3 の判定を出す。数の出し方は `bench/summarize.py` と同じ
  - 指令の変化 / 秒は数え方で値が変わる(`predictive_pd.md` の値とは区間が違う)。**比べるのは同じ日にこの道具で出した値どうしだけ**
- **すぐ止める(Ctrl+C)とき**: サーボが端(横 30°・150°、縦 50°・130°)に張りつく、止まった人の前で目に見えて揺れる、人を追い越して戻るをくり返す、異音。止めたらその倍率は不合格にし、記録とメモを残す
- 起動中のログ(1 秒に 1 回)に `res=(横, 縦)deg policy=…ms` が出る(2026-12-16 に足した)。補正が ±1.5° × 倍率に張りついていないかを見る

## 5-0. 準備

```bash
# 🖥 Mac → Jetson(git pull でもよい)
rsync -av --exclude build --exclude install --exclude log --exclude trt_cache \
  --exclude '*.engine' --exclude 'weights/*.onnx' --exclude results --exclude .venv --exclude __pycache__ \
  $REPO/ ori:~/PX4.5/
```

```bash
# 🐳
./build_px.sh && source install/setup.bash          # px2 のログに補正を足したので作り直す
colcon test --packages-select px2 && colcon test-result --verbose   # 6 件、0 failures
ls -la policies/policy_v2_s1.onnx                    # 段階 4 で置いた方策
OUT=/tmp/dry PX_LAUNCH_DRY_RUN=1 ./bench/px45_record.sh rl03 s1 a | grep -E "==|policy|predict_enable|kd_yaw"
```

- [x] ビルドとテストが通る
- [x] 下見の出力が `POLICY_SCALE=0.3`、`policy_scale:=0.3`、`predict_enable:=false`、`kd_yaw:=0.3`

## 5-1. 使う ONNX を決め、推論の時間を書く

段階 4 で Jetson に置いた `policies/policy_v2_s1.onnx`(= `tests/data/policy_v2_s1.onnx`)をそのまま使う。書き出し直したものが同じ方策かだけ確かめる。

```bash
# 🖥 px-mujoco(非公開のリポジトリ)
python -m pxrl export --policy runs/rl/lstm_distill_v2_s1/policy.pt --out /tmp/policy_reexport.onnx
scp /tmp/policy_reexport.onnx ori:~/PX4.5/SeamlessTrack/policies/
```

```bash
# 🐳 書き出し直したもので、正解データ(Python)と同じ行動が出るか
build/px2/policy_replay --policy policies/policy_reexport.onnx src/px2/tests/data/policy_golden_*.csv
rm policies/policy_reexport.onnx
```

- [ ] 6 ファイルとも OK(行動の差 1e-5 以下)— **しなかった**。段階 4 で `tests/data/policy_v2_s1.onnx` と Python の行動の一致(差 3.6e-7 以下)を確かめており、Jetson でもその同じファイルを使ったので、使う ONNX は `policies/policy_v2_s1.onnx` に決めた
- [x] 推論の時間を `RL-Todo.md` の 5-1 に書く: 平均 0.18 ms・最大 0.23 ms(2026-12-16、CPU 1 スレッド)。5-2・5-3 の記録でも、平均 0.18 ms・最大 0.29 ms(2026-12-19)

## 5-2. 補正の倍率を上げる(0.3 → 0.5 → 1.0)

その日の基準(`rl0` = PD)を先に撮り、倍率ごとに S1 と S2 を 1 本ずつ撮る。**倍率ごとに判定し、合格したら次の倍率へ。**

```bash
# 🐳
export OUT=bench/results/$(date +%Y-%m-%d)
./kill_camera_users.sh

./bench/px45_record.sh rl0  s1 a      # 基準(= PD)
./bench/px45_record.sh rl0  s2 a

./bench/px45_record.sh rl03 s1 a      # 倍率 0.3
./bench/px45_record.sh rl03 s2 a
python3 bench/px45_compare.py $OUT
build/px2/policy_replay --policy policies/policy_v2_s1.onnx --scale 0.3 --tol-act 1e-4 --tol-cmd 1e-3 $OUT/rl03_*.csv

./bench/px45_record.sh rl05 s1 a      # 合格したら 0.5
./bench/px45_record.sh rl05 s2 a
python3 bench/px45_compare.py $OUT
build/px2/policy_replay --policy policies/policy_v2_s1.onnx --scale 0.5 --tol-act 1e-4 --tol-cmd 1e-3 $OUT/rl05_*.csv

./bench/px45_record.sh rl   s1 a      # 合格したら 1.0
./bench/px45_record.sh rl   s2 a
python3 bench/px45_compare.py $OUT --out $OUT/summary_5-2.md
build/px2/policy_replay --policy policies/policy_v2_s1.onnx --scale 1.0 --tol-act 1e-4 --tol-cmd 1e-3 $OUT/rl_*.csv
```

倍率ごとの合格の目安:

- [x] `px45_compare.py` の 5-2 の表で「合格」: S1 の横の指令の変化が基準(`rl0`)の 1.5 倍以内、S1 で WATCH に戻っていない、S2 の横のずれが基準 + 0.3° より悪くない
- [x] `policy_replay` が OK(**補正が 0 でないので、実機の補正と流し直しの補正が合うことを初めて確かめられる**。合わなければ、そこで止めて原因を調べる)
- [x] 目で見て: 止まった人の前で縦・横に揺れない、端に張りつかない(数字に出にくいので必ずメモを残す)
- [x] (参考)S2 の横のずれは倍率を上げるほど小さくなる向きのはず。シミュレーションでは PD 6.9° → 生徒 2.6°

不合格のとき: 倍率を上げずに止める。`px45_compare.py` の表と、ログの `res=` を見て、どの軸・どの場面かを書き残す(段階 5 の「やり直し」の前に、原因を相談する)。

- [x] 倍率 1.0 で合格 → 5-3 へ(2026-12-19 の 2 回目。0.3・0.5・1.0 とも合格、`summary_5-2.md`)

**2026-12-19 にわかったこと(台の高さ)**: 1 回目は台が低く、縦の指令角が実機 97〜109°・シミュレーション 84〜90° とずれていた。そのため方策の縦の出力が −0.75 前後で一定になり、縦のずれが約 7.5° × 倍率残った(倍率 0.5 で S2 が不合格。記録は `docs/data/real/2026-12-19/rig_low/`)。パンのサーボホーンの上面を床から **1.00 m**(シミュレーションの `rig.yaml` の `horn_top_height_m`)にして撮り直すと、縦の指令角は 82〜90°、縦の出力は −0.2〜+0.1、縦のずれは倍率 1.0 でも平均 1° 未満に収まった。**実機で撮る前に、台の高さを 1.00 m に合わせること。**

## 5-3. PD、予測つき PD、RL を比べる(27 本)

3 つの制御 × S1〜S3 × 3 回。**同じ日に、同じ台の向きで撮る**。日の中の変化(電池、明るさ、疲れ)が片寄らないよう、場面と回ごとに 3 つの制御を続けて撮る。

```bash
# 🐳
export OUT=bench/results/$(date +%Y-%m-%d)
./kill_camera_users.sh
./bench/px45_session.sh "live fin rl" "s1 s2 s3" "a b c"
```

- 1 本ごとに「準備ができたら Enter」と出る。Enter で起動し、撮り終えたら Ctrl+C(launch だけが止まり、次の 1 本に進む)。`s` で飛ばす、`q` で終わる
- もうある記録は飛ばすので、途中でやめても同じコマンドで続きから撮れる。撮り直したい 1 本は、そのファイルを消してからもう一度実行する
- 自分で `for` を書いて回すと、Ctrl+C でループごと止まる(このスクリプトは `trap` でループを続ける)

集計と確かめ:

```bash
python3 bench/px45_compare.py $OUT --out $OUT/summary_5-3.md
build/px2/tracking_replay --mode pd $OUT/live_*.csv
build/px2/tracking_replay --mode pred --lead 0.12 --yaw-only $OUT/fin_*.csv
build/px2/policy_replay --policy policies/policy_v2_s1.onnx --scale 1.0 --tol-act 1e-4 --tol-cmd 1e-3 $OUT/rl_*.csv
```

- [x] 27 本そろう(`px45_compare.py` の表で、`live`・`fin`・`rl` × `s1`〜`s3` がそれぞれ 3 回)
- [x] 流し直し: PD・予測つき PD は全部 OK。RL は 3 本 OK、6 本は CSV の桁数のせいで FAIL(px2 の誤りではない。`docs/data/real/README.md` の 2026-12-19)
- [x] 5-3 の判定(実機版の F3。`px45_compare.py` が出す)→ **やり直し**の条件に当たった(S2 +1.57°、S3 +1.15°、基準 2 は満たす)。上の「結論」:
  - 基準 1: S2・S3 の横のずれが、予測つき PD + 0.3° 以内。S3 は例外(シミュレーションで約 0.8° 届かなかった)
  - **やり直し**: S3 で RL が予測つき PD より死帯 1.0° 以上悪い → 次の手は (1) D-6 の短い追加学習 (2) 予測つき PD を土台にする (3) 特権の先生(`RL-Todo.md`)
  - 基準 2: S1 の横の指令の変化が、PD の 1.5 倍以内
  - 基準 3(遅れを変える)は実機では変えられないので見ない
- [x] 記録を `docs/data/real/<日付>/` に写し、`docs/data/real/README.md` に条件と結果の表を書く(`summary_5-3.md` をもとに)

## 5-4. 方策を TensorRT で動かす — やらない(2026-12-18 に決定)

- YOLO は今までどおり TensorRT(`PROVIDER=trt`)で動かす。変えない
- RL の方策(LSTM、約 14 万バイト)は CPU の ONNX Runtime で動かす。段階 4 の B-6 で平均 0.18 ms・最大 0.23 ms(ループ 33 ms の 1% 未満)と十分速く、TensorRT にする得がない。px2 の方策の実行(`policy/residual_policy.cpp`)は ONNX Runtime だけで、TensorRT の版は作らない
- H7(実機の推論は CPU → TensorRT)は「CPU で足りた」として閉じる

## 5-5. まとめる

```bash
# 🖥 5-3 の記録を docs/data/real/<日付>/ に置いたあと
cd $REPO/SeamlessTrack && python3 bench/px45_compare.py ../docs/data/real/<日付>
```

- [x] F3(実機版)の判定を `RL-Todo.md` の 5-3・5-5 に書く(満たさなかったので、追加の基準 S1〜S5 は見ない)
- [x] PX4.4 との比較表(README の「v4.5」の節)の実機の列を、`px45_compare.py` の「PX4.4 との比較」の表で埋める(同じ日の値で全部置き換える)
- [x] `RL-Todo.md`、PX4.5 の README を直す
- [x] ここで段階 5 は終わり。PX4.5 の区切り(plan3。`RL-Todo.md` の「PX4.5 の区切り」)の 2 番目(README を見せられる形にする)へ進む

## 2026-12-16 に足した・変えたスクリプト

| ファイル | 中身 |
| --- | --- |
| `SeamlessTrack/bench/px45_record.sh`(新規) | 設定・場面・回から、`launch_px.sh` の変数と `TIMING_CSV` の名前を決めて 1 本撮る。上書きしない |
| `SeamlessTrack/bench/px45_session.sh`(新規) | 設定・場面・回の組み合わせを順に撮る(5-3 の 27 本)。Ctrl+C で launch だけを止めて次へ進み、もうある記録は飛ばす |
| `SeamlessTrack/bench/px45_compare.py`(新規) | 記録を設定・場面ごとに集計し、5-2・5-3 の判定と PX4.4 との比較表を出す(`summarize.py` の計算を使う) |
| `ci_checks/tests/test_px45_compare.py`(新規) | 判定の分岐(合格、S3 の例外、やり直し、S1 の揺れ、倍率ごとの判定、回の平均)のテスト。`run_local.sh` と CI で走る |
| `SeamlessTrack/src/px2/src/px2_node.cpp` | 1 秒ごとのログに `res=(横, 縦)deg policy=…ms` を足した(動きは変えていない) |
