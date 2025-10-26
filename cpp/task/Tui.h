#pragma once
#include <functional>  
#include <iostream>    
#include <string>      
#include <vector>      
#include<thread>
#include "ftxui/component/captured_mouse.hpp"      
#include "ftxui/component/component.hpp"           
#include "ftxui/component/component_options.hpp"   
#include "ftxui/component/screen_interactive.hpp"  
#include "ftxui/screen/color.hpp"  
#include "ftxui/dom/elements.hpp"

using namespace ftxui;

// Tui.h 中的 TUI 类修改
class TUI {
private:
    // 登录回调：接收2个参数（用户名/密码）
    using LoginSubmitCallback = std::function<bool(const std::string& username, const std::string& password)>;
    // 注册回调：接收4个参数（用户名/密码/姓名/邮箱）
    using RegisterSubmitCallback = std::function<bool(const std::string& username, const std::string& password, const std::string& name, const std::string& email)>;

    using ChatCallback = std::function<void(const std::string& target, int type)>;
    // 私有：登录输入视图（仅用户名+密码）
    bool ShowLoginInputView(const std::string& title, const LoginSubmitCallback& submit_cb) {
        auto screen = ScreenInteractive::TerminalOutput();
        std::string username;
        std::string password;
        bool login_success = false;
        int input_selector = 0;  // 0=用户名，1=密码，2=提交，3=返回

        auto username_input = Input(&username, "用户名: ");
        auto password_input = Input(&password, "密码: ") ;  // 密码隐藏
        auto submit_btn = Button("提交", [&] {
            login_success = submit_cb(username, password);  // 调用登录回调
            if (login_success) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                screen.ExitLoopClosure()();  // 登录成功退出视图
            }
        });
        auto back_btn = Button("返回", [&] { screen.ExitLoopClosure()(); });

        Components input_components = {username_input, password_input, submit_btn, back_btn};
        auto input_container = Container::Vertical(input_components, &input_selector);

        auto renderer = Renderer(input_container, [&] {
            return vbox({
                text("===== " + title + " =====") | center | bold | border | color(Color::Cyan),
                separator(),
                input_container->Render() | center | border,
                text(login_success ? "登录成功！" : "") | center | color(Color::Green)
            }) | center;
        });

        screen.Loop(renderer);
        return login_success;
    }

    // 私有：注册输入视图（用户名+密码+姓名+邮箱）
    bool ShowRegisterInputView(const std::string& title, const RegisterSubmitCallback& submit_cb) {
        auto screen = ScreenInteractive::TerminalOutput();
        std::string username;
        std::string password;
        std::string name;
        std::string email;
        bool register_success = false;
        int input_selector = 0;  // 0=用户名，1=密码，2=姓名，3=邮箱，4=提交，5=返回

        // 新增姓名、邮箱输入框
        auto username_input = Input(&username, "用户名: ");
        auto password_input = Input(&password, "密码: ") ;
        auto name_input = Input(&name, "姓名: ");
        auto email_input = Input(&email, "邮箱: ");
        auto submit_btn = Button("提交", [&] {
            register_success = submit_cb(username, password, name, email);  // 调用注册回调（4个参数）
            if (register_success) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                screen.ExitLoopClosure()();  // 注册成功退出视图
            }
        });
        auto back_btn = Button("返回", [&] { screen.ExitLoopClosure()(); });

        Components input_components = {username_input, password_input, name_input, email_input, submit_btn, back_btn};
        auto input_container = Container::Vertical(input_components, &input_selector);

        auto renderer = Renderer(input_container, [&] {
            return vbox({
                text("===== " + title + " =====") | center | bold | border | color(Color::Cyan),
                separator(),
                input_container->Render() | center | border,
                text(register_success ? "注册成功！" : "") | center | color(Color::Green)
            }) | center;
        });

        screen.Loop(renderer);
        return register_success;
    }

    // 保留颜色动画样式函数（核心）
    // 颜色样式配置结构体（保留选中/未选中颜色逻辑）
    struct ColorStyle {
        Color bg_active;    // 选中时背景色
        Color bg_inactive;  // 未选中时背景色
        Color fg_active;    // 选中时文字色
        Color fg_inactive;  // 未选中时文字色
    };



    // 获取颜色样式（用户=绿，群组=蓝）
    ColorStyle GetColorStyle(ftxui::Color c) {
        return {
            .bg_active = c,
            .bg_inactive = ftxui::Color::Black,
            .fg_active = ftxui::Color::White,
            .fg_inactive = c
        };
    }
    ftxui::Element RenderEntry(const std::string& text, const ColorStyle& style, bool is_selected) {
        ftxui::Color bg = is_selected ? style.bg_active : style.bg_inactive;
        ftxui::Color fg = is_selected ? style.fg_active : style.fg_inactive;
        return ftxui::text(text) | ftxui::bgcolor(bg) | ftxui::color(fg);
    }

    std::string ShowUserListImpl(const std::vector<user::UserResponse>& user_list) {
        if (user_list.empty()) return "";

        auto screen = ftxui::ScreenInteractive::TerminalOutput();
        int selected = 0;
        std::vector<std::string> menuTexts;  // Menu原生文本列表（核心，保证滚动/选择）
        std::vector<ColorStyle> entryStyles;

        // 加载所有条目（含群聊）
        for (const auto& user : user_list) {
            std::string content = "用户ID: " + user.user_id() 
                            + "  姓名: " + user.name() 
                            + "  邮箱: " + user.email();
            menuTexts.push_back(content);

            // 分配颜色样式
            ftxui::Color entryColor = (user.user_id().substr(0, 6) == "group_") 
                ? ftxui::Color::Blue 
                : ftxui::Color::Green;
            entryStyles.push_back(GetColorStyle(entryColor));
        }

        // 关键：用旧版Menu组件（仅传文本列表+选中索引，保留原生滚动/选择）
        auto menu = ftxui::Menu(&menuTexts, &selected);

        // 外层渲染器：叠加样式，不破坏Menu原生逻辑
        auto renderer = ftxui::Renderer(menu, [&]() -> ftxui::Element {
            ftxui::Elements entries;
            // 遍历条目，根据selected判断选中状态
            for (size_t i = 0; i < menuTexts.size(); ++i) {
                bool is_selected = (i == static_cast<size_t>(selected));
                entries.push_back(RenderEntry(menuTexts[i], entryStyles[i], is_selected));
            }

            // 整体布局（限制高度触发滚动）
            return ftxui::vbox({
                ftxui::text("===== 可选聊天对象 =====") | ftxui::center | ftxui::bold | ftxui::color(ftxui::Color::Cyan),
                ftxui::separator(),
                // 容器高度限制为10行，超过自动滚动（Menu原生逻辑）
                ftxui::vbox(entries) | ftxui::border | ftxui::size(ftxui::HEIGHT, ftxui::LESS_THAN, 10),
                ftxui::separator(),
                ftxui::text("↑↓滚动选择，ctrl+c选中") | ftxui::center | ftxui::color(ftxui::Color::White)
            }) | ftxui::center | ftxui::borderHeavy | ftxui::bgcolor(ftxui::Color::Black);
        });

        // 启动事件循环（Menu原生处理上下键+Enter+滚动）
        screen.Loop(renderer);

        // 返回选中ID
        return (selected >= 0 && selected < static_cast<int>(user_list.size())) 
            ? user_list[selected].user_id() 
            : "";
    }
public:
    TUI() = default;

    // 公有接口：显示登录界面（接收登录回调）
    bool ShowLogin(const LoginSubmitCallback& login_cb) {
        return ShowLoginInputView("登录界面", login_cb);
    }

    // 公有接口：显示注册界面（接收注册回调）
    bool ShowRegister(const RegisterSubmitCallback& register_cb) {
        return ShowRegisterInputView("注册界面", register_cb);
    }

    std::string ShowUserList(const std::vector<user::UserResponse>& user_list) {
        return ShowUserListImpl(user_list);
    }

    // 菜单视图（保持不变，已支持鼠标）
    int ShowMenu() {
        auto screen = ScreenInteractive::TerminalOutput();
        int selected = 0;
        std::vector<std::string> entries = {"登陆", "注册", "返回"};
        std::vector<Color> option_colors = {Color::Cyan, Color::Blue, Color::Red};

        MenuOption option;
        option.on_enter = screen.ExitLoopClosure();


        auto menu = Renderer(Menu(&entries, &selected,option), [&] {
            Elements items;
            for (size_t i = 0; i < entries.size(); ++i) {
                auto item = text(entries[i])
                    | bold
                    | color(option_colors[i])
                    | size(WIDTH, EQUAL, 20)
                    | size(HEIGHT, EQUAL, 2)
                    | center;
                if (i == selected) item = item | inverted;
                items.push_back(item);
            }
            return vbox(items) | borderHeavy | center;
        });

        screen.Loop(menu);
        return selected;
    }
    int ShowLoginMenu() {
        auto screen = ScreenInteractive::TerminalOutput();
        int selected = 0;  // 选中项索引（0:查询用户信息, 1:查看用户列表, 2:退出登录）

        // 菜单选项（和你原有的 cout 内容一致）
        std::vector<std::string> entries = {
            "查询用户信息",
            "查看用户列表（聊天）",
            "退出登录"
        };

        // 菜单颜色（延续原菜单的配色风格，可选）
        std::vector<Color> option_colors = {
            Color::Green,    // 查询用户信息 - 绿色
            Color::Yellow,   // 查看用户列表 - 黄色
            Color::Red       // 退出登录 - 红色
        };

        MenuOption option;
        option.on_enter = screen.ExitLoopClosure();  // 按 Enter 确认并退出菜单循环

        // 菜单渲染（保持和原 ShowMenu 一致的样式：加粗、居中、固定尺寸、边框）
        auto menu = Renderer(Menu(&entries, &selected, option), [&] {
            Elements items;
            for (size_t i = 0; i < entries.size(); ++i) {
                auto item = text(entries[i])
                    | bold                          // 文字加粗
                    | color(option_colors[i])       // 应用对应颜色
                    | size(WIDTH, EQUAL, 30)        // 宽度加长（适配长文本）
                    | size(HEIGHT, EQUAL, 2)        // 每个菜单项占 2 行
                    | center;                       // 文字居中
                if (i == selected) {
                    item = item | inverted;  // 选中项反色高亮
                }
                items.push_back(item);
            }
            // 整体菜单样式：粗边框 + 居中显示
            return vbox(items) | borderHeavy | center;
        });

        screen.Loop(menu);
        // 返回选中项的「业务索引」（0→1，1→2，2→3，匹配原逻辑的 1/2/3）
        return selected + 1;
    }

    void ShowUserInfo(const std::string& title, 
                     const std::string& user_id, 
                     const std::string& name, 
                     const std::string& email, 
                     const std::string& error_msg = "") {
        auto screen = ScreenInteractive::TerminalOutput();
        int selector = 0;  // 焦点索引（仅用于"返回"按钮）

        // "返回"按钮：点击退出当前视图
        auto back_btn = Button("返回菜单", [&] {
            screen.ExitLoopClosure()();
        });

        // 组件容器（仅包含返回按钮，确保焦点正常）
        Components components = {back_btn};
        auto container = Container::Vertical(components, &selector);

        // 渲染用户信息（成功/失败状态区分）
        auto renderer = Renderer(container, [&] {
            Elements info_elements;  // 存储用户信息元素

            if (error_msg.empty()) {
                // 成功：显示用户信息（带样式）
                info_elements.push_back(text("用户ID: " + user_id) | color(Color::Cyan));
                info_elements.push_back(text("姓名: " + name) | color(Color::Green));
                info_elements.push_back(text("邮箱: " + email) | color(Color::Blue));
            } else {
                // 失败：显示错误信息（红色）
                info_elements.push_back(text("查询失败: " + error_msg) | color(Color::Red));
            }

            // 整体布局：标题 + 信息列表 + 分隔线 + 返回按钮
            return vbox({
                text("===== " + title + " =====") | center | bold | border | color(Color::Cyan),
                separator(),
                vbox(info_elements) | center,  // 信息居中+内边距
                separator(),
                back_btn->Render() | center  // 返回按钮居中
            }) | center | border;  // 整体加边框
        });

        screen.Loop(renderer);
    }
};