// 1. 试验阻塞型读写过程中的各种情况
// 2. 测试管道的默认大小
// 3. 利用POSIX信号量机制实现进程间对管道的互斥访问。

//管道内置了自动的同步机制，这让编程变得简单：
// 读阻塞：如果管道里没数据，读进程（Reader）会自动“睡觉”（等待），直到有数据进来。
// 写阻塞：如果管道满了（通常是 64KB），写进程（Writer）也会“睡觉”，直到读进程腾出空间。

// 匿名管道 (Anonymous Pipe)：主要用于有亲缘关系（父子进程）之间的通信。
// 有名管道 (Named Pipe / FIFO)：它在文件系统中有一个真实的文件名（用 mkfifo 创建）。即便没有亲缘关系的两个进程，只要知道路径，也能通过它像读写文件一样聊天。

#include <errno.h>
#include <fcntl.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define BUF_MAX_SIZE 8192
// #x 是字符串化操作符，在宏里把参数转换成字符串。
#define CHECK(x)                                            \
    do {                                                    \
        if (!(x)) {                                         \
            fprintf(stderr, "%s:%d: ", __func__, __LINE__); \
            perror(#x);                                     \
            exit(-1);                                       \
        }                                                   \
    } while (0)

int main(int argc, char **argv) {
    int pipefd[2], pid, i = 0;
    int flag = 0;
    ssize_t n;
    char buf[BUF_MAX_SIZE];
    char str[BUF_MAX_SIZE];

    // define three semaphores to control the order of writing and reading
    // write_mutex = 0
    // read_mutex1 = 0
    // read_mutex2 = 0
    sem_t *write_mutex;
    sem_t *read_mutex1;
    sem_t *read_mutex2;
    write_mutex = sem_open("pipe_test_wm", O_CREAT | O_RDWR, 0666, 0);
    read_mutex1 = sem_open("pipe_test_rm_1", O_CREAT | O_RDWR, 0666, 0);
    read_mutex2 = sem_open("pipe_test_rm_2", O_CREAT | O_RDWR, 0666, 0);

    // initialize the buffers
    memset(buf, 0, BUF_MAX_SIZE);
    memset(str, 0, BUF_MAX_SIZE);

    CHECK(pipe(pipefd) >= 0);
    CHECK((pid = fork()) >= 0);

    // child process 1: write to the pipe until it is full
    if (pid == 0) {
        int count = 0;
        // close the read end of the pipe
        close(pipefd[0]);
        // read the file flags
        // F_GETFL = FILE GET FLAGS
        int flags = fcntl(pipefd[1], F_GETFL);
        // set the write end of the pipe to non-blocking mode to avoid blocking when the pipe is full
        // F_SETFL = FILE SET FLAGS, O_NONBLOCK = NON BLOCKING
        // because we need to test the maximum size of the pipe, so we need to set unblocking mode to avoid blocking when the pipe is full
        fcntl(pipefd[1], F_SETFL, flags | O_NONBLOCK);
        // write to the pipe until it is full, and count the number of writes
        while (!flag) {
            n = write(pipefd[1], buf, BUF_MAX_SIZE);
            if (n == -1) {
                flag = 1;
            } else {
                count++;
                printf("children 1 write %dB\n", n);
            }
        }
        printf("space = %dKB\n", (count * BUF_MAX_SIZE) / 1024);
        exit(0);
    }

    // ################################################
    // child process 2: 1. wait `write_mutex`
    //                  2. write to the pipe
    //                  3. post `write_mutex`
    //                  3. post `read_mutex1`
    // ################################################
    CHECK((pid = fork()) >= 0);
    if (pid == 0) {
        sem_wait(write_mutex);
        close(pipefd[0]);
        n = write(pipefd[1], "This is the second children.\n", 29);
        printf("children 2 write %dB\n", n);
        sem_post(write_mutex);
        sem_post(read_mutex1);
        exit(0);
    }

    // ################################################
    // child process 3: 1. wait `write_mutex`
    //                  2. write to the pipe
    //                  3. post `write_mutex`
    //                  3. post `read_mutex2`
    // ################################################
    CHECK((pid = fork()) >= 0);
    if (pid == 0) {
        sem_wait(write_mutex);
        close(pipefd[0]);
        n = write(pipefd[1], "This is the third children.\n", 28);
        printf("children 3 write %dB\n", n);
        sem_post(write_mutex);
        sem_post(read_mutex2);
        exit(0);
    }

    // ################################################
    // parent process:
    // ################################################
    // wait until child process 1 end
    wait(0);
    // close the write end of the pipe
    close(pipefd[1]);
    // read the file flags
    int flags = fcntl(pipefd[0], F_GETFL);
    // set the read end of the pipe to non-blocking mode
    fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
    while (!flag) {
        n = read(pipefd[0], str, BUF_MAX_SIZE);
        if (n == -1) {
            flag = 1;
        } else {
            printf("%dB read\n", n);
        }
    }

    sem_post(write_mutex);
    sem_wait(read_mutex1);
    sem_wait(read_mutex2);
    n = read(pipefd[0], str, BUF_MAX_SIZE);
    printf("%dB read\n", n);
    for (i = 0; i < n; i++) {
        printf("%c", str[i]);
    }

    sem_close(write_mutex);
    sem_close(read_mutex1);
    sem_close(read_mutex2);
    sem_unlink("pipe_test_wm");
    sem_unlink("pipe_test_rm_1");
    sem_unlink("pipe_test_rm_2");
    return 0;
}