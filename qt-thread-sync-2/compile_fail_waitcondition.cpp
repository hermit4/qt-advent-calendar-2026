// ビルドが通らないことを確認するためのコード(CMake の対象外)。
// g++ -std=c++20 -fsyntax-only -I<Qt の include> ... compile_fail_waitcondition.cpp
#include <QWaitCondition>
#include <mutex>

int main()
{
    QWaitCondition cond;
    std::mutex sm;
    cond.wait(&sm);   // QWaitCondition::wait は QMutex* か QReadWriteLock* を受け取る
}
