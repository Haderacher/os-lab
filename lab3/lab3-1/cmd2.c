#include <stdio.h>

int main(int argc, char *argv[]) {
    printf("==============================\n");
    printf("   [测试 2: 参数传递验证]      \n");
    printf("==============================\n");
    printf("收到的参数总数 (argc): %d\n", argc);
    
    for (int i = 0; i < argc; i++) {
        printf("argv[%d]: %s\n", i, argv[i]);
    }
    
    if (argc > 1) {
        printf("验证成功：参数已正确拆分并传递。\n");
    } else {
        printf("提示：尝试在启动时添加参数，例如: ./args_test hello world\n");
    }
    return 0;
}