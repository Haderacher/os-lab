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

// 索引块结构：一个块可以存储 1024/2 = 512 个数据块地址
typedef struct {
    unsigned short block_addr[BLOCKSIZE / sizeof(unsigned short)];
} index_block;

// 文件控制块 FCB (32字节)
typedef struct FCB {
    char filename[8];       // 文件名
    char exname[3];         // 文件扩展名
    unsigned char attribute;// 文件属性字段：0表示目录文件，1表示数据文件
    unsigned short time;    // 文件创建时间
    unsigned short date;    // 文件创建日期
    unsigned short first;   // 文件起始盘块号(索引分配中，这指向索引块地址)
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
    unsigned char* startblock; // 虚拟磁盘上数据区开始位置
} block0;

// ================= 全局变量 =================
unsigned char* myvhard;                 // 指向虚拟磁盘的起始地址
useropen openfilelist[MAXOPENFILE];     // 用户打开文件表数组
int curdir;                             // 当前目录的文件描述符
char currentdir[80];                    // 记录当前目录的路径名
unsigned char* startp;                  // 记录数据区开始位置

// ================= 函数声明 =================
void startsys();
void my_format();
void my_cd(char* dirname);
void my_mkdir(char* dirname);
void my_rmdir(char* dirname);
void my_ls();
int my_create(char* filename);
void my_rm(char* filename);
int my_open(char* filename);
void my_close(int fd);
int my_write(int fd);
int do_write(int fd, char* text, int len, char wstyle);
int my_read(int fd, int start_pos, int read_len);
int do_read(int fd, int len, char* text);
void my_exitsys();
void my_showfat(); // 自定义：打印FAT表 (PPT要求)

// 工具函数
int get_free_openfilelist();
unsigned short get_free_block();
void set_fcb_time(fcb* f);

// ================= 工具函数实现 =================

// 获取当前时间和日期，填入FCB
void set_fcb_time(fcb* f) {
    time_t rawtime;          // 定义一个变量存秒数
    struct tm* timeinfo;     // 定义一个专门存年月日的结构体

    time(&rawtime);          // time(): 获得从 1970年 到现在的“总秒数”
    timeinfo = localtime(&rawtime); // localtime(): 把总秒数翻译成我们人类看得懂的年月日时分秒

    // 为了节省硬盘空间，FAT系统通常会把时间压缩。
    // 我们这里做了一个简单的数学压缩：
    // 比如 2024年10月25日，压缩成 (24*10000) + (10*100) + 25 = 241025 这个整数存进 FCB
    f->date = (timeinfo->tm_year % 100) * 10000 + (timeinfo->tm_mon + 1) * 100 + timeinfo->tm_mday;

    // 小时和分钟也同理，比如 14:30 压缩成 1430
    f->time = timeinfo->tm_hour * 100 + timeinfo->tm_min;
}

// 寻找空闲的FAT盘块
unsigned short get_free_block() {
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE); // FAT1 起始位置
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
    printf("正在以[索引分配]模式格式化虚拟磁盘...\n");

    // 1. 虚拟磁盘空间全清零
    memset(myvhard, 0, SIZE);

    // 2. 初始化引导块 (Block 0)
    block0* b0 = (block0*)myvhard;
    strcpy(b0->information, "Indexed File System V1.0");
    b0->root = 5; // 根目录的索引块设定在第 5 块
    b0->startblock = myvhard + 6 * BLOCKSIZE; // 数据区起点
    startp = b0->startblock;

    // 3. 初始化 FAT 表 (Block 1-4) —— 此时作为位图/空闲表
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    fat* fat2 = (fat*)(myvhard + 3 * BLOCKSIZE);

    for (int i = 0; i < 1000; i++) {
        if (i <= 6) {
            // 0:引导块, 1-2:FAT1, 3-4:FAT2, 5:根索引块, 6:根数据块
            // 这些块在初始化时就被系统永久占用
            fat1[i].id = END;
        }
        else {
            fat1[i].id = FREE; // 其余块全部标记为空闲
        }
        fat2[i].id = fat1[i].id; // 同步备份表
    }

    // 4. 初始化根目录的【索引块】 (Block 5)
    index_block* root_idx = (index_block*)(myvhard + 5 * BLOCKSIZE);
    // 先将索引表内所有条目初始化为 END (表示没有后续数据块)
    for (int i = 0; i < (BLOCKSIZE / sizeof(unsigned short)); i++) {
        root_idx->block_addr[i] = END;
    }
    // 【关键】索引块的第一个条目指向存放根目录 FCB 的实际数据块 (Block 6)
    root_idx->block_addr[0] = 6;

    // 5. 初始化根目录的【数据块】内容 (Block 6)
    // root_data_ptr: 指向Block6第一个fcb槽位的指针
    fcb* root_data_ptr = (fcb*)(myvhard + 6 * BLOCKSIZE);

    // 先清空该数据块内所有的 FCB 槽位
    for (int i = 0; i < (BLOCKSIZE / sizeof(fcb)); i++) {
        root_data_ptr[i].free = 0;
    }

    // 6. 创建根目录下的 "." (指向自己)
    strcpy(root_data_ptr[0].filename, ".");
    root_data_ptr[0].attribute = 0; // 目录属性
    set_fcb_time(&root_data_ptr[0]);
    // 【核心改动】first 指向索引块 (5)，而不是数据块 (6)
    root_data_ptr[0].first = 5;
    root_data_ptr[0].length = 2 * sizeof(fcb);
    root_data_ptr[0].free = 1;

    // 7. 创建根目录下的 ".." (爸爸)
    strcpy(root_data_ptr[1].filename, "..");
    root_data_ptr[1].attribute = 0;
    set_fcb_time(&root_data_ptr[1]);
    // 根目录的爸爸还是指向自己的索引块 (5)
    root_data_ptr[1].first = 5;
    root_data_ptr[1].length = 2 * sizeof(fcb);
    root_data_ptr[1].free = 1;

    printf("格式化完成！\n");
    printf("布局：[0:引导块] [1-4:位图] [5:根索引块] [6:根目录的数据块] [7-999:空闲数据区]\n");
}

void startsys() {
    // 1. 申请内存作为虚拟硬盘
    // malloc: C语言的内存分配函数。SIZE 是 1024000 字节(约1MB)。
    // 这句话的意思是：向操作系统要 1MB 的连续内存，并把开头地址给 myvhard。
    myvhard = (unsigned char*)malloc(SIZE);

    // memset: C语言的内存填充函数。
    // 把 myvhard 指向的这 1MB 内存全部用 0 填满，相当于“低级格式化”擦除数据。
    memset(myvhard, 0, SIZE);

    // 2. 尝试寻找旧的硬盘文件
    // fopen: C语言的文件打开函数。"rb" 代表 "Read Binary" (以二进制只读方式打开)。
    FILE* fp = fopen("myfs.img", "rb");

    // 如果 fp 不等于 NULL，说明当前目录下有一个叫 myfs.img 的文件！
    if (fp != NULL) {
        // fread: 文件读取函数。
        // 把 fp 文件里的数据，一块一块地（共SIZE这么大）“倒进” myvhard 内存里。
        // 这样我们上次关机前的数据就瞬间恢复了！
        fread(myvhard, SIZE, 1, fp);
        fclose(fp); // 读完关掉文件
        printf("成功加载磁盘文件 myfs.img。\n");
    }
    else {
        // 如果找不到 myfs.img，说明是第一次运行。
        printf("未找到已有的磁盘文件，准备进行初次格式化。\n");
        // 调用我们自己写的“格式化”函数，在白纸上画格子
        my_format();
    }

    // 3. 初始化任务栏（打开文件表）
    // 循环 10 次 (MAXOPENFILE是10)，把表里的状态 topenfile 全设为 0 (代表这个位置空着)
    for (int i = 0; i < MAXOPENFILE; i++) {
        openfilelist[i].topenfile = 0;
    }

    // 4. “挂载”根目录 (这步很关键)
    // 就像 Windows 启动后默认进入 C:\，我们也要让系统默认在 root 目录下。
    // (fcb *) 叫作强制类型转换。意思是把 myvhard 加上 5个块的大小 那个位置的内存，
    // 当作 FCB(文件控制块) 结构体来看待。
    fcb* root_fcb = (fcb*)(myvhard + 6 * BLOCKSIZE);

    // strcpy: 字符串复制函数。把 "root" 这个名字塞进去。
    strcpy(openfilelist[0].filename, "root");
    openfilelist[0].attribute = 0; // 0代表这是一个目录
    openfilelist[0].first = 5;     // 根目录固定在第5个物理块
    openfilelist[0].length = root_fcb[0].length;
    openfilelist[0].free = 1;      // 1代表正在使用
    openfilelist[0].dir[0] = '\0'; // 它是最顶层，所以上一级路径为空
    openfilelist[0].topenfile = 1; // 占用任务栏的第0个位置

    curdir = 0; // 全局变量：记录当前所在目录在任务栏的编号是 0
    strcpy(currentdir, "/root/"); // 全局变量：记录当前的路径字符串，用于打印提示符
}

void my_exitsys() {
    // 1. 准备“存档文件”
    // fopen: 以 "wb" (二进制写入) 模式打开 myfs.img。
    // 如果文件不存在，会自动创建一个；如果存在，会覆盖旧的存档。
    FILE* fp = fopen("myfs.img", "wb");

    if (fp != NULL) {
        // 2. 【核心动作：快照写回】
        // fwrite 的参数含义：
        // myvhard: 内存里那块虚拟磁盘的起点地址
        // SIZE: 整个虚拟磁盘的大小 (1024000 字节)
        // 1: 写入 1 块
        // fp: 目标文件
        // 这句话执行完，内存里所有的 FAT表、FCB、文件数据，就全都存入宿主机的硬盘了！
        fwrite(myvhard, SIZE, 1, fp);

        // 3. 存档完成，关闭宿主机文件句柄
        fclose(fp);
        printf("数据已成功同步，文件系统镜像 myfs.img 已安全保存。\n");
    }
    else {
        printf("警告：无法保存磁盘镜像文件，数据可能会丢失！\n");
    }

    // 4. 【善后工作】回收内存
    // free: 对应于启动时的 malloc。
    // 既然程序要退出了，就把之前占用的那 1MB 内存还给 Linux 系统。
    free(myvhard);

    printf("用户空间内存已释放，感谢使用！\n");
}

void my_showfat() {
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    int used = 0;
    int free = 0;

    printf("\n--- 磁盘位图状态 (前256块) --- [#:占用 .:空闲]\n\n");

    for (int i = 0; i < 256; i++) {
        if (fat1[i].id == FREE) {
            printf(". ");
            free++;
        }
        else {
            printf("# ");
            used++;
        }

        if ((i + 1) % 32 == 0) printf("  (Block %3d-%3d)\n", i - 31, i);
    }

    // 统计整块磁盘（1000块）
    used = 0; free = 0;
    for (int i = 0; i < 1000; i++) {
        if (fat1[i].id == FREE) free++;
        else used++;
    }

    printf("\n统计信息:");
    printf("\n  已用盘块: %d", used);
    printf("\n  空闲盘块: %d", free);
    printf("\n  使用率: %.2f%%\n", (float)used / 1000 * 100);
}
void my_ls() {
    // 找到父目录索引，进到第一个数据块
    unsigned short pidx_addr = openfilelist[curdir].first;
    index_block* pidx = (index_block*)(myvhard + pidx_addr * BLOCKSIZE);
    fcb* dir_ptr = (fcb*)(myvhard + pidx->block_addr[0] * BLOCKSIZE);

    printf("\n%-12s %-8s %-10s %-8s\n", "文件名", "类型", "大小(B)", "索引块号");
    printf("--------------------------------------------\n");

    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1) {
            printf("%-12s %-8s %-10ld %-8d\n",
                dir_ptr[i].filename,
                dir_ptr[i].attribute == 0 ? "<DIR>" : "<FILE>",
                dir_ptr[i].length,
                dir_ptr[i].first); // 这里的 first 现在是索引块号
        }
    }
    printf("\n");
}

void my_mkdir(char* dirname) {
    int current_block = openfilelist[curdir].first;
    fcb* dir_ptr = (fcb*)(myvhard + current_block * BLOCKSIZE);

    int free_fcb_index = -1; // 用来记住找到的空槽位编号

    // 1. 巡逻找重名，并且找空位
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        // 条件：坑位被占 && 名字和我想要建的名字一样 && 还是个目录
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, dirname) == 0 && dir_ptr[i].attribute == 0) {
            printf("错误：目录已存在！\n");
            return; // 发现重名，直接报警退出
        }
        // 如果坑位空着，而且还没找到过空位
        if (dir_ptr[i].free == 0 && free_fcb_index == -1) {
            free_fcb_index = i; // 记住这个空位编号（比如记下了 2号车位）
        }
    }

    // 如果转了一圈发现都是 -1，说明 32 个槽位全满了
    if (free_fcb_index == -1) {
        printf("错误：当前目录已满！\n"); return;
    }

    // 2. 去 FAT 表申请一个新盘块给新目录用
    unsigned short new_block = get_free_block();
    if (new_block == END) { // END代表找不到空块了
        printf("错误：磁盘空间已满！\n"); return;
    }

    // 3. 在 FAT 表中“锁死”这个新块
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    fat* fat2 = (fat*)(myvhard + 3 * BLOCKSIZE);
    fat1[new_block].id = END; // 标记为 END，别人就不能用了
    fat2[new_block].id = END;

    // 4. 在当前父目录的本子上（刚才找到的空车位），记下新儿子的信息
    strcpy(dir_ptr[free_fcb_index].filename, dirname);
    dir_ptr[free_fcb_index].attribute = 0; // 0代表子目录
    set_fcb_time(&dir_ptr[free_fcb_index]); // 敲上时间印章
    dir_ptr[free_fcb_index].first = new_block; // 最关键：记录新目录住在哪个新块！
    dir_ptr[free_fcb_index].length = 2 * sizeof(fcb); // 初始大小：里面有两个隐藏目录
    dir_ptr[free_fcb_index].free = 1; // 标记车位已被占用！

    // 更新父目录自己变胖了（多了一个子目录）
    openfilelist[curdir].length += sizeof(fcb);
    openfilelist[curdir].fcbstate = 1; // 标记为“已修改”，提醒系统关机前要保存

    // 5. 飞到新目录的地盘（新申请的物理块），去做开荒建设
    fcb* new_dir_ptr = (fcb*)(myvhard + new_block * BLOCKSIZE);
    // 先把这块新地盘的 32 个槽位全部清扫干净
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) new_dir_ptr[i].free = 0;

    // 建行规第一条：必须有 "." (自己)
    strcpy(new_dir_ptr[0].filename, ".");
    new_dir_ptr[0].attribute = 0;
    new_dir_ptr[0].first = new_block; // 自己指向自己
    new_dir_ptr[0].length = 2 * sizeof(fcb);
    new_dir_ptr[0].free = 1;

    // 建行规第二条：必须有 ".." (爸爸)
    strcpy(new_dir_ptr[1].filename, "..");
    new_dir_ptr[1].attribute = 0;
    new_dir_ptr[1].first = current_block; // 极其关键：爸爸的地址就是来之前的 current_block
    new_dir_ptr[1].length = openfilelist[curdir].length;
    new_dir_ptr[1].free = 1;
}

void my_cd(char* dirname) {
    // 1. 获取当前所在目录的索引块号
    int cur_idx_blk = openfilelist[curdir].first;
    index_block* idx_ptr = (index_block*)(myvhard + cur_idx_blk * BLOCKSIZE);

    // 2. 找到存放 FCB 的第一个数据块
    int data_blk = idx_ptr->block_addr[0];
    fcb* dir_ptr = (fcb*)(myvhard + data_blk * BLOCKSIZE);

    // 3. 扫描该数据块
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, dirname) == 0) {
            if (dir_ptr[i].attribute != 0) {
                printf("错误：'%s' 不是一个目录。\n", dirname);
                return;
            }

            // 4. 更新当前打开目录的信息 (指向新目录的索引块)
            openfilelist[curdir].first = dir_ptr[i].first;
            openfilelist[curdir].length = dir_ptr[i].length;

            // 5. 更新路径字符串
            if (strcmp(dirname, "..") == 0) {
                int len = strlen(currentdir);
                if (len > 6) { // 假设根目录是 /root/
                    currentdir[len - 1] = '\0';
                    char* last_slash = strrchr(currentdir, '/');
                    if (last_slash) *(last_slash + 1) = '\0';
                }
            }
            else if (strcmp(dirname, ".") != 0) {
                strcat(currentdir, dirname);
                strcat(currentdir, "/");
            }
            return;
        }
    }
    printf("错误：系统找不到指定的目录。\n");
}

/// 创建一个文件
/// 参数 filename: 想要创建的文件名
/// 这个函数尝试在当前目录的数据区添加一个待创建文件的fcb,并申请一个新的索引块，同时更新fat表，并没有真正创建文件数据块
int my_create(char* filename) {
    // 1. 获取当前目录的索引块
    // `pidx`： 指向当前目录索引块的指针
    int parent_idx_block = openfilelist[curdir].first;
    index_block* pidx = (index_block*)(myvhard + parent_idx_block * BLOCKSIZE);

    // 2. 获取当前目录数据区中第一个fcb的指针
    // `dir_ptr`： 指向当前目录数据块中第一个FCB槽位的指针，通过数组访问方式来操作目录项
    fcb* dir_ptr = (fcb*)(myvhard + pidx->block_addr[0] * BLOCKSIZE);

    // `free_fcb_index`： 用来记录在目录数据块中找到的第一个空闲FCB槽位的编号
    int free_fcb_index = -1;
    // 3. 检查重名并寻找空闲FCB槽位
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, filename) == 0 && dir_ptr[i].attribute == 1) {
            printf("错误：文件 %s 已存在！\n", filename);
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

    // 4. 申请一个物理块作为新文件的“索引块”
    unsigned short new_idx_block = get_free_block();
    if (new_idx_block == END) {
        printf("错误：磁盘空间不足，无法创建索引块！\n");
        return -1;
    }

    // 5. 在位图(FAT表)中标记该索引块被占用
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    fat* fat2 = (fat*)(myvhard + 3 * BLOCKSIZE);
    fat1[new_idx_block].id = END;
    fat2[new_idx_block].id = END;

    // 6. 初始化这个新的索引块，将所有条目设为 END
    index_block* nidx = (index_block*)(myvhard + new_idx_block * BLOCKSIZE);
    for (int i = 0; i < 512; i++) {
        nidx->block_addr[i] = END;
    }

    // 7. 填写目录项 FCB
    strcpy(dir_ptr[free_fcb_index].filename, filename);
    dir_ptr[free_fcb_index].attribute = 1; // 数据文件
    dir_ptr[free_fcb_index].first = new_idx_block; // 指向索引块
    dir_ptr[free_fcb_index].length = 0;
    dir_ptr[free_fcb_index].free = 1;
    set_fcb_time(&dir_ptr[free_fcb_index]);

    // 更新父目录状态
    openfilelist[curdir].length += sizeof(fcb);
    openfilelist[curdir].fcbstate = 1;

    printf("文件 %s 创建成功，索引块号：%d\n", filename, new_idx_block);
    return 1;
}

/// 打开一个文件
/// 参数 filename: 想要打开的文件名
/// 这个函数将需要打开文件的fcb,复制到用户打开文件表中，返回fd
int my_open(char* filename) {
    // 1. 获取当前目录的索引块号
    // `idx`： 指向当前目录索引块的指针
    int dir_idx_block = openfilelist[curdir].first;
    index_block* idx = (index_block*)(myvhard + dir_idx_block * BLOCKSIZE);

    // 2. 【核心修改】通过索引表找到存放目录项的具体数据块
    // 在我们的设计中，目录的数据（FCB列表）存放在索引项的第一个块中
    int data_block = idx->block_addr[0];
    fcb* dir_ptr = (fcb*)(myvhard + data_block * BLOCKSIZE);

    // 3. 在数据块中搜寻文件
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        // 查找名字匹配且是数据文件的项
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, filename) == 0 && dir_ptr[i].attribute == 1) {

            // 4. 找到后，在打开文件表中找个空位
            int fd = get_free_openfilelist();
            if (fd == -1) {
                printf("错误：打开文件表已满！\n");
                return -1;
            }

            // 5. 拷贝 FCB 信息到打开文件表
            strcpy(openfilelist[fd].filename, dir_ptr[i].filename);
            openfilelist[fd].attribute = 1;
            openfilelist[fd].first = dir_ptr[i].first; // 记住该文件的索引块号
            openfilelist[fd].length = dir_ptr[i].length;
            openfilelist[fd].free = 1;

            // 6. 初始化动态信息
            strcpy(openfilelist[fd].dir, currentdir);
            openfilelist[fd].count = 0;
            openfilelist[fd].fcbstate = 0;
            openfilelist[fd].topenfile = 1;

            printf("文件 %s 已打开，fd: %d\n", filename, fd);
            return fd;
        }
    }

    printf("错误：没找到这文件！\n");
    return -1;
}

/// 关闭一个文件
/// 参数 fd: 想要关闭的文件描述符
void my_close(int fd) {
    // 1. 安全检查
    if (fd < 0 || fd >= MAXOPENFILE || openfilelist[fd].topenfile == 0) {
        printf("错误：无效的编号！\n"); return;
    }

    // 2. 【核心同步逻辑】如果文件被改过(fcbstate==1)
    if (openfilelist[fd].fcbstate == 1) {
        // 去磁盘的目录区找到这个文件的原始 FCB
        int current_block = openfilelist[curdir].first;
        fcb* dir_ptr = (fcb*)(myvhard + current_block * BLOCKSIZE);
        for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
            if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, openfilelist[fd].filename) == 0) {
                // 把内存里最新的长度和起始块号写回磁盘，实现永久保存
                dir_ptr[i].length = openfilelist[fd].length;
                dir_ptr[i].first = openfilelist[fd].first;
                break;
            }
        }
    }

    // 3. 释放任务栏格子，给别人用
    openfilelist[fd].topenfile = 0;
    printf("文件已安全关闭。\n");
}

int my_write(int fd) {
    // 1. 安全检查：你要往哪个文件写？这个编号(fd)合法吗？
    if (fd <= 0 || fd >= MAXOPENFILE || openfilelist[fd].topenfile == 0) {
        printf("错误：无效的文件描述符！请先打开文件。\n");
        return -1;
    }

    printf("请输入要写入的内容 (以 'END' 独占一行作为结束标志):\n");

    // 2. 准备一个临时缓冲区来存用户输入的内容
    char buffer[4096] = "";
    char line[1024];        // 用来装每一行输入的临时小篮子

    // 3. 循环读取用户的输入
    while (1) {
        // fgets: 从键盘读取一行字
        fgets(line, sizeof(line), stdin);

        // strncmp: 比较字符串。如果用户只打了一个 "END"
        if (strncmp(line, "END\n", 4) == 0) break; // 看到 END 就跳出循环，不再读了

        // strcat: 把刚才读到的那一行，接在“大篮子” buffer 的后面
        strcat(buffer, line);
    }

    // 4. 算一下用户到底一共打了多少个字
    int len = strlen(buffer);

    // 5. 【关键】呼叫后台函数 do_write
    // 把装满字的 buffer 交给它，让它顺着 FAT 表去写硬盘
    // 这里的 1 代表“截断写”（把以前的内容清空，只存现在的）
    return do_write(fd, buffer, len, 1);
}

// 实际写操作，支持跨越多个盘块
int do_write(int fd, char* text, int len, char wstyle) {
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    fat* fat2 = (fat*)(myvhard + 3 * BLOCKSIZE);

    // 1. 找到该文件的索引块
    unsigned short idx_block_num = openfilelist[fd].first;
    index_block* idx = (index_block*)(myvhard + idx_block_num * BLOCKSIZE);

    int written_bytes = 0;
    int block_ptr_idx = 0; // 索引表的下标

    // 如果是覆盖写，我们简单处理：从头开始写，重置长度
    openfilelist[fd].count = 0;
    openfilelist[fd].length = 0;

    while (written_bytes < len) {
        if (block_ptr_idx >= 512) {
            printf("警告：文件大小达到单级索引上限(512KB)，停止写入。\n");
            break;
        }

        // 2. 检查索引表中该位置是否已经有分配好的数据块
        unsigned short data_block = idx->block_addr[block_ptr_idx];

        if (data_block == END || data_block == FREE) {
            // 3. 如果没分配，申请一个新数据块
            data_block = get_free_block();
            if (data_block == END) {
                printf("错误：磁盘空间已满！\n");
                break;
            }
            fat1[data_block].id = END;
            fat2[data_block].id = END;
            // 【关键】将新块号记入索引块
            idx->block_addr[block_ptr_idx] = data_block;
        }

        // 4. 向数据块写入内容
        char* dest = (char*)(myvhard + data_block * BLOCKSIZE);
        int to_copy = (len - written_bytes > BLOCKSIZE) ? BLOCKSIZE : (len - written_bytes);
        memcpy(dest, text + written_bytes, to_copy);

        written_bytes += to_copy;
        block_ptr_idx++;
    }

    openfilelist[fd].length = written_bytes;
    openfilelist[fd].fcbstate = 1; // 标记修改，关闭时写回磁盘
    return written_bytes;
}

int my_read(int fd, int start_pos, int read_len) {
    if (fd < 0 || fd >= MAXOPENFILE || openfilelist[fd].topenfile == 0) {
        printf("错误：无效的文件描述符！\n");
        return -1;
    }

    int file_length = openfilelist[fd].length;

    // 逻辑处理：自动修正读取范围
    if (start_pos < 0) start_pos = 0;
    if (start_pos >= file_length) {
        printf("提示：起始位置已超出文件范围。\n");
        return 0;
    }

    // 如果 read_len 为 0 或 长度溢出，则读取到文件末尾
    if (read_len <= 0 || (start_pos + read_len) > file_length) {
        read_len = file_length - start_pos;
    }

    // 定位索引块
    unsigned short idx_blk_num = openfilelist[fd].first;
    index_block* idx = (index_block*)(myvhard + idx_blk_num * BLOCKSIZE);

    // 准备缓冲区
    char* buffer = (char*)malloc(read_len + 1);
    int bytes_has_read = 0;

    // --- 随机读写核心逻辑 ---
    while (bytes_has_read < read_len) {
        // 1. 计算当前读取位置对应的 索引数组下标
        int curr_pos = start_pos + bytes_has_read;
        int b_idx = curr_pos / BLOCKSIZE;       // 第几个块
        int in_block_offset = curr_pos % BLOCKSIZE; // 块内第几个字节

        // 2. 从索引块直接获取物理块号 (O(1) 定位)
        unsigned short data_block = idx->block_addr[b_idx];
        if (data_block == END || data_block == FREE) break;

        // 3. 计算本块中可以读取的数据量
        int can_read_in_block = BLOCKSIZE - in_block_offset;
        int to_read = (read_len - bytes_has_read < can_read_in_block) ? (read_len - bytes_has_read) : can_read_in_block;

        // 4. 物理拷贝
        char* src = (char*)(myvhard + data_block * BLOCKSIZE) + in_block_offset;
        memcpy(buffer + bytes_has_read, src, to_read);
        bytes_has_read += to_read;
    }

    buffer[bytes_has_read] = '\0';
    printf("--- 随机读取结果 (Offset: %d, Len: %d) ---\n%s\n", start_pos, bytes_has_read, buffer);

    free(buffer);
    return bytes_has_read;
}

int do_read(int fd, int len, char* text) {
    // 1. 定位索引块
    unsigned short idx_block_num = openfilelist[fd].first;
    index_block* idx = (index_block*)(myvhard + idx_block_num * BLOCKSIZE);

    int read_bytes = 0;
    int block_ptr_idx = 0;
    int file_len = openfilelist[fd].length;

    // 2. 按索引表顺序搬运数据块
    while (read_bytes < file_len) {
        unsigned short data_block = idx->block_addr[block_ptr_idx];
        if (data_block == END || data_block == FREE) break;

        char* src = (char*)(myvhard + data_block * BLOCKSIZE);
        int to_read = (file_len - read_bytes > BLOCKSIZE) ? BLOCKSIZE : (file_len - read_bytes);

        memcpy(text + read_bytes, src, to_read);

        read_bytes += to_read;
        block_ptr_idx++;

        if (block_ptr_idx >= 512) break;
    }

    text[read_bytes] = '\0'; // 字符串结束符
    return read_bytes;
}

void my_rmdir(char* dirname) {
    if (strcmp(dirname, ".") == 0 || strcmp(dirname, "..") == 0) {
        printf("错误：无法删除系统目录。\n");
        return;
    }

    int cur_idx_blk = openfilelist[curdir].first;
    index_block* pidx = (index_block*)(myvhard + cur_idx_blk * BLOCKSIZE);
    fcb* dir_ptr = (fcb*)(myvhard + pidx->block_addr[0] * BLOCKSIZE);

    int target = -1;
    for (int i = 0; i < 32; i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, dirname) == 0 && dir_ptr[i].attribute == 0) {
            target = i;
            break;
        }
    }

    if (target == -1) {
        printf("错误：目录不存在。\n"); return;
    }

    // 检查目录是否为空
    unsigned short d_idx_blk = dir_ptr[target].first;
    index_block* d_idx = (index_block*)(myvhard + d_idx_blk * BLOCKSIZE);
    fcb* d_data = (fcb*)(myvhard + d_idx->block_addr[0] * BLOCKSIZE);

    int count = 0;
    for (int i = 0; i < 32; i++) if (d_data[i].free == 1) count++;

    if (count > 2) { // 除了 . 和 ..
        printf("错误：目录不为空。\n"); return;
    }

    // 回收资源
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    fat1[d_idx->block_addr[0]].id = FREE; // 释放目录数据块
    fat1[d_idx_blk].id = FREE;            // 释放目录索引块

    dir_ptr[target].free = 0;
    openfilelist[curdir].fcbstate = 1;
    printf("目录 %s 已删除。\n", dirname);
}

// 删除一个文件
// bug: 需要先关闭文件才能删除
void my_rm(char* filename) {
    // 1. 定位当前目录的数据区
    int parent_idx_block = openfilelist[curdir].first;
    index_block* pidx = (index_block*)(myvhard + parent_idx_block * BLOCKSIZE);
    fcb* dir_ptr = (fcb*)(myvhard + pidx->block_addr[0] * BLOCKSIZE);

    // `target_index`： 用来记录在目录数据块中找到的目标文件的FCB槽位编号
    int target_index = -1;
    for (int i = 0; i < BLOCKSIZE / sizeof(fcb); i++) {
        if (dir_ptr[i].free == 1 && strcmp(dir_ptr[i].filename, filename) == 0 && dir_ptr[i].attribute == 1) {
            target_index = i;
            break;
        }
    }

    if (target_index == -1) {
        printf("错误：文件 %s 不存在！\n", filename);
        return;
    }

    // 2. 获取索引块地址
    unsigned short idx_addr = dir_ptr[target_index].first;
    index_block* idx = (index_block*)(myvhard + idx_addr * BLOCKSIZE);
    fat* fat1 = (fat*)(myvhard + BLOCKSIZE);
    fat* fat2 = (fat*)(myvhard + 3 * BLOCKSIZE);

    // 3. 【核心】遍历索引表，释放所有记录的数据块
    for (int j = 0; j < 512; j++) {
        unsigned short data_b = idx->block_addr[j];
        if (data_b != END && data_b != FREE) {
            fat1[data_b].id = FREE; // 释放数据块
            fat2[data_b].id = FREE;
        }
    }

    // 4. 释放索引块本身
    fat1[idx_addr].id = FREE;
    fat2[idx_addr].id = FREE;

    // 5. 注销 FCB 户口
    dir_ptr[target_index].free = 0;
    openfilelist[curdir].length -= sizeof(fcb);
    openfilelist[curdir].fcbstate = 1;

    printf("文件 %s 及其索引块 %d 已成功删除，空间已回收。\n", filename, idx_addr);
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
            int fd, start_pos = 0, read_len = 0;
            // 解析参数数量
            int count = sscanf(command, "%s %d %d %d", cmd, &fd, &start_pos, &read_len);
            if (count == 2) {
                // 模式1: read <fd> -> 默认从头读到尾
                my_read(fd, 0, 0);
            }
            else if (count == 3) {
                // 模式2: read <fd> <start> -> 从指定位置读到尾
                my_read(fd, start_pos, 0);
            }
            else if (count == 4) {
                // 模式3: read <fd> <start> <len> -> 真正的随机读写
                my_read(fd, start_pos, read_len);
            }
            else {
                printf("用法:\n  read <fd>\n  read <fd> <起始位置>\n  read <fd> <起始位置> <长度>\n");
            }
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
        }
        else if (strcmp(cmd, "rmdir") == 0) {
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