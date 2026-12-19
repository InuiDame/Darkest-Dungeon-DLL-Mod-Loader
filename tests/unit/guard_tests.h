#pragma once
// 护栏、候选版本的判断规则、插件发现的单元测试（guard_tests.cpp），由 test_main.cpp 的 main 调用

namespace guardtest {

struct Totals {
    int checks = 0;
    int failures = 0;
    int skipped = 0;  // 缺条件（游戏目录、test_events.dll）没有跑的组数
};

Totals Run();

}  // namespace guardtest
