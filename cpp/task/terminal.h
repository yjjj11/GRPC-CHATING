#pragma once
#include <sys/ioctl.h>  // 包含 ioctl、TIOCGWINSZ
#include <unistd.h>     // 包含 STDOUT_FILENO
#include <termios.h>  
#include <string>
#include <iostream>
// 终端控制工具类
class TerminalUtils {
public:
    // 保存当前光标位置
    static void saveCursor() {
        std::cout << "\033[s" << std::flush;
    }

    // 恢复光标位置
    static void restoreCursor() {
        std::cout << "\033[u" << std::flush;
    }

    // 移动光标到指定行（行号从1开始，1为第一行）
    static void moveCursorToLine(int line) {
        std::cout << "\033[" << line << ";1H" << std::flush;  // 移动到第line行第1列
    }

    // 移动光标上移n行
    static void moveCursorUp(int n) {
        std::cout << "\033[" << n << "A" << std::flush;
    }

    // 清除当前行从光标位置到行尾的内容
    static void clearLine() {
        std::cout << "\033[K" << std::flush;
    }

    // 隐藏光标
    static void hideCursor() {
        std::cout << "\033[?25l" << std::flush;
    }

    // 清除整行（无论光标位置）
    static void clearEntireLine() {
        std::cout << "\033[2K" << std::flush;  // 清除当前整行（包括光标前的内容）
    }

    // 移动光标到当前行的第1列（行首）
    static void moveCursorToLineStart() {
        std::cout << "\033[1G" << std::flush;
    }
    // 显示光标
    static void showCursor() {
        std::cout << "\033[?25h" << std::flush;
    }

    static void moveCursorToCol(int col) {
        std::cout << "\033[" << col << "G" << std::flush;
    }

    static int getTerminalLines() {
        struct winsize ws;
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) return ws.ws_row;
        return 24;
    }
    // 辅助函数2：获取终端列数
    static int getTerminalCols() {
        struct winsize ws;
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
            return ws.ws_col;
        }
        return 80;  // 默认列数
    }

};