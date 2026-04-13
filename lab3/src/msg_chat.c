#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/wait.h>

#define MAX_MSG 256
#define PROJECT_ID 'X' // 用于生成唯一键值的工程 ID

// 1. 定义消息的“包裹”结构体 (这是操作系统的硬性要求)
// 结构体的第一个成员必须是 long 类型的 mtype
struct msgbuf {
    long mtype;             // 消息接收者的专属编号 (1=A, 2=B, 3=C)
    char mtext[MAX_MSG];    // 消息的正文内容
};

int main(int argc, char *argv[]) {
    if (argc != 2 || (strcmp(argv[1], "A") != 0 && strcmp(argv[1], "B") != 0 && strcmp(argv[1], "C") != 0)) {
        printf("用法: %s A  或  %s B  或  %s C\n", argv[0], argv[0], argv[0]);
        return 1;
    }

    char *role = argv[1];
    long my_type, target1_type, target2_type;
    
    // 2. 身份与标签路由映射
    if (strcmp(role, "A") == 0) {
        my_type = 1; target1_type = 2; target2_type = 3;
    } else if (strcmp(role, "B") == 0) {
        my_type = 2; target1_type = 1; target2_type = 3;
    } else {
        my_type = 3; target1_type = 1; target2_type = 2;
    }

    // 3. 申请消息队列
    // ftok: 借助文件系统生成一个系统内唯一的 IPC 键值 (Key)
    key_t key = ftok("/tmp", PROJECT_ID);
    if (key == -1) { perror("ftok failed"); exit(1); }

    // msgget: 根据 Key 获取消息队列的 ID。IPC_CREAT|0666 表示没有就创建，有就直接获取。
    int msgid = msgget(key, 0666 | IPC_CREAT);
    if (msgid == -1) { perror("msgget failed"); exit(1); }

    printf("--- 欢迎来到 OS 消息队列群聊 (你是用户 %s) ---\n", role);
    printf("✅ 队列挂载成功！可以开始聊天了 (输入 exit 退出)。\n");

    // 4. Fork 实现读写分离
    pid_t pid = fork();

    if (pid < 0) {
        perror("Fork failed"); exit(1);
    } 
    else if (pid == 0) {
        // ---------------- 子进程负责：专门收取发给自己的快递 ----------------
        struct msgbuf recv_msg;
        while (1) {
            // msgrcv 核心参数：
            // msgid: 队列ID
            // my_type: 【关键】只收取标签等于 my_type 的消息！其他的看都不看！
            // 0: 如果没有 my_type 的消息，就阻塞在这里等。
            if (msgrcv(msgid, &recv_msg, sizeof(recv_msg.mtext), my_type, 0) == -1) {
                break; // 队列被销毁或出错时退出
            }
            
            // 清除输入提示符，打印收到的消息，再恢复提示符
            printf("\r\033[K%s", recv_msg.mtext); 
            printf("[%s]> ", role);
            fflush(stdout);
        }
        exit(0);
    } 
    else {
        // ---------------- 父进程负责：打包快递并发送给另外两人 ----------------
        struct msgbuf send_msg;
        char input_buf[MAX_MSG];
        
        while (1) {
            printf("[%s]> ", role);
            fflush(stdout);
            
            if (fgets(input_buf, MAX_MSG, stdin) == NULL) break;
            if (strncmp(input_buf, "exit", 4) == 0) break;

            // 格式化要发送的文本内容
            snprintf(send_msg.mtext, sizeof(send_msg.mtext), "[%s]: %s", role, input_buf);

            // 发送给目标 1
            send_msg.mtype = target1_type; // 贴上目标 1 的标签
            msgsnd(msgid, &send_msg, strlen(send_msg.mtext) + 1, 0); // 扔进队列

            // 发送给目标 2
            send_msg.mtype = target2_type; // 撕下旧标签，换上目标 2 的标签
            msgsnd(msgid, &send_msg, strlen(send_msg.mtext) + 1, 0); // 再次扔进队列
        }
        
        printf("[系统提示] 你退出了聊天室。\n");
        
        // 结束读消息的子进程
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);

        // 可选清理逻辑：只有 A 退出时负责把整个驿站炸掉 (销毁消息队列)
        // 在真实的分布式系统里，队列生命周期通常由外部服务管理
        if (strcmp(role, "A") == 0) {
            msgctl(msgid, IPC_RMID, NULL);
            printf("[系统提示] 消息队列已销毁。\n");
        }
    }

    return 0;
}