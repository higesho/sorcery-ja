# ソーサリー！ 日本語化プロジェクト

inkle の「Sorcery!」シリーズ全4部（ソーサリー！、原作：スティーブ・ジャクソン）を日本語で遊べるようにする、非公式のファンメイド日本語化プロジェクトです。
Steam で販売されている版に対応しています。
開発元・販売元とは関係ありません。

- サイト（作品の紹介・入れ方）: https://higesho.github.io/sorcery-ja/
- ダウンロード: [リリース](https://github.com/higesho/sorcery-ja/releases)

## 作品一覧

| 作品 | 状態 | ダウンロード |
|---|---|---|
| ソーサリー！ 第1部・第2部（Sorcery! Parts 1 & 2） | 公開中 | [Sorcery_JP.zip](https://github.com/higesho/sorcery-ja/releases/tag/sorcery-v1.0) |
| ソーサリー！ 第3部「七匹の大蛇」（Sorcery! Part 3） | 公開中 | [Sorcery3_JP.zip](https://github.com/higesho/sorcery-ja/releases/tag/sorcery3-v1.0) |
| ソーサリー！ 第4部「王たちの冠」（Sorcery! Part 4） | 公開中 | [Sorcery4_JP.zip](https://github.com/higesho/sorcery-ja/releases/tag/sorcery4-v1.0) |

入れ方と外し方は、サイトをご覧ください。
パッチは、ゲームのファイルを書き換えません。配布物には原作のプログラムやデータは入っていません。

## ソース

`src/` は日本語化 DLL（ゲームのフォルダに置く `winmm.dll`）のソースです。
Visual Studio 2022 の `build.bat` でビルドします。
訳文と文字の絵（`build/` の資源）は入っていないので、このソースだけでは日本語になりません。

DLL はゲームの中の位置を固定値で持たず、起動時に探して決めます。

## ご意見・誤訳の報告

誤訳や不自然な訳に気づいたら、Issues で教えてください。

## クレジット・権利

- Sorcery! は inkle の作品です（原作：スティーブ・ジャクソン）。ゲームの画像・文章の権利は原作の権利者にあります。
- 文字の表示には、Noto Serif JP、Noto Sans JP、Klee One、BIZ UDMincho（いずれも SIL Open Font License 1.1）を使っています。
