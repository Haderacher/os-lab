#include <stdio.h>
#include <stdlib.h>

int main() {
    // 获取常见的环境变量
    char *user = getenv("USER");
    char *path = getenv("PATH");
    char *pwd = getenv("PWD");

    printf("==============================\n");
    printf("   [测试 3: 环境变量继承]      \n");
    printf("==============================\n");
    printf("当前用户 (USER): %s\n", user ? user : "未找到");
    printf("当前路径 (PWD): %s\n", pwd ? pwd : "未找到");
    printf("系统路径 (PATH) 前 60 位: %.60s...\n", path ? path : "未找到");
    
    if (user && path) {
        printf("验证成功：环境变量已从 Shell 继承至子进程。\n");
    }
    return 0;
}