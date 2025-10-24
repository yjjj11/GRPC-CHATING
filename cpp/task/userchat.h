#pragma once

#include <vector>
#include <string>
#include <chrono>
#include <ctime>
#include <algorithm>
#include <iostream>
#include "terminal.h"  // 依赖TerminalUtils

// 聊天功能工具类（纯静态函数，不维护消息历史）
class UserChat {
public:
    // 1. 清空指定行（移动光标到目标行首并清空整行）
    static void clearLineAt(int line) {
        TerminalUtils::moveCursorToLine(line);
        TerminalUtils::moveCursorToLineStart();
        TerminalUtils::clearEntireLine();
    }

    static std::string generateMessageString(const std::string& content)
    {
        auto now = std::chrono::system_clock::now();
        auto now_sec = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
        std::time_t time = now_sec;
        std::string time_str = std::ctime(&time);
        time_str.erase(std::remove(time_str.begin(), time_str.end(), '\n'), time_str.end());
        return "[" + time_str + "]: " + content;
    }

    // 追加显示新消息（无需传递固定参数，直接使用成员变量）
    static void appendMessage(const std::string& msg_str,int& last_msg_line_,int& input_line,const std::string& way)
    {
        input_line=TerminalUtils::getTerminalLines();
        // 确保最后一行不超过输入行上方（避免覆盖输入行）
        if (last_msg_line_ >= input_line - 1) {
            last_msg_line_ = input_line - 2;  // 回退一行，让新消息顶掉旧消息
        }

        clearLineAt(last_msg_line_);

        // 左右对齐逻辑
        int terminal_cols = TerminalUtils::getTerminalCols();
        std::string display_msg = msg_str;
        if (display_msg.size() > terminal_cols) {
            display_msg = display_msg.substr(0, terminal_cols - 3) + "...";
        }

        if (way=="write") {
            int start_col = terminal_cols - display_msg.size();
            start_col = std::max(1, start_col);
            TerminalUtils::moveCursorToCol(start_col);
        } else {
            TerminalUtils::moveCursorToCol(1);
        }
        std::cout << display_msg << std::flush;
        last_msg_line_++;
    }

private:

};
