#include <grpcpp/grpcpp.h>
#include <map>
#include <mutex>
#include <thread>
#include <iostream>
#include"kafka_producer.h"
#include "chat.grpc.pb.h"
#include "auth.grpc.pb.h"  // 用于调用AuthService验证Token
#include "./DatabaseConnectionPool/ConnectionPool.h"  // 数据库连接池
using grpc::Server;
using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::ServerReaderWriter;
using grpc::Status;
using chat::ChatService;
using chat::ChatRequest;
using chat::ChatMessage;
using chat::MessageContent;
using google::protobuf::Timestamp;
using auth::AuthInfoRes;

// 全局在线用户和群聊成员存储
std::map<std::string, ServerReaderWriter<ChatMessage, ChatRequest>*> online_users;
std::mutex online_users_mtx; 

std::map<std::string, std::unordered_set<ServerReaderWriter<ChatMessage, ChatRequest>*>> group_members;
std::mutex group_mtx;

class ChatServiceImpl final : public ChatService::Service {
public:
    // 注入AuthService的Stub（用于验证Token）
    explicit ChatServiceImpl(const std::shared_ptr<grpc::Channel> auth_channel)
       : auth_stub_(auth::AuthService::NewStub(auth_channel)),  // 初始化Auth Stub成员变量
         kafka_producer_() {}

    Status Chat(ServerContext* context,
                ServerReaderWriter<ChatMessage, ChatRequest>* stream) override {
        // 步骤1：接收客户端的认证请求（第一个消息必须是auth.AuthInfo）
        ChatRequest request;
        if (!stream->Read(&request) || !request.has_auth()) {
            return Status(grpc::StatusCode::UNAUTHENTICATED, "未提供身份认证信息");
        }
        // 直接使用auth包的AuthInfo，与Protobuf定义一致
        auth::AuthInfo auth = request.auth();
        std::string user_id = auth.user_id();
        std::string token = auth.token();

        // 步骤2：验证Token有效性（远程调用AuthService）
        if (!VerifyToken(user_id, token)) {
            return Status(grpc::StatusCode::UNAUTHENTICATED, "Token无效或已过期，请重新登录");
        }

        // 步骤3：将用户加入在线列表
        {
            std::lock_guard<std::mutex> lock(online_users_mtx);
            online_users[user_id] = stream;
            std::cout << "用户 " << user_id << " 进入聊天（在线人数：" << online_users.size() << "）\n";
        }

        // 步骤4：持续接收客户端消息并转发
        while (stream->Read(&request)) {
            if (!request.has_message()) {
                continue;  // 忽略非消息请求
            }
            MessageContent msg_content = request.message();
            std::string receiver_id = msg_content.receiver_id();
            std::string content = msg_content.content();

            // 构造完整消息（填充发送者和时间戳）
            ChatMessage msg;
            msg.set_sender_id(user_id);
            msg.set_receiver_id(receiver_id);
            msg.set_content(content);
            // 填充当前时间戳（服务器时间，避免客户端伪造）
            auto now = std::chrono::system_clock::now();
            auto now_sec = std::chrono::duration_cast<std::chrono::seconds>(
                now.time_since_epoch()
            ).count();
            msg.mutable_timestamp()->set_seconds(now_sec);

            if (IsGroup(receiver_id)) {  // 群聊消息
                std::string group_name = receiver_id;
                AddUserToGroup(user_id, group_name, stream);  // 自动加入群聊
                ForwardGroupMessage(msg, group_name);  // 转发给群成员
                kafka_producer_.produceGroupMessage(msg, group_name);  // 发送到群对应的Kafka主题
            } else {  // 点对点消息
                ForwardPrivateMessage(msg);  // 转发给指定用户
                kafka_producer_.produceMessage(msg);  // 发送到点对点主题（原有逻辑）
            }
        }

        // 步骤5：用户退出清理
        {
            std::lock_guard<std::mutex> lock(online_users_mtx);
            online_users.erase(user_id);
            std::cout << "用户 " << user_id << " 退出聊天（在线人数：" << online_users.size() << ")\n";
        }

        // 移除用户从所有群聊
        RemoveUserFromAllGroups(stream);

        return Status::OK;
    }

private:
    KafkaProducer kafka_producer_;
    std::unique_ptr<auth::AuthService::Stub> auth_stub_;  // AuthService Stub成员变量

    // 远程调用AuthService验证Token（统一使用auth包的AuthInfo）
    bool VerifyToken(const std::string& user_id, const std::string& token) {
        if (!auth_stub_) {
            std::cerr << "VerifyToken: AuthService Stub未初始化" << std::endl;
            return false;
        }

        auth::AuthInfo request;
        request.set_user_id(user_id);
        request.set_token(token);
        // 接收响应
        auth::AuthInfoRes response;
        grpc::ClientContext ctx;

        // 远程调用AuthService的verifyToken接口
        Status status = auth_stub_->verifyToken(&ctx, request, &response);

        // 验证调用结果
        if (!status.ok()) {
            std::cerr << "VerifyToken: 远程调用失败，错误码：" << status.error_code() 
                      << "，错误信息：" << status.error_message() << std::endl;
            return false;
        }

        if (!response.success()) {
            std::cerr << "VerifyToken: Token验证失败，原因：" << response.message() << std::endl;
            return false;
        }

        std::cout << "VerifyToken: Token验证通过（user_id=" << user_id << "）" << std::endl;
        return true;
    }

    void ForwardGroupMessage(const ChatMessage& msg, const std::string& group_name) {
        // 无需遍历群成员，直接通过Kafka发送到群主题（所有订阅该主题的群成员会自动接收）
        try {
            kafka_producer_.produceGroupMessage(msg, group_name);
            std::cout << "群消息已通过Kafka广播：" << msg.sender_id() << " -> " << group_name 
                      << "：" << msg.content() << "\n";
        } catch (const std::exception& e) {
            std::cerr << "群消息Kafka广播失败：" << e.what() << "\n";
        }
    }

    void ForwardPrivateMessage(const ChatMessage& msg) {
        std::lock_guard<std::mutex> lock(online_users_mtx);
        auto it = online_users.find(msg.receiver_id());
        if (it != online_users.end()) {
            it->second->Write(msg);
            std::cout << "点对点消息转发：" << msg.sender_id() << " -> " << msg.receiver_id() 
                      << "：" << msg.content() << "\n";
        } else {
            std::cout << "接收者 " << msg.receiver_id() << " 不在线，消息暂存\n";
        }
    }

    void RemoveUserFromAllGroups(ServerReaderWriter<ChatMessage, ChatRequest>* stream) {
        std::lock_guard<std::mutex> lock(group_mtx);
        for (auto& [group_name, members] : group_members) {
            if (members.erase(stream) > 0) {  // 移除该用户的流
                std::cout << "用户退出群聊 " << group_name 
                          << "（剩余成员数：" << members.size() << "）\n";
            }
        }
    }

    bool IsGroup(const std::string& target_id) {
        // 示例规则：群名以"group_"开头（可自定义，如全字母/特定后缀）
        return target_id.substr(0, 6) == "group_";
    }

    void AddUserToGroup(const std::string& user_id, const std::string& group_name, 
                       ServerReaderWriter<ChatMessage, ChatRequest>* stream) {
        std::lock_guard<std::mutex> lock(group_mtx);
        // 如果用户未在群内，则添加
        if (group_members[group_name].find(stream) == group_members[group_name].end()) {
            group_members[group_name].insert(stream);
            std::cout << "用户 " << user_id << " 加入群聊 " << group_name 
                      << "（群成员数：" << group_members[group_name].size() << "）\n";
        }
    }
};

// 启动聊天服务
void RunChatServer() {
    std::string server_address("0.0.0.0:50053"); 

    // 创建AuthService通道和Stub
    auto auth_channel = grpc::CreateChannel("localhost:50052", grpc::InsecureChannelCredentials());
    // 初始化聊天服务（注入Auth Stub）
    ChatServiceImpl service(auth_channel);

    ServerBuilder builder;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    builder.RegisterService(&service);

    std::unique_ptr<Server> server(builder.BuildAndStart());
    std::cout << "Chat Service listening on " << server_address << std::endl;
    server->Wait();
}

int main() {
    RunChatServer();
    return 0;
}