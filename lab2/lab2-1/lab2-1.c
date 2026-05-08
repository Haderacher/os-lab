#include "linux/rcupdate.h"
#include <linux/init.h>
#include <linux/module.h>
#include <linux/sched.h>         // 包含 task_struct 的定义
#include <linux/sched/signal.h>  // 包含 for_each_process 宏的定义 (现代内核必需)

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Haderacher");
MODULE_DESCRIPTION("A parameterless module to list all kernel threads");

static int __init list_kthreads_init(void) {
    struct task_struct *task;
    int count = 0;

    printk(KERN_INFO "开始扫描并输出内核线程信息\n");

    rcu_read_lock();
    for_each_process(task) {
        if (task->flags & PF_KTHREAD) {
            printk(KERN_INFO "内核线程 -> PID: %-5d | 名称: %s\n", task->pid, task->comm);
            count++;
        }
    }
    rcu_read_unlock();

    printk(KERN_INFO "--- 扫描完毕，共发现 %d 个内核线程 ---\n", count);
    return 0; 
}

static void __exit list_kthreads_exit(void) {
    printk(KERN_INFO "内核线程扫描模块已安全卸载。\n");
}

module_init(list_kthreads_init);
module_exit(list_kthreads_exit);