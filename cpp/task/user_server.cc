#include <grpcpp/grpcpp.h>
#include <iostream>
#include <memory>
#include <string>
#include "./DatabaseConnectionPool/ConnectionPool.h"
#include "./DatabaseConnectionPool/MysqlConn.h"
#include "user.grpc.pb.h"  // 包含protobuf生成的代码
using namespace grpc;

// 注意：user是独立命名空间，不是grpc的子命名空间，删除错误的using
// using namespace grpc::user;  // 删掉这行

class UserServiceImpl final : public user::UserService::Service {
public:
    // Token验证函数（保持不变）
    bool verifyToken(const std::string& user_id,const std::string& token)
    {
        auto mysql = ConnectionPool::get_one_connection();
        if (!mysql) {
            std::cout<<"数据库连接失败\n";
            return false;
        }

        char check_token_sql[1024] = {0};
        snprintf(check_token_sql, sizeof(check_token_sql),
                 "select * from user_token where user_id='%s' and token='%s' and expire_time > now()",
                 user_id.data(), token.data()); 

        if (!mysql->query(check_token_sql) || !mysql->next()) {  // Token 无效或过期
            std::cout<<"查询失败 \n";
            return false;
        }
        return true;
    }

    // 原有GetUser方法（保持不变）
    grpc::Status GetUser(grpc::ServerContext* context, const user::UserRequest* request, user::UserResponse* response) override {
        std::string user_id = request->user_id();
        std::string token = request->token();  

        // 1. 先验证 Token 有效性
        if(!verifyToken(user_id,token))
            return grpc::Status(grpc::StatusCode::UNAUTHENTICATED, "Token 无效或已过期，请重新登录");

        auto mysql = ConnectionPool::get_one_connection();
        if (!mysql) {
            return grpc::Status(grpc::StatusCode::INTERNAL, "数据库连接失败");
        }

        char sql[1024] = {0};
        snprintf(sql, sizeof(sql), "select * from user_info where user_id='%s'", user_id.data());
        if (!mysql->query(sql) || !mysql->next()) {
            return grpc::Status(grpc::StatusCode::NOT_FOUND, "User not found");
        }

        response->set_user_id(user_id);
        response->set_name(mysql->value(3)); 
        response->set_email(mysql->value(4)); 
        return grpc::Status::OK;
    }

    // 修复GetAllUser方法：补充命名空间、修正变量名
    grpc::Status GetAllUser(ServerContext* context, const user::GetAllUserRequest* request, 
                     ServerWriter<user::UserResponse>* writer) override {
                        std::cout<<"进入GetAlluser\n";
        std::string token = request->token();
        std::string current_user_id = request->current_user_id();
        
        // 修复：验证Token时传入current_user_id（之前传的user_id未定义）
        if(!verifyToken(current_user_id, token))
            return grpc::Status(grpc::StatusCode::UNAUTHENTICATED, "Token 无效或已过期，请重新登录");
        std::cout<<"Token 无效或已过期，请重新登录\n";
        // 2. 查询所有用户信息（从user_info表）
        auto mysql = ConnectionPool::get_one_connection();
        if (!mysql) {
            return grpc::Status(grpc::StatusCode::INTERNAL, "数据库连接失败");
        }

        char query_all_sql[1024] = {0};
        snprintf(query_all_sql, sizeof(query_all_sql), "select user_id, password, name, email from user_info");
        if (!mysql->query(query_all_sql)) {
            return grpc::Status(grpc::StatusCode::INTERNAL, "查询用户列表失败");
        }

        // 3. 流式返回所有用户信息（逐个发送）
        user::UserResponse user_response;
        while (mysql->next()) {
            std::string user_id = mysql->value(0);
            // 跳过当前登录用户（避免选择自己）
            if (user_id == current_user_id) {
                continue;
            }
            user_response.set_user_id(user_id);
            user_response.set_name(mysql->value(2));      
            user_response.set_email(mysql->value(3));    

            if (!writer->Write(user_response)) {

                break;
            }
        }

        return grpc::Status::OK;
    }

};

// 启动服务（保持不变）
void RunServer() {
    std::string server_address("0.0.0.0:50051");
    UserServiceImpl service;

    grpc::ServerBuilder builder;
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    builder.RegisterService(&service);

    std::unique_ptr<grpc::Server> server(builder.BuildAndStart());
    std::cout << "User Service listening on " << server_address << std::endl;
    server->Wait();
}

int main() {
    RunServer();
    return 0;
}