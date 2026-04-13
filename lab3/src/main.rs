use std::ffi::CString;
use std::io::{stdin, stdout, Write};
use std::ptr;

fn main() {
    loop {
        print!("OS-Shell> ");
        stdout().flush().unwrap();

        let mut input = String::new();
        stdin().read_line(&mut input).unwrap();
        let input = input.trim();

        if input.is_empty() {
            continue;
        }

        let mut parts = input.split_whitespace();
        let cmd = parts.next().unwrap();
        let args_iter = parts;

        if cmd == "exit" || cmd == "quit" {
            break;
        }

        // ---------------------------------------------------------
        // 核心难点：Rust 字符串转换为 C 语言的字符串 (Null-terminated)
        // ---------------------------------------------------------
        
        // 1. 把命令本身转为 CString
        let c_cmd = CString::new(cmd).expect("CString::new failed");

        // 2. 构造传给 execvp 的参数数组 (必须以 NULL 结尾)
        let mut c_args: Vec<*const libc::c_char> = Vec::new();
        c_args.push(c_cmd.as_ptr()); // 按照惯例，参数数组的第一个元素是程序名本身

        // 临时保存所有参数的 CString，防止它们在 execvp 调用前被释放
        let mut _kept_cstrings = Vec::new(); 
        for arg in args_iter {
            let c_arg = CString::new(arg).unwrap();
            c_args.push(c_arg.as_ptr());
            _kept_cstrings.push(c_arg); // 保留所有权
        }
        
        // C 语言的指针数组必须以 NULL (0) 结尾
        c_args.push(ptr::null()); 

        // ---------------------------------------------------------
        // 开始与操作系统内核对话：裸调 System Calls
        // ---------------------------------------------------------
        
        unsafe {
            // 系统调用 1: fork() 克隆进程
            let pid = libc::fork();

            if pid < 0 {
                // fork 失败 (pid < 0)
                eprintln!("Fork failed!");
            } else if pid == 0 {
                // 子进程区域 (pid == 0)
                // 系统调用 2: execvp() 替换进程镜像去执行新程序
                libc::execvp(c_cmd.as_ptr(), c_args.as_ptr() as *const *const libc::c_char);
                
                // 如果 execvp 成功，子进程的躯壳会被新程序接管，永远不会执行到这一行。
                // 如果执行到了这里，说明 execvp 失败了（比如找不到命令）。
                eprintln!("Execution failed for command: {}", cmd);
                libc::exit(1); // 失败后必须杀死子进程，否则会产生两个 Shell
            } else {
                // 父进程区域 (pid > 0，pid 是子进程的 ID)
                // 系统调用 3: waitpid() 阻塞等待子进程死亡
                let mut status: libc::c_int = 0;
                let wait_pid = libc::waitpid(pid, &mut status, 0);

                if wait_pid < 0 {
                    eprintln!("Waitpid failed!");
                }
            }
        }
    }
}