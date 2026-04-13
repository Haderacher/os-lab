#include <linux/init.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/pid.h>
#include <linux/rcupdate.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Kernel Developer");
MODULE_DESCRIPTION("A parameterized module to print a process tree");

// 1. 设置默认值 (init/systemd)
static int target_pid = 1;

// 2. 注册为模块参数，权限设为 0444 (只读，加载后可通过 sysfs 查看但不可改)
module_param(target_pid, int, 0444);
MODULE_PARM_DESC(target_pid, "Target PID to print its children tree (default: 1)");

static void print_process_tree(struct task_struct *task, int depth) {
    struct task_struct *child;
    char indent[64] = {0};
    int i;

    // 生成类似 pstree 的缩进前缀
    for (i = 0; i < depth && i < 15; i++) {
        strcat(indent, "  |-- ");
    }

    // 打印当前节点
    printk(KERN_INFO "%s%s (PID: %d)\n", indent, task->comm, task->pid);

    // 核心逻辑：遍历当前进程的所有子进程
    // &task->children 是链表头，sibling 是子进程挂载到这个链表上的节点
    // 宏会遍历 task->children 链表中的所有项，针对每个项，通过 sibling 偏移找
    // 到对应的 task_struct 结构体，并将其地址赋给 child 变量，然后执行循环体的代码。
    list_for_each_entry(child, &task->children, sibling) {
        print_process_tree(child, depth + 1);
    }
}

// 模块初始化函数
static int __init pstree_init(void) {
    struct task_struct *task;

    printk(KERN_INFO "--- 进程树追踪模块已加载 (目标 PID: %d) ---\n", target_pid);

    // 开启 RCU 读锁：在遍历时防止其他 CPU 突然销毁这些进程
    rcu_read_lock();
    
    // 根据 PID 获取对应的 task_struct
    task = pid_task(find_vpid(target_pid), PIDTYPE_PID);
    
    if (!task) {
        printk(KERN_ERR "错误：在当前系统中找不到 PID 为 %d 的进程。\n", target_pid);
        rcu_read_unlock();
        return -ESRCH; // 返回“无此进程”错误码
    }

    printk(KERN_INFO "成功找到根节点，开始向下追踪子进程树...\n");
    print_process_tree(task, 0);

    // 释放 RCU 读锁
    rcu_read_unlock();

    return 0;
}

// 模块卸载函数
static void __exit pstree_exit(void) {
    printk(KERN_INFO "--- 进程树追踪模块已安全卸载 ---\n");
}

module_init(pstree_init);
module_exit(pstree_exit);