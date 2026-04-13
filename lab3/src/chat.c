#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define FIFO_1 "/tmp/fifo_a_to_b"
#define FIFO_2 "/tmp/fifo_b_to_a"
#define MAX_MSG 256

int main(int argc, char *argv[]) {
    // 检查参数，用户必须输入 ./chat A 或 ./chat B
    if (argc != 2 || (strcmp(argv[1], "A") != 0 && strcmp(argv[1], "B") != 0)) {
        printf("用法: %s A  或  %s B\n", argv[0], argv[0]);
        return 1;
    }

    char *role = argv[1];
    int fd_read, fd_write;

    // 1. 创建两个有名管道文件 (如果已存在则忽略错误)
    mkfifo(FIFO_1, 0666);
    mkfifo(FIFO_2, 0666);

    printf("--- 欢迎来到 OS 聊天室 (你是用户 %s) ---\n", role);
    printf("正在等待对方上线...\n");

    // 2. 核心逻辑：按安全顺序打开管道防止死锁
    if (strcmp(role, "A") == 0) {
        // A 先开 1 写，再开 2 读
        fd_write = open(FIFO_1, O_WRONLY); 
        fd_read  = open(FIFO_2, O_RDONLY);
    } else {
        // B 先开 1 读，再开 2 写
        fd_read  = open(FIFO_1, O_RDONLY);
        fd_write = open(FIFO_2, O_WRONLY);
    }

    printf("连接成功！可以开始聊天了 (输入 exit 退出)。\n");

    // 3. 核心逻辑：Fork 读写分离
    pid_t pid = fork();

    if (pid < 0) {
        perror("Fork failed");
        exit(1);
    } 
    else if (pid == 0) {
        // ---------------- 子进程负责“接收消息” ----------------
        char read_buf[MAX_MSG];
        while (1) {
            memset(read_buf, 0, MAX_MSG);
            int bytes_read = read(fd_read, read_buf, sizeof(read_buf) - 1);
            
            if (bytes_read <= 0) {
                printf("\n[系统提示] 对方已下线。\n");
                break; // 对方关闭了管道
            }
            printf("\n[对方]: %s", read_buf);
            printf("[%s]> ", role); // 恢复输入提示符
            fflush(stdout);
        }
        close(fd_read);
        exit(0); // 接收线程结束
    } 
    else {
        // ---------------- 父进程负责“发送消息” ----------------
        char write_buf[MAX_MSG];
        while (1) {
            printf("[%s]> ", role);
            fflush(stdout);
            
            // 从键盘读取输入
            if (fgets(write_buf, MAX_MSG, stdin) == NULL) break;

            // 如果输入了 exit，就退出循环
            if (strncmp(write_buf, "exit", 4) == 0) {
                break;
            }

            // 把键盘输入写进管道发给对方
            write(fd_write, write_buf, strlen(write_buf));
        }
        
        printf("[系统提示] 你退出了聊天。\n");
        close(fd_write);
        
        // 杀死还在等消息的子进程，并回收它
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
    }

    // 清理管道文件（可选，只让 A 删就行，避免冲突）
    if (strcmp(role, "A") == 0) {
        unlink(FIFO_1);
        unlink(FIFO_2);
    }

    return 0;
}