#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define FIFO_A "/tmp/fifo_A"
#define FIFO_B "/tmp/fifo_B"
#define FIFO_C "/tmp/fifo_C"
#define MAX_MSG 256

int main(int argc, char *argv[]) {
    if (argc != 2 || (strcmp(argv[1], "A") != 0 && strcmp(argv[1], "B") != 0 && strcmp(argv[1], "C") != 0)) {
        printf("用法: %s A  或  %s B  或  %s C\n", argv[0], argv[0], argv[0]);
        return 1;
    }

    char *role = argv[1];
    
    // 1. 创建所有人的“信箱” (如果存在会报错，但我们忽略这个错误)
    mkfifo(FIFO_A, 0666);
    mkfifo(FIFO_B, 0666);
    mkfifo(FIFO_C, 0666);

    // 2. 路由分配：确定哪个是我的信箱，哪两个是别人的信箱
    char *my_fifo, *target1_fifo, *target2_fifo;
    
    if (strcmp(role, "A") == 0) {
        my_fifo = FIFO_A; target1_fifo = FIFO_B; target2_fifo = FIFO_C;
    } else if (strcmp(role, "B") == 0) {
        my_fifo = FIFO_B; target1_fifo = FIFO_A; target2_fifo = FIFO_C;
    } else {
        my_fifo = FIFO_C; target1_fifo = FIFO_A; target2_fifo = FIFO_B;
    }

    printf("--- 欢迎来到 OS 三人聊天室 (你是用户 %s) ---\n", role);
    printf("系统初始化中...\n");

    // 3. 打开管道 
    // 【关键技巧】用 O_RDWR 打开自己的信箱，避免 open() 阻塞死锁！
    int fd_in = open(my_fifo, O_RDWR); 
    if (fd_in < 0) { perror("打开自己的信箱失败"); exit(1); }

    // 用 O_WRONLY 打开另外两个人的信箱 (准备给他们发消息)
    // 因为所有人都用 O_RDWR 打开了自己的信箱，所以这里的 open 都会瞬间成功，不会死等！
    int fd_out1 = open(target1_fifo, O_WRONLY);
    int fd_out2 = open(target2_fifo, O_WRONLY);

    printf("✅ 连接成功！可以开始群聊了 (输入 exit 退出)。\n");

    // 4. Fork 实现读写分离
    pid_t pid = fork();

    if (pid < 0) {
        perror("Fork failed"); exit(1);
    } 
    else if (pid == 0) {
        // ---------------- 子进程负责：盯着自己的信箱收消息 ----------------
        char read_buf[MAX_MSG];
        while (1) {
            memset(read_buf, 0, MAX_MSG);
            int bytes_read = read(fd_in, read_buf, sizeof(read_buf) - 1);
            
            if (bytes_read > 0) {
                // 清除当前行的输入提示符，打印消息后重新打印提示符，防止界面错乱
                printf("\r\033[K%s", read_buf); 
                printf("[%s]> ", role);
                fflush(stdout);
            }
        }
    } 
    else {
        // ---------------- 父进程负责：敲键盘，并把消息广播给另外两人 ----------------
        char write_buf[MAX_MSG];
        char format_buf[MAX_MSG + 50]; // 加上发送者前缀的空间
        
        while (1) {
            printf("[%s]> ", role);
            fflush(stdout);
            
            if (fgets(write_buf, MAX_MSG, stdin) == NULL) break;

            if (strncmp(write_buf, "exit", 4) == 0) break;

            // 给消息打包，加上 "[A说]: " 这样的前缀
            snprintf(format_buf, sizeof(format_buf), "[%s]: %s", role, write_buf);

            // 广播：把消息分别塞进另外两个人的信箱
            write(fd_out1, format_buf, strlen(format_buf));
            write(fd_out2, format_buf, strlen(format_buf));
        }
        
        printf("[系统提示] 你退出了聊天室。\n");
        close(fd_in); close(fd_out1); close(fd_out2);
        
        // 扫尾工作：干掉读消息的子进程
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
    }

    return 0;
}