#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/wait.h>

#define MAX_MSG 256
#define PROJECT_ID 'S'

// 1. 定义共享内存的“地图”（内存布局）
struct shared_data {
    int a_has_msg;          // 标志位：1 表示 A 刚刚写了新消息，0 表示空闲
    char a_msg[MAX_MSG];    // A 写给 B 的消息内容
    
    int b_has_msg;          // 标志位：1 表示 B 刚刚写了新消息，0 表示空闲
    char b_msg[MAX_MSG];    // B 写给 A 的消息内容
};

int main(int argc, char *argv[]) {
    if (argc != 2 || (strcmp(argv[1], "A") != 0 && strcmp(argv[1], "B") != 0)) {
        printf("用法: %s A  或  %s B\n", argv[0], argv[0]);
        return 1;
    }

    char *role = argv[1];

    // 2. 申请共享内存
    key_t key = ftok("/tmp", PROJECT_ID);
    if (key == -1) { perror("ftok failed"); exit(1); }

    // shmget: 申请一块足够装下 shared_data 结构体的内存
    int shmid = shmget(key, sizeof(struct shared_data), 0666 | IPC_CREAT);
    if (shmid == -1) { perror("shmget failed"); exit(1); }

    // 3. 映射共享内存 (挂载到当前进程的地址空间)
    // shmat (Shared Memory Attach) 返回的是这块内存的首地址
    void *shm_ptr = shmat(shmid, NULL, 0);
    if (shm_ptr == (void *)-1) { perror("shmat failed"); exit(1); }

    // 把 void 指针强制转换为我们的结构体指针，这样操作起来就像操作普通结构体一样简单！
    struct shared_data *shared = (struct shared_data *)shm_ptr;

    // 可选：让 A 启动时清空一下内存的残存数据
    if (strcmp(role, "A") == 0) {
        memset(shared, 0, sizeof(struct shared_data));
    }

    printf("--- 欢迎来到 OS 共享内存聊天室 (你是用户 %s) ---\n", role);
    printf("✅ 内存映射成功！可以开始聊天了 (输入 exit 退出)。\n");

    // 4. Fork 实现读写分离
    pid_t pid = fork();

    if (pid < 0) {
        perror("Fork failed"); exit(1);
    } 
    else if (pid == 0) {
        // ---------------- 子进程负责：盯着对方的标志位“读”消息 ----------------
        while (1) {
            if (strcmp(role, "A") == 0) {
                // 如果我是 A，我盯着 b_has_msg 看
                if (shared->b_has_msg == 1) {
                    printf("\r\033[K[B]: %s[%s]> ", shared->b_msg, role);
                    fflush(stdout);
                    shared->b_has_msg = 0; // 读完后，把标志位清零，告诉 B 可以发下一条了
                }
            } else {
                // 如果我是 B，我盯着 a_has_msg 看
                if (shared->a_has_msg == 1) {
                    printf("\r\033[K[A]: %s[%s]> ", shared->a_msg, role);
                    fflush(stdout);
                    shared->a_has_msg = 0; 
                }
            }
            // ⚠️ 极其关键：稍微睡一会儿 (50毫秒)，不要让 CPU 跑到 100% (这叫忙等待缓解)
            usleep(50000); 
        }
    } 
    else {
        // ---------------- 父进程负责：向自己的写字板“写”消息 ----------------
        char input_buf[MAX_MSG];
        
        while (1) {
            printf("[%s]> ", role);
            fflush(stdout);
            
            if (fgets(input_buf, MAX_MSG, stdin) == NULL) break;
            if (strncmp(input_buf, "exit", 4) == 0) break;

            if (strcmp(role, "A") == 0) {
                // 写入数据到 A 的区域
                strncpy(shared->a_msg, input_buf, MAX_MSG);
                shared->a_has_msg = 1; // 举起标志牌：我写好啦！
            } else {
                // 写入数据到 B 的区域
                strncpy(shared->b_msg, input_buf, MAX_MSG);
                shared->b_has_msg = 1; 
            }
        }
        
        printf("[系统提示] 你退出了聊天室。\n");
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);

        // 5. 解除映射 (shmdt - Shared Memory Detach)
        // 就像拔出 U 盘一样，告诉操作系统我不用这块内存了
        shmdt(shm_ptr);

        // 6. 销毁共享内存 (只有 A 负责销毁)
        // 注意：如果不手动销毁，这块内存在电脑重启前会一直存在！
        if (strcmp(role, "A") == 0) {
            shmctl(shmid, IPC_RMID, NULL);
            printf("[系统提示] 共享内存已被彻底销毁。\n");
        }
    }

    return 0;
}