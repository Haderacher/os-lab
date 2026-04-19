#include <stdio.h>
#include <unistd.h>

int main() {
    printf("   [测试 1: 进程关系验证]      \n");
    printf("当前子进程 PID: %d\n", getpid());
    printf("父进程 PID: %d\n", getppid());
    return 0;
}