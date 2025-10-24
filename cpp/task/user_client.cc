#include <grpcpp/grpcpp.h>
#include <iostream>
#include <memory>
#include <string>
#include <mutex> 
#include <thread>
#include <iomanip>  // 新增：用于格式化输出
#include <grpcpp/impl/codegen/async_stream.h>
#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "auth.grpc.pb.h"
#include "user.grpc.pb.h"
#include "chat.grpc.pb.h"
#include <cstdio>  
#include <limits>
#include"kafka_consumer.h"
// 新增：包含终端工具头文件（确保存在）
#include "userchat.h"
using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;
using auth::AuthService;
using auth::LoginRequest;
using auth::LoginResponse;
using user::UserService;
using user::UserRequest;
using user::UserResponse;
using user::GetAllUserRequest;  // 新增：引入GetAllUserRequest类型
using chat::ChatService;
using chat::ChatRequest;
using chat::ChatMessage;
using auth::AuthInfo;
using chat::MessageContent;

class Client {
public:
     Client(std::shared_ptr<Channel> auth_channel, std::shared_ptr<Channel> user_channel,std::shared_ptr<Channel> chat_channel)
        : auth_stub_(AuthService::NewStub(auth_channel)),
          chat_stub_(chat::ChatService::NewStub(chat_channel)),
          user_stub_(UserService::NewStub(user_channel)),
          is_logged_in_(false),  // 登录状态：默认未登录
          current_user_id_(""),
          current_token_("") {}

    // 登录操作：返回是否登录成功（保持不变）
    bool Login(const std::string& user_id, const std::string& password) {
        LoginRequest login_request;
        login_request.set_user_id(user_id);
        login_request.set_password(password);

        LoginResponse login_response;
        ClientContext login_context;
        Status login_status = auth_stub_->Login(&login_context, login_request, &login_response);

        if (login_status.ok() && login_response.success()) {
            // 登录成功：更新状态
            is_logged_in_ = true;
            current_user_id_ = user_id;
            current_token_ = login_response.token();
            std::cout << login_response.message() << " to " << user_id << std::endl;
            return true;
        } else {
            std::cout << "登录失败: " << login_response.message() << std::endl;
            return false;
        }
    }

    // 退出登录：重置状态（保持不变）
    void Logout() {
        is_logged_in_ = false;
        current_user_id_ = "";
        current_token_ = "";
        std::cout << "已退出登录" << std::endl;
    }

    // 查询用户信息（需登录）（保持不变）
    void GetUserInfo() {
        if (!is_logged_in_) {
            std::cout << "请先登录！" << std::endl;
            return;
        }

        UserRequest user_request;
        user_request.set_user_id(current_user_id_);
        user_request.set_token(current_token_);

        UserResponse user_response;
        ClientContext user_context;
        Status user_status = user_stub_->GetUser(&user_context, user_request, &user_response);
        
        if (user_status.ok()) {
            std::cout << "----- 用户信息 -----" << std::endl;
            std::cout << "用户ID: " << current_user_id_ << std::endl;
            std::cout << "姓名: " << user_response.name() << std::endl;
            std::cout << "邮箱: " << user_response.email() << std::endl;
        } else {
            std::cout << "查询失败: " << user_status.error_message() << std::endl;
            // 若Token无效，强制退出登录
            if (user_status.error_code() == grpc::StatusCode::UNAUTHENTICATED) {
                Logout();
            }
        }
    }

    // 注册操作（保持不变）
    void Register(const std::string& user_id, const std::string& password, 
                 const std::string& name, const std::string& email) {
        auth::RegisterRequest request;
        request.set_user_id(user_id);
        request.set_password(password);
        request.set_name(name);
        request.set_email(email);

        auth::RegisterResponse response;
        ClientContext context;
        Status status = auth_stub_->Register(&context, request, &response);

        if (status.ok()) {
            std::cout << "注册结果: " << response.message() << std::endl;
        } else {
            std::cout << "注册失败: " << status.error_message() << std::endl;
        }
    }

    // 获取登录状态（供main函数判断显示哪个菜单）（保持不变）
    bool IsLoggedIn() const { return is_logged_in_; }

    // 修复GetAllUserList：删除UserInfo，统一用UserResponse
    void GetAllUserList() {
        std::vector<user::UserResponse> user_list;
        if (!is_logged_in_) {
            std::cout << "请先登录！" << std::endl;
            return;
        }
        system("clear");

        GetAllUserRequest request;
        request.set_token(current_token_);
        request.set_current_user_id(current_user_id_);
        ClientContext context;
        auto stream = user_stub_->GetAllUser(&context, request);
        user::UserResponse user_response;
        while (stream->Read(&user_response)) {
            user_list.emplace_back(user_response);
        }
        Status status = stream->Finish();
        if (!status.ok()) {
            std::cout << "获取用户列表失败：" << status.error_message() << std::endl;
            user_list.clear();
        }

        system("clear");
        std::cout << "===== 可选聊天对象列表 =====" << std::endl;
        std::cout << std::left
                << std::setw(30) << "用户ID"
                << std::setw(40) << "姓名"
                << std::setw(50) << "邮箱"
                << std::endl;
        std::cout << "=================================================================" << std::endl;
        for (const auto& user : user_list) {
            std::cout << std::left
                    << std::setw(30) << user.user_id()
                    << std::setw(40) << user.name()
                    << std::setw(50) << user.email()
                    << std::endl;
        }
        std::cout << "=================================================================" << std::endl;

        std::cout << "请选择聊天类型：" << std::endl;
        std::cout << "1. 单人聊天（选择上方用户ID）" << std::endl;
        std::cout << "2. 群聊（输入群名，需以group_开头）" << std::endl;
        std::cout << "3. 返回主菜单" << std::endl;
        std::cout << "请输入操作编号 (1/2/3): ";
        
        int choice;
        std::cin >> choice;
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

        switch (choice) {
            case 1: {
                std::string peer_id;
                std::cout << "请输入聊天对象的用户ID(输入exit退出): ";
                std::getline(std::cin, peer_id);
                if (peer_id != "exit") {
                    EnterChat(peer_id);
                }
                break;
            }
            case 2: {
                std::string group_name;
                std::cout << "请输入群名（必须以group_开头，如group_tech）: ";
                std::getline(std::cin, group_name);
                if (group_name.substr(0, 6) != "group_") {
                    std::cout << "群名格式错误！必须以group_开头" << std::endl;
                    return;
                }
                EnterGroupChat(group_name);
                break;
            }
            case 3:
                return;
            default:
                std::cout << "无效操作编号！" << std::endl;
        }
    }

    // 这个是单人聊天
    void EnterChat(const std::string& peer_id) {
         int input_line, last_msg_line_;
        std::mutex msg_line_mutex;

        // 1. 复用公共UI初始化函数
        InitChatUI("单人实时聊天", input_line, last_msg_line_);

        kafkaConsumer_.fetchAndShowHistory(last_msg_line_, input_line, msg_line_mutex, current_user_id_, peer_id);
        last_msg_line_++;

        ClientContext context;
        auto stream = chat_stub_->Chat(&context);
        ChatRequest auth_request;
        auto& auth = *auth_request.mutable_auth();
        auth.set_user_id(current_user_id_);
        auth.set_token(current_token_);
        stream->Write(auth_request);

        // 5. 接收消息线程（追加显示新消息）
        std::thread receiver([&stream, this, &input_line, &last_msg_line_, &msg_line_mutex]() {
            ChatMessage msg;
            while (stream->Read(&msg)) {
                if (msg.receiver_id() == current_user_id_ && msg.receiver_id().substr(0,6) != "group_") {
                    std::string msg_str = UserChat::generateMessageString(msg.content());
                    std::lock_guard<std::mutex> lock(msg_line_mutex);
                    TerminalUtils::saveCursor();
                    UserChat::appendMessage(msg_str, last_msg_line_, input_line, "read");
                    TerminalUtils::restoreCursor();
                }
            }
        });

        // 6. 主线程输入处理
        TerminalUtils::showCursor();
        std::string input;
        while (true) {
            UserChat::clearLineAt(input_line);
            std::cout << "请输入消息: " << std::flush;
            std::getline(std::cin, input);
            {
                std::lock_guard<std::mutex> lock(msg_line_mutex);
                UserChat::clearLineAt(input_line-1);
            }//发送之后清理掉上一行
            if (input == "exit")  break;
            if (input.empty())continue;

            std::string content = input;

            // 发送gRPC消息
            ChatRequest msg_request;
            auto& msg_content = *msg_request.mutable_message();
            msg_content.set_receiver_id(peer_id);  // 复用聊天对象ID
            msg_content.set_content(content);
            stream->Write(msg_request);

            // 生成并显示自己发送的消息
            std::string msg_str = UserChat::generateMessageString(content);
            std::lock_guard<std::mutex> lock(msg_line_mutex);
            UserChat::appendMessage(msg_str, last_msg_line_, input_line, "write");
        }

        // 7. 退出清理
        stream->WritesDone();
        receiver.join();
        stream->Finish();
        TerminalUtils::showCursor();
        system("clear");
        std::cout << "已退出聊天\n";
    }

    void EnterGroupChat(const std::string& group_name) {
        int input_line, last_msg_line_;
        std::mutex msg_line_mutex;
        std::atomic<bool> stop_group_thread(false);

        // 1. 复用公共UI初始化函数
        InitChatUI("群聊【" + group_name + "】", input_line, last_msg_line_);

        // 群聊特有：拉取群聊历史消息
        kafkaConsumer_.fetchAndShowGroupHistory(last_msg_line_, input_line, msg_line_mutex, current_user_id_, group_name);
        last_msg_line_++;

        ClientContext context;
        auto stream = chat_stub_->Chat(&context);
        ChatRequest auth_request;
        auto& auth = *auth_request.mutable_auth();
        auth.set_user_id(current_user_id_);
        auth.set_token(current_token_);
        stream->Write(auth_request);

        // 群聊特有：Kafka实时消息监听线程
        std::thread group_receiver([this, &group_name, &msg_line_mutex, &last_msg_line_, &input_line, &stop_group_thread]() {
            kafkaConsumer_.fetchAndShowRealTimeGroupMessages(current_user_id_, group_name, msg_line_mutex, last_msg_line_, input_line, stop_group_thread);
        });

        TerminalUtils::showCursor();
        std::string input;
        while (true) {
            UserChat::clearLineAt(input_line);
            std::cout << "请输入消息: " << std::flush;
            std::getline(std::cin, input);
            {
                std::lock_guard<std::mutex> lock(msg_line_mutex);
                UserChat::clearLineAt(input_line-1);
            }
            if (input == "exit")  break;
            if (input.empty())continue;

            // 发送群消息到服务端（服务端会通过Kafka广播）
            ChatRequest msg_request;
            auto& msg_content = *msg_request.mutable_message();
            msg_content.set_receiver_id(group_name);  // 接收者ID设为群名
            msg_content.set_content(input);
            stream->Write(msg_request);

            // 显示自己发送的群消息
            std::string msg_str = "[" + UserChat::generateMessageString(input).substr(1, 24) + "] " + current_user_id_ + ": " + input;
            std::lock_guard<std::mutex> lock(msg_line_mutex);
            UserChat::appendMessage(msg_str, last_msg_line_, input_line, "write");
        }

        // 退出清理
        stop_group_thread = true;  // 停止群聊监听线程
        stream->WritesDone();
        group_receiver.join();  // 等待线程结束
        stream->Finish();
        TerminalUtils::showCursor();
        system("clear");
        std::cout << "已退出群聊【" << group_name << "】\n";
    }

    //增加群聊函数

    std::string user_id(){return current_user_id_;}

private:
    std::unique_ptr<AuthService::Stub> auth_stub_;
    std::unique_ptr<UserService::Stub> user_stub_;
    std::unique_ptr<chat::ChatService::Stub> chat_stub_;
    bool is_logged_in_;         // 登录状态标识
    std::string current_user_id_;  // 当前登录用户ID
    std::string current_token_;    // 当前登录用户Token
    KafkaConsumer kafkaConsumer_;

    void InitChatUI(const std::string& chat_title, int& input_line, int& last_msg_line_) {
        input_line = TerminalUtils::getTerminalLines();
        last_msg_line_ = 3;
        system("clear");
        std::cout << "----- " << chat_title << "（输入 'exit' 退出） -----\n";
        std::cout << "------------------------------------------------------------\n";
        UserChat::clearLineAt(input_line);
        std::cout << "请输入消息: " << std::flush;
    }
};

int main() {
    // 初始化服务连接（保持不变）
    std::shared_ptr<Channel> auth_channel = grpc::CreateChannel("localhost:50052", grpc::InsecureChannelCredentials());
    std::shared_ptr<Channel> user_channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    std::shared_ptr<Channel> chat_channel = grpc::CreateChannel("localhost:50053", grpc::InsecureChannelCredentials());
    Client client(auth_channel, user_channel,chat_channel);

    while (true) {
        // 根据登录状态显示不同菜单（保持不变）
        if (!client.IsLoggedIn()) {
            // 未登录：显示登录/注册菜单
            std::cout << "===== 用户认证系统（未登录） =====" << std::endl;
            std::cout << "1. 登录 (Login)" << std::endl;
            std::cout << "2. 注册 (Register)" << std::endl;
            std::cout << "请输入操作编号 (1/2): ";
        } else {
            // 已登录：显示查询/退出菜单
            std::cout << "===== 用户认证系统（已登录"<<client.user_id()<<"） =====" << std::endl;
            std::cout << "1. 查询用户信息" << std::endl;
            std::cout << "2. 进入实时聊天" << std::endl;  // 新增选项
            std::cout << "3. 退出登录" << std::endl;
            
            std::cout << "请输入操作编号 (1/2/3): ";
        }

        // 读取用户选择（保持不变）
        int choice;
        std::cin >> choice;
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');  // 清除缓冲区

        // 未登录状态的操作（保持不变）
        if (!client.IsLoggedIn()) {
            if (choice == 1) {
                // 登录流程
                std::string user_id, password;
                std::cout << "\n----- 登录 -----" << std::endl;
                std::cout << "请输入用户ID: ";
                std::cin >> user_id;
                std::cout << "请输入密码: ";
                std::cin >> password;
                std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

                std::cout << "\n正在登录..." << std::endl;
                bool login_success = client.Login(user_id, password);

                // 登录成功后清屏，下次循环显示已登录菜单
                if (login_success) {
                    std::cout << "\n按回车键进入用户菜单..." << std::endl;
                    std::cin.get();
                    system("clear");
                } else {
                    // 登录失败，停留当前界面
                    std::cout << "\n按回车键返回菜单..." << std::endl;
                    std::cin.get();
                    system("clear");
                }
            } 
            else if (choice == 2) {
                // 注册流程
                std::string user_id, password, name, email;
                std::cout << "\n----- 注册 -----" << std::endl;
                std::cout << "请输入用户ID: ";
                std::cin >> user_id;
                std::cout << "请输入密码: ";
                std::cin >> password;
                std::cout << "请输入姓名: ";
                std::cin >> name;
                std::cout << "请输入邮箱: ";
                std::cin >> email;
                std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

                std::cout << "\n正在注册..." << std::endl;
                client.Register(user_id, password, name, email);

                // 注册后停留，按回车返回菜单
                std::cout << "\n按回车键返回菜单..." << std::endl;
                std::cin.get();
                system("clear");
            } 
            else {
                std::cout << "\n错误：请输入有效的操作编号 (1/2/3)" << std::endl;
                std::cout << "\n按回车键返回菜单..." << std::endl;
                std::cin.get();
                system("clear");
            }
        } 
        // 已登录状态的操作（保持不变）
        else {
            if (choice == 1) {
                // 查询用户信息
                std::cout << "\n----- 查询用户信息 -----" << std::endl;
                client.GetUserInfo();

                // 查询后停留，按回车返回已登录菜单
                std::cout << "\n按回车键返回菜单..." << std::endl;
                std::cin.get();
                system("clear");
            } 
            else if (choice == 3) {
                // 退出登录
                client.Logout();

                // 退出后清屏，下次循环显示未登录菜单
                std::cout << "\n按回车键返回登录菜单..." << std::endl;
                std::cin.get();
                system("clear");
            } 
            else if (choice == 2) {
                client.GetAllUserList();  // 进入聊天模式
                std::cout << "\n按回车键返回菜单..." << std::endl;
                std::cin.get();
                system("clear");
            }
            else {
                std::cout << "\n错误：请输入有效的操作编号 (1/2/3)" << std::endl;
                std::cout << "\n按回车键返回菜单..." << std::endl;
                std::cin.get();
                system("clear");
            }
        }
    }

    return 0;
}