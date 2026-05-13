#include <stdio.h>

int main(int argc, char *argv[]) {
    printf("   [测试 2: 参数传递验证]      \n");
    printf("收到的参数总数 (argc): %d\n", argc);
    
    for (int i = 0; i < argc; i++) {
        printf("argv[%d]: %s\n", i, argv[i]);
    }
    
    return 0;
}
