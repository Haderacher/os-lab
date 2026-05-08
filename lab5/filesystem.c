#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ================= 数据结构定义 (严格按照教材) =================
#define BLOCKSIZE 1024      // 磁盘块大小1KB
#define SIZE 1024000        // 虚拟磁盘空间大小 (1000个块)
#define END 65535           // FAT中的文件结束标志
#define FREE 0              // FAT中盘块空闲标志
#define ROOTBLOCKNUM 2      // 根目录初始所占盘块总数 (实验中设为固定起始块)
#define MAXOPENFILE 10      // 最多同时打开文件个数

// 文件控制块 FCB (32字节)
typedef struct FCB {
    char filename[8];       // 文件名
    char exname[3];         // 文件扩展名
    unsigned char attribute;// 文件属性字段：0表示目录文件，1表示数据文件
    unsigned short time;    // 文件创建时间
    unsigned short date;    // 文件创建日期
    unsigned short first;   // 文件起始盘块号
    unsigned long length;   // 文件长度(字节数)
    char free;              // 目录项是否为空：0为空，1为已分配
} fcb;

// 文件分配表 FAT (每项2字节)
typedef struct FAT {
    unsigned short id;
} fat;

// 用户打开文件表 USEROPEN
typedef struct USEROPEN {
    char filename[8];
    char exname[3];
    unsigned char attribute;
    unsigned short time;
    unsigned short date;
    unsigned short first;
    unsigned long length;
    char free;
    // 下面是动态信息
    char dir[80];           // 打开文件所在路径
    int count;              // 读写指针的位置
    char fcbstate;          // FCB是否被修改，1修改，0未修改
    char topenfile;         // 表项是否为空，0空，1占用
} useropen;

// 引导块 BLOCK0
typedef struct BLOCK0 {
    char information[200];  // 描述信息
    unsigned short root;    // 根目录文件的起始盘块号
    unsigned char *startblock; // 虚拟磁盘上数据区开始位置
} block0;

// ================= 全局变量 =================
unsigned char *myvhard;                 // 指向虚拟磁盘的起始地址
useropen openfilelist[MAXOPENFILE];     // 用户打开文件表数组
int curdir;                             // 当前目录的文件描述符fd
char currentdir[80];                    // 记录当前目录的路径名
unsigned char *startp;                  // 记录数据区开始位置

// ================= 函数声明 =================
void startsys();
void my_format();
void my_cd(char *dirname);
void my_mkdir(char *dirname);
void my_rmdir(char *dirname);
void my_ls();
int my_create(char *filename);
void my_rm(char *filename);
int my_open(char *filename);
void my_close(int fd);
int my_write(int fd);
int do_write(int fd, char *text, int len, char wstyle);
int my_read(int fd, int len);
int do_read(int fd, int len, char *text);
void my_exitsys();
void my_showfat(); // 自定义：打印FAT表 (PPT要求)

// 工具函数
int get_free_openfilelist();
unsigned short get_free_block();
void set_fcb_time(fcb *f);

// ================= 工具函数实现 =================

// 获取当前时间和日期，填入FCB
void set_fcb_time(fcb *f) {
    time_t rawtime;
    struct tm *timeinfo;
    time(&rawtime);
    timeinfo = localtime(&rawtime);
    // 简单模拟存储，实际FAT时间格式需要位操作，这里简化为易读形式的低位截取
    f->date = (timeinfo->tm_year % 100) * 10000 + (timeinfo->tm_mon + 1) * 100 + timeinfo->tm_mday;
    f->time = timeinfo->tm_hour * 100 + timeinfo->tm_min;
}

// 寻找空闲的FAT盘块
unsigned short get_free_block() {
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE); // FAT1 起始位置
    for (int i = 6; i < 1000; i++) { // 0-5已被系统和根目录占用
        if (fat1[i].id == FREE) {
            return i;
        }
    }
    return END;
}

// 寻找空的打开文件表项
int get_free_openfilelist() {
    for (int i = 0; i < MAXOPENFILE; i++) {
        if (openfilelist[i].topenfile == 0) {
            return i;
        }
    }
    return -1;
}

// ================= 核心系统函数实现 =================

void my_format() {
    printf("正在格式化磁盘...\n");
    // 1. 初始化引导块 BLOCK0 (块0)
    block0 *b0 = (block0 *)myvhard;
    strcpy(b0->information, "My FAT File System V1.0");
    b0->root = 5; // 根目录起始块设为5
    b0->startblock = myvhard + 5 * BLOCKSIZE;
    startp = b0->startblock;

    // 2. 初始化 FAT1 和 FAT2 (块1,2 和 块3,4)
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    fat *fat2 = (fat *)(myvhard + 3 * BLOCKSIZE);
    for (int i = 0; i < 1000; i++) {
        if (i < 5) fat1[i].id = END;     // 0引导块, 1-4 FAT表
        else if (i == 5) fat1[i].id = END; // 5是根目录，暂占1块
        else fat1[i].id = FREE;
        fat2[i].id = fat1[i].id; // 备份
    }

    // 3. 初始化根目录 (块5)
    fcb *root_ptr = (fcb *)(myvhard + 5 * BLOCKSIZE);
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        root_ptr[i].free = 0; // 清空所有目录项
    }

    // 创建 "." 和 ".." 目录项
    strcpy(root_ptr[0].filename, ".");
    root_ptr[0].attribute = 0;
    set_fcb_time(&root_ptr[0]);
    root_ptr[0].first = 5;
    root_ptr[0].length = 2 * sizeof(fcb);
    root_ptr[0].free = 1;

    strcpy(root_ptr[1].filename, "..");
    root_ptr[1].attribute = 0;
    set_fcb_time(&root_ptr[1]);
    root_ptr[1].first = 5;
    root_ptr[1].length = 2 * sizeof(fcb);
    root_ptr[1].free = 1;

    printf("格式化完成！\n");
}

void startsys() {
    // 申请 1024000 字节内存作为模拟磁盘
    myvhard = (unsigned char *)malloc(SIZE);
    memset(myvhard, 0, SIZE);

    // 尝试读取已存在的磁盘文件
    FILE *fp = fopen("myfs.img", "rb");
    if (fp != NULL) {
        fread(myvhard, SIZE, 1, fp);
        fclose(fp);
        printf("成功加载磁盘文件 myfs.img。\n");
    } else {
        printf("未找到已有的磁盘文件，准备进行初次格式化。\n");
        my_format();
    }

    // 初始化用户打开文件表
    for (int i = 0; i < MAXOPENFILE; i++) {
        openfilelist[i].topenfile = 0;
    }

    // 将根目录（块5）装入 openfilelist[0]
    fcb *root_fcb = (fcb *)(myvhard + 5 * BLOCKSIZE);
    strcpy(openfilelist[0].filename, "root");
    openfilelist[0].attribute = 0;
    openfilelist[0].first = 5;
    openfilelist[0].length = root_fcb[0].length;
    openfilelist[0].free = 1;
    openfilelist[0].dir[0] = '\0';
    openfilelist[0].count = 0;
    openfilelist[0].fcbstate = 0;
    openfilelist[0].topenfile = 1;

    curdir = 0; // 当前目录描述符设为0
    strcpy(currentdir, "/root/");
}

void my_exitsys() {
    // 将内存中的数据写回文件
    FILE *fp = fopen("myfs.img", "wb");
    if (fp != NULL) {
        fwrite(myvhard, SIZE, 1, fp);
        fclose(fp);
        printf("文件系统已安全保存到 myfs.img。\n");
    }
    free(myvhard);
    printf("退出文件系统。\n");
}

// 打印FAT表 (PPT要求功能)
void my_showfat() {
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    printf("FAT表前50项内容(16进制显示):\n");
    for (int i = 0; i < 50; i++) {
        printf("%04X ", fat1[i].id);
        if ((i + 1) % 16 == 0) printf("\n"); // 每行16项
    }
    printf("\n");
}

void my_ls() {
    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    printf("\n%-12s %-8s %-10s %-8s\n", "文件名", "类型", "大小(B)", "起始块");
    printf("--------------------------------------------\n");

    // 遍历当前目录所在的块（这里简化为单块目录）
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1) {
            printf("%-12s %-8s %-10ld %-8d\n", 
                dir_ptr[i].filename, 
                dir_ptr[i].attribute == 0 ? "<DIR>" : "<FILE>", 
                dir_ptr[i].length, 
                dir_ptr[i].first);
        }
    }
    printf("\n");
}

void my_mkdir(char *dirname) {
    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    // 检查重名及寻找空闲目录项
    int free_fcb_index = -1;
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, dirname) == 0 && dir_ptr[i].attribute == 0) {
            printf("错误：目录已存在！\n");
            return;
        }
        if (dir_ptr[i].free == 0 && free_fcb_index == -1) {
            free_fcb_index = i; // 记住第一个空闲位置
        }
    }

    if (free_fcb_index == -1) {
        printf("错误：当前目录已满！\n");
        return;
    }

    // 分配新盘块
    unsigned short new_block = get_free_block();
    if (new_block == END) {
        printf("错误：磁盘空间已满！\n");
        return;
    }

    // 更新FAT表
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    fat *fat2 = (fat *)(myvhard + 3 * BLOCKSIZE);
    fat1[new_block].id = END;
    fat2[new_block].id = END;

    // 填写父目录中的FCB
    strcpy(dir_ptr[free_fcb_index].filename, dirname);
    dir_ptr[free_fcb_index].attribute = 0; // 0代表目录
    set_fcb_time(&dir_ptr[free_fcb_index]);
    dir_ptr[free_fcb_index].first = new_block;
    dir_ptr[free_fcb_index].length = 2 * sizeof(fcb); // 初始有.和..
    dir_ptr[free_fcb_index].free = 1;

    // 更新当前目录的大小
    openfilelist[curdir].length += sizeof(fcb);
    openfilelist[curdir].fcbstate = 1;

    // 在新盘块中建立 "." 和 ".."
    fcb *new_dir_ptr = (fcb *)(myvhard + new_block * BLOCKSIZE);
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) new_dir_ptr[i].free = 0;

    strcpy(new_dir_ptr[0].filename, ".");
    new_dir_ptr[0].attribute = 0;
    new_dir_ptr[0].first = new_block;
    new_dir_ptr[0].length = 2 * sizeof(fcb);
    new_dir_ptr[0].free = 1;

    strcpy(new_dir_ptr[1].filename, "..");
    new_dir_ptr[1].attribute = 0;
    new_dir_ptr[1].first = current_block; // 父目录块号
    new_dir_ptr[1].length = openfilelist[curdir].length;
    new_dir_ptr[1].free = 1;
}

void my_cd(char *dirname) {
    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, dirname) == 0 && dir_ptr[i].attribute == 0) {
            // 找到目录，更新当前目录信息
            openfilelist[curdir].first = dir_ptr[i].first;
            openfilelist[curdir].length = dir_ptr[i].length;
            
            // 更新路径提示符
            if (strcmp(dirname, "..") == 0) {
                // 退回上一级简单处理截断字符串 (针对/root/dir1/格式)
                int len = strlen(currentdir);
                if(len > 6) { // 保证不会退回根目录以上
                    currentdir[len-1] = '\0';
                    char *last_slash = strrchr(currentdir, '/');
                    if(last_slash != NULL) *(last_slash + 1) = '\0';
                }
            } else if (strcmp(dirname, ".") != 0) {
                strcat(currentdir, dirname);
                strcat(currentdir, "/");
            }
            return;
        }
    }
    printf("错误：系统找不到指定的路径。\n");
}

int my_create(char *filename) {
    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    int free_fcb_index = -1;
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, filename) == 0 && dir_ptr[i].attribute == 1) {
            printf("错误：文件已存在！\n");
            return -1;
        }
        if (dir_ptr[i].free == 0 && free_fcb_index == -1) {
            free_fcb_index = i;
        }
    }

    if (free_fcb_index == -1) {
        printf("错误：目录已满！\n");
        return -1;
    }

    // 为文件分配一个空闲块
    unsigned short new_block = get_free_block();
    if (new_block == END) {
        printf("错误：磁盘空间已满！\n");
        return -1;
    }

    // 更新FAT
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    fat *fat2 = (fat *)(myvhard + 3 * BLOCKSIZE);
    fat1[new_block].id = END;
    fat2[new_block].id = END;

    // 创建FCB
    strcpy(dir_ptr[free_fcb_index].filename, filename);
    dir_ptr[free_fcb_index].attribute = 1; // 1代表数据文件
    set_fcb_time(&dir_ptr[free_fcb_index]);
    dir_ptr[free_fcb_index].first = new_block;
    dir_ptr[free_fcb_index].length = 0;
    dir_ptr[free_fcb_index].free = 1;

    openfilelist[curdir].length += sizeof(fcb);
    return 1;
}

int my_open(char *filename) {
    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    // 寻找文件
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, filename) == 0 && dir_ptr[i].attribute == 1) {
            // 找空闲的打开文件表项
            int fd = get_free_openfilelist();
            if (fd == -1) {
                printf("错误：打开文件数量达到上限！\n");
                return -1;
            }
            
            // 复制FCB信息到打开文件表
            strcpy(openfilelist[fd].filename, dir_ptr[i].filename);
            openfilelist[fd].attribute = 1;
            openfilelist[fd].first = dir_ptr[i].first;
            openfilelist[fd].length = dir_ptr[i].length;
            openfilelist[fd].free = 1;
            strcpy(openfilelist[fd].dir, currentdir);
            openfilelist[fd].count = 0; // 读写指针指在开头
            openfilelist[fd].fcbstate = 0;
            openfilelist[fd].topenfile = 1;
            
            printf("文件 %s 打开成功，fd = %d\n", filename, fd);
            return fd;
        }
    }
    printf("错误：文件不存在！\n");
    return -1;
}

void my_close(int fd) {
    if (fd <= 0 || fd >= MAXOPENFILE || openfilelist[fd].topenfile == 0) {
        printf("错误：无效的文件描述符！\n");
        return;
    }
    
    // 如果修改过，需要更新父目录中的FCB
    if (openfilelist[fd].fcbstate == 1) {
        int current_block = openfilelist[curdir].first;
        fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
        for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
            if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, openfilelist[fd].filename) == 0) {
                dir_ptr[i].length = openfilelist[fd].length;
                dir_ptr[i].first = openfilelist[fd].first;
                break;
            }
        }
    }
    
    openfilelist[fd].topenfile = 0;
    printf("文件已关闭。\n");
}

int my_write(int fd) {
    if (fd <= 0 || fd >= MAXOPENFILE || openfilelist[fd].topenfile == 0) {
        printf("错误：无效的文件描述符！请先打开文件。\n");
        return -1;
    }

    printf("请输入要写入的内容 (以 'END' 独占一行作为结束标志):\n");
    char buffer[4096] = ""; // 临时缓冲区，支持跨扇区（这里设为4K足够模拟）
    char line[1024];
    while (1) {
        fgets(line, sizeof(line), stdin);
        if (strncmp(line, "END\n", 4) == 0) break;
        strcat(buffer, line);
    }

    int len = strlen(buffer);
    // 简单起见，这里采用截断写 (wstyle=1，覆盖原内容)
    return do_write(fd, buffer, len, 1);
}

// 实际写操作，支持跨越多个盘块 (核心难点)
int do_write(int fd, char *text, int len, char wstyle) {
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    fat *fat2 = (fat *)(myvhard + 3 * BLOCKSIZE);
    
    unsigned short block_num = openfilelist[fd].first;
    int offset = 0; // 当前写入文本的指针

    // 如果是截断写，清空原文件所占用的后续FAT链 (简单实现：假设都是写在第一个块开头)
    openfilelist[fd].count = 0; 
    
    while (len > 0) {
        char *block_ptr = (char *)(myvhard + block_num * BLOCKSIZE);
        
        // 计算本次可以在当前块写入的字节数
        int write_size = (len < BLOCKSIZE) ? len : BLOCKSIZE;
        
        // 写入数据
        memcpy(block_ptr, text + offset, write_size);
        offset += write_size;
        len -= write_size;
        openfilelist[fd].length += write_size;
        
        // 如果数据还没写完，需要分配新的盘块 (跨扇区核心逻辑)
        if (len > 0) {
            unsigned short next_block = fat1[block_num].id;
            if (next_block == END) {
                // 申请新块
                next_block = get_free_block();
                if (next_block == END) {
                    printf("磁盘空间不足，写入中断！\n");
                    break;
                }
                // 链接FAT表
                fat1[block_num].id = next_block;
                fat2[block_num].id = next_block;
                fat1[next_block].id = END;
                fat2[next_block].id = END;
            }
            block_num = next_block;
        }
    }
    
    openfilelist[fd].fcbstate = 1; // 标记修改
    printf("成功写入 %d 字节数据。\n", offset);
    return offset;
}

int my_read(int fd, int len) {
    if (fd <= 0 || fd >= MAXOPENFILE || openfilelist[fd].topenfile == 0) {
        printf("错误：无效的文件描述符！\n");
        return -1;
    }
    char buffer[4096] = {0};
    int read_len = do_read(fd, openfilelist[fd].length, buffer); // 默认读全文件
    if (read_len > 0) {
        printf("--- 文件内容开始 ---\n");
        printf("%s", buffer);
        if(buffer[strlen(buffer)-1] != '\n') printf("\n");
        printf("--- 文件内容结束 ---\n");
    }
    return read_len;
}

int do_read(int fd, int len, char *text) {
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    unsigned short block_num = openfilelist[fd].first;
    int offset = 0;
    
    int remain_len = openfilelist[fd].length; // 文件总长度

    while (remain_len > 0 && block_num != END) {
        char *block_ptr = (char *)(myvhard + block_num * BLOCKSIZE);
        int read_size = (remain_len < BLOCKSIZE) ? remain_len : BLOCKSIZE;
        
        memcpy(text + offset, block_ptr, read_size);
        offset += read_size;
        remain_len -= read_size;
        
        block_num = fat1[block_num].id; // 跟踪FAT链读取下一个盘块
    }
    text[offset] = '\0';
    return offset;
}

void my_rmdir(char *dirname) {
    if (strcmp(dirname, ".") == 0 || strcmp(dirname, "..") == 0) {
        printf("错误：不能删除系统保留目录 '.' 或 '..'！\n");
        return;
    }

    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    int target_index = -1;
    // 1. 在当前目录中寻找该目录项
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, dirname) == 0) {
            if (dir_ptr[i].attribute != 0) {
                printf("错误：%s 不是一个目录！\n", dirname);
                return;
            }
            target_index = i;
            break;
        }
    }

    if (target_index == -1) {
        printf("错误：找不到指定的目录 %s！\n", dirname);
        return;
    }

    // 2. 检查目标目录是否为空
    unsigned short target_first_block = dir_ptr[target_index].first;
    fcb *target_dir_ptr = (fcb *)(myvhard + target_first_block * BLOCKSIZE);
    int item_count = 0;
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (target_dir_ptr[i].free == 1) {
            item_count++;
        }
    }
    
    // 如果大于2，说明除了 . 和 .. 还有其他内容
    if (item_count > 2) {
        printf("错误：目录 %s 不为空，无法删除！\n", dirname);
        return;
    }

    // 3. 回收物理盘块 (清空 FAT 表)
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    fat *fat2 = (fat *)(myvhard + 3 * BLOCKSIZE);
    unsigned short current_b = target_first_block;
    while (current_b != END && current_b != FREE) {
        unsigned short next_b = fat1[current_b].id;
        fat1[current_b].id = FREE;  // FAT1 设为空闲
        fat2[current_b].id = FREE;  // 备份 FAT2 设为空闲
        current_b = next_b;
    }

    // 4. 清除父目录中的目录项并更新大小
    dir_ptr[target_index].free = 0;
    openfilelist[curdir].length -= sizeof(fcb);
    openfilelist[curdir].fcbstate = 1;

    printf("目录 %s 删除成功。\n", dirname);
}

void my_rm(char *filename) {
    int current_block = openfilelist[curdir].first;
    fcb *dir_ptr = (fcb *)(myvhard + current_block * BLOCKSIZE);
    
    int target_index = -1;
    // 1. 在当前目录中寻找该文件
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, filename) == 0) {
            if (dir_ptr[i].attribute != 1) {
                printf("错误：%s 是一个目录，请使用 rmdir 命令删除！\n", filename);
                return;
            }
            target_index = i;
            break;
        }
    }

    if (target_index == -1) {
        printf("错误：找不到指定的文件 %s！\n", filename);
        return;
    }

    // 2. 检查文件是否正在被打开使用
    for (int i = 0; i < MAXOPENFILE; i++) {
        // 条件：表项非空 && 文件名匹配 && 路径匹配
        if (openfilelist[i].topenfile == 1 && 
            strcmp(openfilelist[i].filename, filename) == 0 && 
            strcmp(openfilelist[i].dir, currentdir) == 0) {
            printf("错误：文件 %s 正在被打开使用，请先使用 close 命令关闭！\n", filename);
            return;
        }
    }

    // 3. 顺着 FAT 链回收所有物理盘块
    fat *fat1 = (fat *)(myvhard + BLOCKSIZE);
    fat *fat2 = (fat *)(myvhard + 3 * BLOCKSIZE);
    unsigned short current_b = dir_ptr[target_index].first;
    int block_freed = 0;
    
    while (current_b != END && current_b != FREE) {
        unsigned short next_b = fat1[current_b].id;
        fat1[current_b].id = FREE;  // 回收 FAT1
        fat2[current_b].id = FREE;  // 回收 FAT2
        current_b = next_b;
        block_freed++;
    }

    // 4. 清除父目录中的 FCB 目录项并更新大小
    dir_ptr[target_index].free = 0;
    openfilelist[curdir].length -= sizeof(fcb);
    openfilelist[curdir].fcbstate = 1;

    printf("文件 %s 删除成功 (共回收了 %d 个盘块)。\n", filename, block_freed);
}

// ================= 主函数 Shell =================
int main() {
    printf("==========================================\n");
    printf("欢迎使用基于内存模拟的简单FAT文件系统\n");
    printf("==========================================\n");
    
    startsys();
    
    char command[128];
    char cmd[32];
    char arg[64];
    
    while (1) {
        printf("[root@localhost %s]# ", currentdir);
        fgets(command, 128, stdin);
        command[strcspn(command, "\n")] = 0; // 去除换行符
        
        if (strlen(command) == 0) continue;
        
        // 解析命令
        memset(cmd, 0, sizeof(cmd));
        memset(arg, 0, sizeof(arg));
        sscanf(command, "%s %s", cmd, arg);
        
        if (strcmp(cmd, "ls") == 0) {
            my_ls();
        } 
        else if (strcmp(cmd, "mkdir") == 0) {
            if (strlen(arg) == 0) printf("用法: mkdir <目录名>\n");
            else my_mkdir(arg);
        }
        else if (strcmp(cmd, "cd") == 0) {
            if (strlen(arg) == 0) printf("用法: cd <目录名> 或 cd ..\n");
            else my_cd(arg);
        }
        else if (strcmp(cmd, "create") == 0) {
            if (strlen(arg) == 0) printf("用法: create <文件名>\n");
            else my_create(arg);
        }
        else if (strcmp(cmd, "open") == 0) {
            if (strlen(arg) == 0) printf("用法: open <文件名>\n");
            else my_open(arg);
        }
        else if (strcmp(cmd, "close") == 0) {
             if (strlen(arg) == 0) printf("用法: close <fd>\n");
             else my_close(atoi(arg));
        }
        else if (strcmp(cmd, "write") == 0) {
            if (strlen(arg) == 0) printf("用法: write <fd>\n");
            else my_write(atoi(arg));
        }
        else if (strcmp(cmd, "read") == 0) {
            if (strlen(arg) == 0) printf("用法: read <fd>\n");
            else my_read(atoi(arg), 1024);
        }
        else if (strcmp(cmd, "showfat") == 0) {
            my_showfat();
        }
        else if (strcmp(cmd, "format") == 0) {
            my_format();
        }
        else if (strcmp(cmd, "exit") == 0) {
            my_exitsys();
            break;
        }else if (strcmp(cmd, "rmdir") == 0) {
            if (strlen(arg) == 0) printf("用法: rmdir <目录名>\n");
            else my_rmdir(arg);
        }
        else if (strcmp(cmd, "rm") == 0) {
            if (strlen(arg) == 0) printf("用法: rm <文件名>\n");
            else my_rm(arg);
        }
        else {
            printf("未知命令！可用命令: ls, cd, mkdir, create, open, close, write, read, showfat, format, exit\n");
        }
    }
    return 0;
}
