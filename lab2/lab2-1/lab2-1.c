#include <linux/init.h>
#include <linux/module.h>
#include <linux/sched.h>         // 包含 task_struct 的定义
#include <linux/sched/signal.h>  // 包含 for_each_process 宏的定义 (现代内核必需)

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("A parameterless module to list all kernel threads");

// 模块加载时执行
static int __init list_kthreads_init(void) {
    struct task_struct *task;
    int count = 0;

    printk(KERN_INFO "开始扫描并输出内核线程信息\n");

    for_each_process(task) {
        // 判断 task_struct 中的 flags 是否包含 PF_KTHREAD 标志
        if (task->flags & PF_KTHREAD) {
            printk(KERN_INFO "内核线程 -> PID: %-5d | 名称: %s\n", task->pid, task->comm);
            count++;
        }
    }

    printk(KERN_INFO "--- 扫描完毕，共发现 %d 个内核线程 ---\n", count);
    return 0; 
}

// 模块卸载时执行
static void __exit list_kthreads_exit(void) {
    printk(KERN_INFO "内核线程扫描模块已安全卸载。\n");
}

module_init(list_kthreads_init);
module_exit(list_kthreads_exit);