// ビルドが通らないことを確認するためのコード(CMake の対象外)。
// g++ -std=c++20 -fsyntax-only -I<Qt の include> ... compile_fail_waitcondition_recursive.cpp
#include <QRecursiveMutex>
#include <QWaitCondition>

int main()
{
    QWaitCondition cond;
    QRecursiveMutex rm;
    rm.lock();
    cond.wait(&rm);   // Qt 6 の QRecursiveMutex は QMutex の派生ではないので、渡せない
}
