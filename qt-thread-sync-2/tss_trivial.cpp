// 非ポインタ(trivial な型)の QThreadStorage をビルドしたときの警告を確認するための最小のコード。
// Qt 6.12.0 では非推奨の警告が出る(ヘッダの Q_DECL_DEPRECATED_X)。6.8.3 では出ない想定。
#include <QCoreApplication>
#include <QThreadStorage>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QThreadStorage<int> counter;
    counter.setLocalData(counter.localData() + 1);
    return counter.localData() == 1 ? 0 : 1;
}
