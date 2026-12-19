# qt-quick-project-layout

Qt Quick のプロジェクトの置き方を 3 通り(A、B、C)で比べるための小さなサンプルです。B の応用例として `b2-src-qml-assets/` も入れています(比べる対象は A・B・C の 3 つで、B2 は B の延長です)。

どれも小さな `Window` にカードを 1 枚置くだけで、構成による動作の違いを見るためのものです。確認したのは、ビルドが通ること、`QT_QPA_PLATFORM=offscreen` で起動して QML が読み込めること、`console.log` で出した値(プロパティの値、画像の URL)が期待どおりであることです。画面への描画は確認していません。画像の URL を `Qt.resolvedUrl` で解決できても、画像が表示できたこととは別です(パスが誤りだと `Cannot open` の警告が出ますが、終了コードは 0 のままです)。

| ディレクトリ | 構成 | QML モジュールの URI |
|---|---|---|
| `a-single-module/` | 実行ファイル自身が 1 つの QML モジュール。ファイルはすべてルートに置く | `small` |
| `b-subdirs/` | A と同じ形のまま、QML・画像をサブディレクトリに分ける。シングルトンを 1 つ使う | `layoutb` |
| `b2-src-qml-assets/` | B の応用例。C++(`src/`)・QML(`qml/`)・画像(`assets/`)を役割別に分ける(`src/`・`qml/`・`assets/` を並べる形)。QML モジュールと CMake ターゲットは 1 つのまま。C++ の最小の型(`Counter`)を 1 つ使う | `layoutb2` |
| `c-multi-modules/` | `Core`(C++ の型)と `Ui`(QML)を別の QML モジュールにし、`add_subdirectory` で組み合わせる | `Core`、`Ui` |

A と B で URI が異なる(`small` と `layoutb`)のは、サンプルを並べて同時にビルドしても区別しやすくするためです。A から B に移行するときに URI を変える必要はありません(変えなければ、`loadFromModule` と、他の QML からの `import` はそのままです)。B2 の URI も `layoutb2` と別にしています。

### B2 の補足

- `qml/` 以下に QML を置いても、URI に `qml` は入りません。型名はファイル名で決まり、`loadFromModule("layoutb2", "Main")` で `qml/Main.qml` が読み込まれます(Qt 6.8.3・6.12.0 で確認)。
- `QT_QML_SINGLETON_TYPE` は `qt_add_qml_module` より前に `set_source_files_properties` で付け、`Theme.qml` には `pragma Singleton` を書きます。どちらかが欠けると起動に失敗するか、値が `undefined` になります。
- 画像は `RESOURCES assets/images/dot.svg` で追加します。`QT_RESOURCE_ALIAS` を使わないので、リソースパスはソースの相対パスのままで、`qrc:/qt/qml/layoutb2/assets/images/dot.svg` になります。QML からの相対パスは `../../assets/images/dot.svg` です。
- C++ のヘッダーが `src/` にあるため、`target_include_directories(appLayoutB2 PRIVATE src)` が必要です。無いと、ビルドで `'Counter' was not declared` になります。

### C の補足

- `app/main.cpp` の `Q_IMPORT_QML_PLUGIN(CorePlugin)` と `Q_IMPORT_QML_PLUGIN(UiPlugin)` は、公式の手引きの書き方です。このサンプル(共有ビルドの Qt、アプリ固有のモジュールだけ静的ライブラリ)では、プラグインのターゲットをリンクすれば同じ登録が自動で入るため、消しても動きました(Qt 6.8.3・6.12.0)。静的ビルドの Qt では確認していません。
- クラス名(`CorePlugin`)は、URI のドットを `_` にして `Plugin` を付けた既定の名前です。`Core`、`Ui` にはドットが無いので、URI に `Plugin` を付けた形に見えます。

## 動作確認した環境

- Qt 6.8.3 と Qt 6.12.0(Linux x86_64、gcc 13.3.0)
- CMake 3.28.3、Ninja 1.11.1
- `QT_QPA_PLATFORM=offscreen` で実行(画面への描画は確認していません)

## ビルドと実行

```sh
./build-and-run.sh <Qt のプレフィックス> <ビルド先ディレクトリ>
# 例
./build-and-run.sh $HOME/Qt/6.8.3/gcc_64 /tmp/layout-build
```

4 つの構成(A、B、B2、C)をビルドし、`--smoke` を付けて 0.3 秒だけ実行します。QML の実行時エラーは終了コードに出ないため、スクリプトは次の 3 点を検査し、1 つでも外れれば失敗として終了します。

- 出力に `ReferenceError`、`Cannot open`、警告などの語が無いこと
- 構成ごとの期待する出力の行があること(A は `Card.label=hello`、B と B2 は `Theme.accent=#ff6347` と画像の URL、B2 と C は `Counter.value=42`)。版によって警告が出る・出ないが違っても、期待する行が無ければ失敗にします
- `all_qmllint` ターゲットが成功し、警告が 0 件であること

1 構成だけ試す場合は、次のとおりです。

```sh
cmake -S b-subdirs -B build-b -G Ninja -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64
cmake --build build-b
QT_QPA_PLATFORM=offscreen ./build-b/appLayoutB --smoke
```

`.qmlls.ini` を作る(`-DQT_QML_GENERATE_QMLLS_INI=ON`)と、ソースのディレクトリに書き出されます。`.gitignore` で除外しています。
