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
#include"Tui.h"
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
    void GetUserInfo(TUI& ui) {  // 新增参数：TUI对象，用于调用视图
        if (!is_logged_in_) {
            // 未登录：直接调用视图显示提示
            ui.ShowUserInfo("用户信息", "", "", "", "请先登录！");
            return;
        }

        UserRequest user_request;
        user_request.set_user_id(current_user_id_);
        user_request.set_token(current_token_);

        UserResponse user_response;
        ClientContext user_context;
        Status user_status = user_stub_->GetUser(&user_context, user_request, &user_response);
        
        if (user_status.ok()) {
            // 成功：传递用户信息给视图
            ui.ShowUserInfo(
                "用户信息",
                current_user_id_,    // 用户ID
                user_response.name(), // 姓名
                user_response.email() // 邮箱
                // 无错误信息
            );
        } else {
            // 失败：传递错误信息
            std::string error_msg = user_status.error_message();
            ui.ShowUserInfo("用户信息", "", "", "", error_msg);
            
            // 若Token无效，强制退出登录
            if (user_status.error_code() == grpc::StatusCode::UNAUTHENTICATED) {
                Logout();
            }
        }
    }

    // 注册操作（保持不变）
    bool Register(const std::string& user_id, const std::string& password, 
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
            return true;
        } else {
            std::cout << "注册失败: " << status.error_message() << std::endl;
            return false;
        }
    }

    // 获取登录状态（供main函数判断显示哪个菜单）（保持不变）
    bool IsLoggedIn() const { return is_logged_in_; }

    // 修复GetAllUserList：删除UserInfo，统一用UserResponse
    void GetAllUserList(TUI& ui) {
        if (!is_logged_in_) {
            ui.ShowUserInfo("用户列表", "", "", "", "请先登录！");
            return;
        }

        std::vector<user::UserResponse> user_list;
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
            ui.ShowUserInfo("用户列表", "", "", "", "获取用户列表失败：" + status.error_message());
            return;
        }

        std::string targetId = ui.ShowUserList(user_list);
        if (targetId.empty()) return;
        // 进入对应聊天
        targetId.substr(0, 6) == "group_" ? EnterGroupChat(targetId) : EnterChat(targetId);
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

    TUI ui;
    while (true) {
        if (!client.IsLoggedIn()) {
            int choice = ui.ShowMenu();
            switch (choice) {
                case 0:
                    ui.ShowLogin([&client](const std::string& username, const std::string& password) {
                        return client.Login(username, password);  // 匹配Login的2个参数
                    });
                    break;
                case 1: 
                    ui.ShowRegister([&client](const std::string& username, const std::string& password, const std::string& name, const std::string& email) {
                        return client.Register(username, password, name, email);  // 匹配Register的4个参数
                    });
                    break;
                case 2:  // 退出程序
                    std::cout << "退出程序！" << std::endl;
                    return 0;
            }
        } else {
            int choice = ui.ShowLoginMenu();
            switch (choice) {
                case 1:
                    client.GetUserInfo(ui);
                    system("clear");
                    break;
                case 2:
                    client.GetAllUserList(ui);
                    break;
                case 3:
                    client.Logout();
                    system("clear");
                    break;
            }
        }
    }
    return 0;
}