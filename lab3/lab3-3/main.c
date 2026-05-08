#include "common.h"

/**
sender1 线程:运行函数sender1，它创建一个消息队列，然后等待用户通过终端输入一串字符，
并将这串字符通过消息队列发送给receiver 线程
可循环发送多个消息，直到用户输入“exit”为止，表示它不再发送消息，
最后向receiver 线程发送消息“end1”并且等待 receiver 的应答，
等到应答消息后，将接收到的应答信息显示在终端屏幕上，结束线程的运行。 
*/

void *sender1(void *arg) {
    (void)arg;
    int mq;
    struct msg_st buf;
    ssize_t bytes_read;

    // open the queue
    // IPC_CREAT = Create key if key does not exist.
    mq = msgget((key_t) QUEUE_ID, 0666 | IPC_CREAT);
    CHECK((key_t) -1 != mq);

    // 读者写者：Sender1和sender2之间属于互斥关系，两者竞争w_mutex，
    // sender和receiver之间属于协作式同步关系，通过snd_dp和rcv_dp两个信号量完成控制台打印的同步。
    // 生产者消费者：empty/full 是为了解决生产者-消费者中的容量同步问题。防止越界和空取。

    do {
        P(w_mutex);
        P(snd_dp);
        printf("sender1> ");
        V(rcv_dp);
        fflush(stdout);
        fgets(buf.buffer, BUFSIZ, stdin);
        buf.message_type = snd_to_rcv1;
        /* send the message */
        P(empty);
        CHECK(0 <= msgsnd(mq, (void*)&buf, MAX_SIZE, 0));
        V(full);
        V(w_mutex);
        printf("\n");
     } while (strncmp(buf.buffer, MSG_STOP, strlen(MSG_STOP)));

    /* wait for response */
    P(over);
    bytes_read = msgrcv(mq, (void *) &buf, MAX_SIZE, rcv_to_snd1, 0);
    CHECK(bytes_read >= 0);
    printf("%s", buf.buffer);
    printf("--------------------------------------------\n");
    V(snd_dp);
    pthread_exit(NULL);
}

/**
 * @brief Send message to receiver.
 * @return
 */
void *sender2(void *arg) {
    (void)arg;
    int mq;
    struct msg_st buf;
    ssize_t bytes_read;

    /* open the mail queue */
    mq = msgget((key_t) QUEUE_ID, 0666 | IPC_CREAT);
    CHECK((key_t) -1 != mq);

    do {
        P(w_mutex);
        P(snd_dp);
        printf("sender2> ");
        V(rcv_dp);
        fflush(stdout);
        fgets(buf.buffer, BUFSIZ, stdin);
        buf.message_type = snd_to_rcv2;
        /* send the message */
        P(empty);
        CHECK(0 <= msgsnd(mq, (void *) &buf, MAX_SIZE, 0));
        V(full);
        V(w_mutex);
        printf("\n");
     } while (strncmp(buf.buffer, MSG_STOP, strlen(MSG_STOP)));

    /* wait for response */
    P(over);
    bytes_read = msgrcv(mq, (void *) &buf, MAX_SIZE, rcv_to_snd2, 0);
    CHECK(bytes_read >= 0);
    printf("%s", buf.buffer);
    printf("--------------------------------------------\n");
    V(snd_dp);
    pthread_exit(NULL);
}

/**
 * @brief Receive message from sender, and response when sender exit.
 * @return
 */
void *receiver(void *arg) {
    (void)arg;
    struct msg_st buf, over1, over2;
    int mq, must_stop = 2;
    struct msqid_ds t;
    over1.message_type = 3;
    strcpy(over1.buffer, "over1\n");
    over2.message_type = 4;
    strcpy(over2.buffer, "over2\n");

    /* open the mail queue */
    mq = msgget((key_t) QUEUE_ID, 0666 | IPC_CREAT);
    CHECK((key_t) -1 != mq);

    do {
        ssize_t bytes_read, bytes_write;
        /* receive the message */
        P(full);
        bytes_read = msgrcv(mq, (void *) &buf, MAX_SIZE, 0, 0);
        V(empty);
        CHECK(bytes_read >= 0);
        if (!strncmp(buf.buffer, MSG_STOP, strlen(MSG_STOP))) {
            if (buf.message_type == 1) {
                bytes_write = msgsnd(mq, (void *) &over1, MAX_SIZE, 0);
                CHECK(bytes_write >= 0);
                V(over);
                must_stop--;
            } else if (buf.message_type == 2) {
                bytes_write = msgsnd(mq, (void *) &over2, MAX_SIZE, 0);
                CHECK(bytes_write >= 0);
                V(over);
                must_stop--;
            }
        } else {
            P(rcv_dp);
            printf("Received%d: %s", buf.message_type, buf.buffer);
            printf("--------------------------------------------\n");
            V(snd_dp);
        }
    } while (must_stop);


    /* cleanup */
    P(snd_dp);
    CHECK(!msgctl(mq, IPC_RMID, &t));
    pthread_exit(NULL);
}

int main(int argc, char **argv) {
    pthread_t t1, t2, t3;
    int state;

    // semaphore snd_dp = 1
    sem_init(&snd_dp, 1, 1);
    // semaphore rcv_dp = 0
    sem_init(&rcv_dp, 1, 0);
    // semaphore empty = 10
    sem_init(&empty, 1, 10);
    // semaphore full = 0
    sem_init(&full, 1, 0);
    // semaphore w_mutex = 1
    sem_init(&w_mutex, 1, 1);
    // semaphore over = 0
    sem_init(&over, 1, 0);

    state = pthread_create(&t1, NULL, receiver, NULL);
    CHECK(state == 0);
    state = pthread_create(&t3, NULL, sender1, NULL);
    CHECK(state == 0);
    state = pthread_create(&t2, NULL, sender2, NULL);
    CHECK(state == 0);

    pthread_join(t3, NULL);
    pthread_join(t2, NULL);
    pthread_join(t1, NULL);
    return 0;
}
