#include <stdio.h>
#include <unistd.h>

int main() {
    printf("==============================\n");
    printf("   [测试 1: 进程关系验证]      \n");
    printf("==============================\n");
    printf("当前子进程 PID: %d\n", getpid());
    printf("父进程 PID (你的 Shell): %d\n", getppid());
    printf("验证成功：如果你看到的父 PID 与你 Shell 的 PID 一致，说明 fork 正常。\n");
    return 0;
}